// run.h - compile / run support that does not depend on Windows: command defaults and placeholder
// expansion, and the error-message parsers that turn compiler / interpreter output into locations.
// Header-only so tests/test_run.cpp can use it natively (plain g++ on Linux).
#pragma once
#include <string>
#include <vector>

namespace runp {

// ------------------------------------------------------------------ small string helpers
inline std::wstring w32(const std::u32string& s) {
    std::wstring w;
    for (char32_t c : s) {
        if (sizeof(wchar_t) == 2 && c >= 0x10000) {
            c -= 0x10000;
            w += (wchar_t)(0xD800 + (c >> 10));
            w += (wchar_t)(0xDC00 + (c & 0x3FF));
        } else w += (wchar_t)c;
    }
    return w;
}
inline std::u32string u32w(const std::wstring& w) {
    std::u32string s;
    for (size_t i = 0; i < w.size(); ++i) {
        char32_t c = (char32_t)w[i];
        if (sizeof(wchar_t) == 2 && c >= 0xD800 && c < 0xDC00 && i + 1 < w.size()) {
            c = 0x10000 + ((c - 0xD800) << 10) + ((char32_t)w[i + 1] - 0xDC00);
            ++i;
        }
        s += c;
    }
    return s;
}
inline std::u32string u32a(const char* a) {
    std::u32string s;
    while (*a) s += (char32_t)(unsigned char)*a++;
    return s;
}
inline char32_t lowc(char32_t c) { return (c >= U'A' && c <= U'Z') ? c + 32 : c; }
inline std::u32string lower(std::u32string s) {
    for (auto& c : s) c = lowc(c);
    return s;
}
inline std::wstring lowerw(std::wstring s) {
    for (auto& c : s)
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c + 32);
    return s;
}
inline bool isdig(char32_t c) { return c >= U'0' && c <= U'9'; }
inline bool isspc(char32_t c) { return c == U' ' || c == U'\t' || c == U'\r' || c == U'\n'; }
inline std::u32string trim(const std::u32string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspc(s[a])) ++a;
    while (b > a && isspc(s[b - 1])) --b;
    return s.substr(a, b - a);
}
inline std::u32string ltrim(const std::u32string& s) {
    size_t a = 0;
    while (a < s.size() && isspc(s[a])) ++a;
    return s.substr(a);
}
inline bool starts(const std::u32string& s, const char* p) {
    for (size_t i = 0; p[i]; ++i)
        if (i >= s.size() || s[i] != (char32_t)(unsigned char)p[i]) return false;
    return true;
}
inline bool startsI(const std::u32string& s, const char* p) {
    for (size_t i = 0; p[i]; ++i)
        if (i >= s.size() || lowc(s[i]) != lowc((char32_t)(unsigned char)p[i])) return false;
    return true;
}
inline bool endsWith(const std::u32string& s, const char* p) {
    std::u32string q = u32a(p);
    return s.size() >= q.size() && s.compare(s.size() - q.size(), q.size(), q) == 0;
}
// digits at s[i..]: value, advances i; -1 if none
inline int digits(const std::u32string& s, size_t& i) {
    if (i >= s.size() || !isdig(s[i])) return -1;
    long v = 0;
    while (i < s.size() && isdig(s[i])) {
        if (v < 100000000) v = v * 10 + (s[i] - U'0');
        ++i;
    }
    return (int)v;
}

// ------------------------------------------------------------------ paths
inline bool absPath(const std::wstring& p) {
    return (p.size() >= 3 && p[1] == L':' && (p[2] == L'\\' || p[2] == L'/')) || (p.size() >= 2 && p[0] == L'\\' && p[1] == L'\\');
}
// a path from compiler output -> absolute Windows path (relative ones resolved against dir)
inline std::wstring resolvePath(std::wstring p, const std::wstring& dir) {
    if (p.size() >= 8 && p.compare(0, 8, L"file:///") == 0) p = p.substr(8);
    // msys / cygwin style /c/dir/file
    if (p.size() >= 3 && p[0] == L'/' && p[2] == L'/' &&
        ((p[1] >= L'a' && p[1] <= L'z') || (p[1] >= L'A' && p[1] <= L'Z')))
        p = std::wstring(1, (wchar_t)(p[1] & ~0x20)) + L":" + p.substr(2);
    for (auto& c : p)
        if (c == L'/') c = L'\\';
    std::wstring full;
    if (absPath(p)) full = p;
    else if (!p.empty() && p[0] == L'\\') full = (dir.size() >= 2 && dir[1] == L':' ? dir.substr(0, 2) : L"") + p;
    else full = dir + (dir.empty() || dir.back() == L'\\' ? L"" : L"\\") + p;
    // normalise . and .. segments (keep the root: "C:" or "\\server")
    size_t rootLen = 0;
    if (full.size() >= 2 && full[1] == L':') rootLen = 2;
    else if (full.size() >= 2 && full[0] == L'\\' && full[1] == L'\\') {
        size_t s = full.find(L'\\', 2);
        rootLen = s == std::wstring::npos ? full.size() : s;
    }
    std::vector<std::wstring> parts;
    size_t i = rootLen;
    while (i <= full.size()) {
        size_t e = full.find(L'\\', i);
        if (e == std::wstring::npos) e = full.size();
        std::wstring seg = full.substr(i, e - i);
        if (seg == L"..") {
            if (!parts.empty()) parts.pop_back();
        } else if (!seg.empty() && seg != L".") parts.push_back(seg);
        i = e + 1;
    }
    std::wstring out = full.substr(0, rootLen);
    for (auto& s : parts) out += L"\\" + s;
    if (out.empty()) out = full;
    return out;
}
inline bool hasExt(const std::u32string& p) {
    size_t slash = p.find_last_of(U"\\/");
    size_t dot = p.rfind(U'.');
    if (dot == std::u32string::npos || (slash != std::u32string::npos && dot < slash)) return false;
    if (dot + 1 >= p.size() || dot == 0 || (slash != std::u32string::npos && dot == slash + 1)) return false;
    bool letter = false;
    for (size_t i = dot + 1; i < p.size(); ++i) {
        char32_t c = p[i];
        bool l = (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z');
        letter = letter || l;
        if (!(isdig(c) || l || c == U'+' || c == U'_')) return false;
    }
    return letter && p.size() - dot <= 9;
}
inline bool isMakefileName(const std::u32string& p) {
    size_t slash = p.find_last_of(U"\\/");
    std::u32string n = lower(slash == std::u32string::npos ? p : p.substr(slash + 1));
    return n == U"makefile" || n == U"gnumakefile";
}
// could this be a file name in a message?  (no wildcard / quote characters, ':' only after a drive letter)
inline bool plausiblePath(const std::u32string& p) {
    if (starts(p, "file:///")) return p.size() > 8 && plausiblePath(p.substr(8));
    if (p.empty() || p.size() > 400 || isspc(p[0]) || isspc(p.back())) return false;
    bool alldig = true;
    for (size_t i = 0; i < p.size(); ++i) {
        char32_t c = p[i];
        if (c < 32 || c == U'<' || c == U'>' || c == U'|' || c == U'"' || c == U'*' || c == U'?' || c == U'\t') return false;
        if (c == U':' && !(i == 1 && p.size() > 2 && (p[2] == U'\\' || p[2] == U'/'))) return false;
        if (!isdig(c)) alldig = false;
    }
    return !alldig;
}

// ------------------------------------------------------------------ messages
struct Msg {
    std::wstring file;       // absolute path
    int line = 0, col = 0;   // 1-based, 0 unknown
    int kind = 0;            // 0 info, 1 warning, 2 error
    std::u32string text;     // the message (usually the output line)
    int out = -1;            // index of the output line it came from
};

// kind word at the start of s: 2 error, 1 warning, 0 note, -1 none
inline int kindWord(const std::u32string& s0) {
    std::u32string s = ltrim(s0);
    if (startsI(s, "fatal error") || startsI(s, "fatal:") || startsI(s, "fatal ") || startsI(s, "error") || starts(s, "***") ||
        startsI(s, "panic:") || startsI(s, "syntax error"))
        return 2;
    if (startsI(s, "warning")) return 1;
    if (startsI(s, "note") || startsI(s, "remark") || startsI(s, "hint") || startsI(s, "info")) return 0;
    return -1;
}

// "path:line[:col][: rest]" starting at s[0]; path may be "C:\..." and may follow "prog: ".
// whole = the location must end the string (or be followed by ',' / ':')
inline bool parseColonLoc(const std::u32string& s, std::u32string& path, int& line, int& col, std::u32string& rest,
                          bool& hadColonAfter) {
    for (size_t i = 1; i + 1 < s.size(); ++i) {
        if (s[i] != U':' || !isdig(s[i + 1])) continue;
        std::u32string p = s.substr(0, i);
        size_t ps = p.rfind(U": ");  // "lua: t.lua:3: ..." / "foo: C:\x.ps1:3:1"
        if (ps != std::u32string::npos) p = p.substr(ps + 2);
        if (!plausiblePath(p)) continue;
        size_t j = i + 1;
        int ln = digits(s, j), c = 0;
        if (j + 1 < s.size() && s[j] == U':' && isdig(s[j + 1])) {
            ++j;
            c = digits(s, j);
        }
        if (j < s.size() && s[j] != U':' && s[j] != U',') continue;
        hadColonAfter = j < s.size() && s[j] == U':';
        path = p;
        line = ln;
        col = c;
        rest = j < s.size() ? s.substr(j + 1) : std::u32string();
        return ln > 0;
    }
    return false;
}

// "path(line[,col])[ ]:? rest"  (MSVC, csc, fpc)
inline bool parseParenLoc(const std::u32string& s, std::u32string& path, int& line, int& col, std::u32string& rest) {
    for (size_t i = 1; i < s.size(); ++i) {
        if (s[i] != U'(' || i + 1 >= s.size() || !isdig(s[i + 1])) continue;
        size_t j = i + 1;
        int ln = digits(s, j), c = 0;
        if (j < s.size() && s[j] == U',') {
            ++j;
            c = digits(s, j);
            if (c < 0) continue;
            if (j < s.size() && s[j] == U',') {  // (line,col,endline,endcol)
                ++j;
                digits(s, j);
                if (j < s.size() && s[j] == U',') {
                    ++j;
                    digits(s, j);
                }
            }
        }
        if (j >= s.size() || s[j] != U')') continue;
        std::u32string p = s.substr(0, i);
        if (!plausiblePath(p) || !hasExt(p)) continue;
        ++j;
        while (j < s.size() && s[j] == U' ') ++j;
        if (j < s.size() && s[j] == U':') ++j;
        path = p;
        line = ln;
        col = c;
        rest = s.substr(j);
        return ln > 0;
    }
    return false;
}

class Parser {
public:
    std::wstring dir;          // working directory of the command (absolute)
    std::vector<Msg> msgs;

    void reset() {             // a new command starts (msgs are kept)
        pyIn = false;
        pyFirst = -1;
        rsKind = -1;
        rsText.clear();
        nodePending = -1;
        nodeAge = 0;
        included = false;
        prev.clear();
    }
    void clear() {
        reset();
        msgs.clear();
    }

    // one line of output (no line break); out = its index in the output
    void line(const std::u32string& raw, int out) {
        std::u32string s = raw;
        while (!s.empty() && (s.back() == U'\r' || s.back() == U'\n')) s.pop_back();
        std::u32string t = ltrim(s);
        handle(s, t, out);
        if (!trim(s).empty()) prev = trim(s);
        if (nodePending >= 0 && ++nodeAge > 8) nodePending = -1;
    }

    // the output ended (finish an open Python traceback without its message line)
    void finish() {
        if (pyIn) pyEnd(std::u32string(), -1);
    }

private:
    bool pyIn = false;
    int pyFirst = -1;
    int rsKind = -1;
    std::u32string rsText;
    int nodePending = -1, nodeAge = 0;
    bool included = false;
    std::u32string prev;

    void add(const std::u32string& path, int line, int col, int kind, const std::u32string& text, int out) {
        Msg m;
        m.file = resolvePath(w32(path), dir);
        m.line = line;
        m.col = col;
        m.kind = kind;
        m.text = trim(text);
        m.out = out;
        msgs.push_back(m);
    }

    bool underDir(const std::wstring& f) const {
        std::wstring d = lowerw(dir), l = lowerw(f);
        if (!d.empty() && d.back() != L'\\') d += L'\\';
        return !d.empty() && l.compare(0, d.size(), d) == 0;
    }
    static bool libraryPath(const std::wstring& f) {
        std::wstring l = lowerw(f);
        return l.find(L"\\lib\\") != std::wstring::npos || l.find(L"site-packages") != std::wstring::npos ||
               l.find(L"<frozen") != std::wstring::npos || l.find(L"\\<") != std::wstring::npos;
    }
    void pyEnd(const std::u32string& msg, int out) {
        pyIn = false;
        if (pyFirst < 0 || pyFirst >= (int)msgs.size()) return;
        int best = -1;
        for (int i = (int)msgs.size() - 1; i >= pyFirst && best < 0; --i)
            if (underDir(msgs[i].file) && !libraryPath(msgs[i].file)) best = i;
        for (int i = (int)msgs.size() - 1; i >= pyFirst && best < 0; --i)
            if (!libraryPath(msgs[i].file)) best = i;
        if (best < 0) best = (int)msgs.size() - 1;
        msgs[best].kind = 2;
        if (!msg.empty()) msgs[best].text = trim(msg);
        (void)out;
        pyFirst = -1;
    }

    void handle(const std::u32string& s, const std::u32string& t, int out) {
        // ---- Python traceback frame:   File "x.py", line 12, in f
        if (starts(t, "File \"")) {
            size_t q = t.find(U'"', 6);
            if (q != std::u32string::npos && starts(t.substr(q), "\", line ")) {
                size_t j = q + 8;
                int ln = digits(t, j);
                std::u32string path = t.substr(6, q - 6);
                if (ln > 0 && !path.empty() && path[0] != U'<') {
                    if (!pyIn) {
                        pyIn = true;
                        pyFirst = (int)msgs.size();
                    }
                    add(path, ln, 0, 0, t, out);
                    return;
                }
                if (ln > 0) {  // File "<string>": part of the traceback, no location
                    if (!pyIn) {
                        pyIn = true;
                        pyFirst = (int)msgs.size();
                    }
                    return;
                }
            }
        }
        if (pyIn) {
            if (t.empty() || s.size() != t.size() || starts(t, "Traceback (") || starts(t, "During handling") ||
                starts(t, "The above exception") || starts(t, "^"))
                return;  // source lines, carets, chained-exception headers
            pyEnd(t, out);
            return;
        }
        if (starts(t, "Traceback (most recent call last)")) return;

        // ---- Rust:  error[E0425]: msg   then   --> src/main.rs:2:5
        if (starts(t, "-->") || starts(t, "::: ")) {
            bool secondary = starts(t, ":::");
            std::u32string r = ltrim(t.substr(3)), path, rest;
            int ln = 0, col = 0;
            bool colon = false;
            if (parseColonLoc(r, path, ln, col, rest, colon)) {
                if (secondary) add(path, ln, col, 0, t, out);
                else add(path, ln, col, rsKind >= 0 ? rsKind : 2, rsText.empty() ? t : rsText, out);
                if (!secondary) rsKind = -1, rsText.clear();
                return;
            }
        }
        if ((starts(s, "error") || starts(s, "warning")) && s.find(U": ") != std::u32string::npos) {
            size_t c = s.find(U": ");
            std::u32string head = s.substr(0, c);
            bool ok = head == U"error" || head == U"warning" || ((starts(head, "error[") || starts(head, "warning[")) && head.back() == U']');
            if (ok) {
                rsKind = starts(s, "error") ? 2 : 1;
                rsText = s;
                return;
            }
        }

        // ---- PowerShell 5:  At C:\x\t.ps1:3 char:5   (the message is the line before)
        if (starts(t, "At ") && t.find(U" char:") != std::u32string::npos) {
            size_t ch = t.rfind(U" char:");
            std::u32string loc = t.substr(3, ch - 3);
            size_t c = loc.rfind(U':');
            if (c != std::u32string::npos) {
                size_t j = c + 1;
                int ln = digits(loc, j);
                size_t k = ch + 6;
                int col = digits(t, k);
                std::u32string path = loc.substr(0, c);
                if (ln > 0 && j == loc.size() && plausiblePath(path) && hasExt(path)) {
                    add(path, ln, col > 0 ? col : 0, 2, prev.empty() ? t : prev, out);
                    return;
                }
            }
        }

        // ---- make:  make: *** [Makefile:3: all] Error 1
        size_t star = t.find(U": *** [");
        if (star != std::u32string::npos && t.find(U"make", 0) < star) {
            size_t a = star + 7, b = t.find(U']', a);
            if (b != std::u32string::npos) {
                std::u32string in = t.substr(a, b - a), path, rest;
                int ln = 0, col = 0;
                bool colon = false;
                if (parseColonLoc(in, path, ln, col, rest, colon)) add(path, ln, 0, 2, t, out);
            }
            return;
        }

        // ---- gcc:  In file included from x.h:3:10,   /   from y.c:1:
        if (starts(t, "In file included from ") || (included && starts(t, "from "))) {
            std::u32string r = t.substr(starts(t, "In ") ? 22 : 5), path, rest;
            int ln = 0, col = 0;
            bool colon = false;
            if (parseColonLoc(r, path, ln, col, rest, colon)) {
                add(path, ln, col, 0, t, out);
                included = true;
                return;
            }
        }
        included = false;

        // ---- Node stack frame:   at fn (C:\x\t.js:12:5)   /   at C:\x\t.js:12:5
        if (starts(t, "at ") && s.size() != t.size()) {
            std::u32string r = t.substr(3);
            if (!r.empty() && r.back() == U')') {
                size_t o = r.rfind(U'(');
                if (o != std::u32string::npos) r = r.substr(o + 1, r.size() - o - 2);
            }
            std::u32string path, rest;
            int ln = 0, col = 0;
            bool colon = false;
            if (parseColonLoc(r, path, ln, col, rest, colon) && rest.empty() && hasExt(path)) {
                add(path, ln, col, 0, t, out);
                return;
            }
            // Perl's "  at x.pl line 3." falls through
        }

        // ---- Node: the exception line after "file.js:12" + source + caret
        if (nodePending >= 0 && s.size() == t.size() && !t.empty() && nodePending < (int)msgs.size()) {
            size_t c = t.find(U':');
            std::u32string head = c == std::u32string::npos ? t : t.substr(0, c);
            if (endsWith(head, "Error") || endsWith(head, "Exception") || head == U"Uncaught" || startsI(head, "throw")) {
                msgs[nodePending].text = t;
                nodePending = -1;
                return;
            }
        }

        // ---- MSVC / csc / fpc:  file(line[,col]): error C2065: msg   /   t.pas(3,5) Error: msg
        {
            std::u32string path, rest;
            int ln = 0, col = 0;
            if (parseParenLoc(t, path, ln, col, rest)) {
                int k = kindWord(rest);
                if (k >= 0) {
                    std::u32string text = t;
                    size_t br = text.rfind(U" [");  // msbuild appends " [project.vcxproj]"
                    if (br != std::u32string::npos && text.back() == U']') text = text.substr(0, br);
                    add(path, ln, col, k, text, out);
                    return;
                }
            }
        }

        // ---- gcc / clang / go / javac / nasm / ruby / lua:  file:line[:col]: [error|warning|note:] msg
        {
            std::u32string path, rest;
            int ln = 0, col = 0;
            bool colon = false;
            if (parseColonLoc(t, path, ln, col, rest, colon)) {
                int k = kindWord(rest);
                if (k >= 0 || hasExt(path) || isMakefileName(path)) {
                    if (k < 0) k = 2;
                    add(path, ln, col, k, t, out);
                    if (trim(rest).empty() && !colon) {  // node: "C:\x\t.js:3" then source, caret, "TypeError: ..."
                        nodePending = (int)msgs.size() - 1;
                        nodeAge = 0;
                    }
                    return;
                }
            }
        }

        // ---- bash:  t.sh: line 3: msg
        {
            size_t p = t.find(U": line ");
            if (p != std::u32string::npos) {
                std::u32string path = t.substr(0, p);
                size_t ps = path.rfind(U": ");
                if (ps != std::u32string::npos) path = path.substr(ps + 2);
                size_t j = p + 7;
                int ln = digits(t, j);
                if (ln > 0 && j < t.size() && t[j] == U':' && plausiblePath(path) && hasExt(path)) {
                    add(path, ln, 0, 2, t, out);
                    return;
                }
            }
        }

        // ---- Perl "... at FILE line N."  /  PHP "... in FILE on line N"
        {
            size_t p = t.rfind(U" line ");
            if (p != std::u32string::npos && p > 0) {
                size_t j = p + 6;
                int ln = digits(t, j);
                if (ln > 0) {
                    bool php = p >= 3 && t.compare(p - 3, 3, U" on") == 0;
                    size_t endPath = php ? p - 3 : p;
                    size_t a = t.rfind(php ? U" in " : U" at ", endPath);
                    if (a != std::u32string::npos && a < endPath) {
                        std::u32string path = t.substr(a + 4, endPath - a - 4);
                        if (plausiblePath(path) && hasExt(path)) {
                            int k = (startsI(t, "PHP Warning") || startsI(t, "Warning") || t.find(U"warning") != std::u32string::npos) ? 1 : 2;
                            add(path, ln, 0, k, t, out);
                            return;
                        }
                    }
                }
            }
        }
    }
};

// ------------------------------------------------------------------ commands
struct LangCmds {
    const char* ext;      // lower case, no dot ("make" = makefiles)
    const char* compile;  // "" = none
    const char* run;
};

inline const std::vector<LangCmds>& defaultCommands() {
    static const std::vector<LangCmds> v = {
        {"c", "gcc -Wall -g -o \"$(EXE)\" \"$(FILE)\"", "\"$(EXE)\""},
        {"cpp", "g++ -Wall -g -o \"$(EXE)\" \"$(FILE)\"", "\"$(EXE)\""},
        {"cc", "g++ -Wall -g -o \"$(EXE)\" \"$(FILE)\"", "\"$(EXE)\""},
        {"cxx", "g++ -Wall -g -o \"$(EXE)\" \"$(FILE)\"", "\"$(EXE)\""},
        {"c++", "g++ -Wall -g -o \"$(EXE)\" \"$(FILE)\"", "\"$(EXE)\""},
        {"py", "python -m py_compile \"$(FILE)\"", "python \"$(FILE)\""},
        {"pyw", "python -m py_compile \"$(FILE)\"", "python \"$(FILE)\""},
        {"bat", "", "\"$(FILE)\""},
        {"cmd", "", "\"$(FILE)\""},
        {"ps1", "", "powershell -NoProfile -ExecutionPolicy Bypass -File \"$(FILE)\""},
        {"js", "node --check \"$(FILE)\"", "node \"$(FILE)\""},
        {"mjs", "node --check \"$(FILE)\"", "node \"$(FILE)\""},
        {"cjs", "node --check \"$(FILE)\"", "node \"$(FILE)\""},
        {"ts", "tsc \"$(FILE)\"", "node \"$(DIR)\\$(NAME).js\""},
        {"java", "javac -g \"$(FILE)\"", "java -cp \"$(DIR)\" $(NAME)"},
        {"cs", "csc /nologo /debug /out:\"$(EXE)\" \"$(FILE)\"", "\"$(EXE)\""},
        {"pas", "fpc -g \"$(FILE)\"", "\"$(EXE)\""},
        {"pp", "fpc -g \"$(FILE)\"", "\"$(EXE)\""},
        {"dpr", "fpc -g \"$(FILE)\"", "\"$(EXE)\""},
        {"go", "go build -o \"$(EXE)\" \"$(FILE)\"", "\"$(EXE)\""},
        {"rs", "rustc -g -o \"$(EXE)\" \"$(FILE)\"", "\"$(EXE)\""},
        {"bas", "fbc \"$(FILE)\"", "\"$(EXE)\""},
        {"asm", "nasm -f win64 -g \"$(FILE)\" -o \"$(DIR)\\$(NAME).obj\" && gcc -g -o \"$(EXE)\" \"$(DIR)\\$(NAME).obj\"", "\"$(EXE)\""},
        {"nasm", "nasm -f win64 -g \"$(FILE)\" -o \"$(DIR)\\$(NAME).obj\" && gcc -g -o \"$(EXE)\" \"$(DIR)\\$(NAME).obj\"", "\"$(EXE)\""},
        {"sh", "bash -n \"$(FILE)\"", "bash \"$(FILE)\""},
        {"pl", "perl -c \"$(FILE)\"", "perl \"$(FILE)\""},
        {"rb", "ruby -wc \"$(FILE)\"", "ruby \"$(FILE)\""},
        {"lua", "luac -p \"$(FILE)\"", "lua \"$(FILE)\""},
        {"php", "php -l \"$(FILE)\"", "php \"$(FILE)\""},
        {"vbs", "", "cscript //nologo \"$(FILE)\""},
        {"make", "$(MAKE) -f \"$(FILE)\"", "$(MAKE) -f \"$(FILE)\" run"},
    };
    return v;
}

// the [Run] key prefix for a file: lower-case extension without the dot; "make" for makefiles
inline std::wstring extKey(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    std::wstring name = lowerw(slash == std::wstring::npos ? path : path.substr(slash + 1));
    if (name == L"makefile" || name == L"gnumakefile" || name.rfind(L"makefile.", 0) == 0) return L"make";
    size_t dot = name.rfind(L'.');
    if (dot == std::wstring::npos || dot + 1 >= name.size()) return L"none";
    std::wstring e = name.substr(dot + 1);
    if (e == L"mak" || e == L"mk") return L"make";
    return e;
}

inline const LangCmds* findDefaults(const std::wstring& key) {
    for (const LangCmds& l : defaultCommands()) {
        std::wstring k;
        for (const char* p = l.ext; *p; ++p) k += (wchar_t)*p;
        if (k == key) return &l;
    }
    return nullptr;
}

// $(FILE) $(DIR) $(NAME) $(EXT) $(EXE) $(MAKE)
inline std::wstring expand(const std::wstring& cmd, const std::wstring& file, const std::wstring& make = L"make") {
    size_t slash = file.find_last_of(L"\\/");
    std::wstring dir = slash == std::wstring::npos ? L"." : file.substr(0, slash);
    if (dir.size() == 2 && dir[1] == L':') dir += L'\\';
    std::wstring base = slash == std::wstring::npos ? file : file.substr(slash + 1);
    size_t dot = base.rfind(L'.');
    std::wstring name = dot == std::wstring::npos || dot == 0 ? base : base.substr(0, dot);
    std::wstring ext = dot == std::wstring::npos || dot == 0 ? L"" : base.substr(dot);
    std::wstring dirSep = dir + (dir.back() == L'\\' ? L"" : L"\\");
    std::wstring exe = dirSep + name + L".exe";
    std::wstring o;
    for (size_t i = 0; i < cmd.size();) {
        if (cmd.compare(i, 2, L"$(") == 0) {
            size_t e = cmd.find(L')', i);
            if (e != std::wstring::npos) {
                std::wstring k = cmd.substr(i + 2, e - i - 2), v;
                bool known = true;
                if (k == L"FILE") v = file;
                else if (k == L"DIR") v = dir;
                else if (k == L"NAME") v = name;
                else if (k == L"EXT") v = ext;
                else if (k == L"EXE") v = exe;
                else if (k == L"MAKE") v = make;
                else known = false;
                if (known) {
                    // "$(DIR)\$(NAME)" with DIR = "C:\" must not become "C:\\name"
                    if (k == L"DIR" && !v.empty() && v.back() == L'\\' && e + 1 < cmd.size() && cmd[e + 1] == L'\\') v.pop_back();
                    o += v;
                    i = e + 1;
                    continue;
                }
            }
        }
        o += cmd[i++];
    }
    return o;
}

}  // namespace runp
