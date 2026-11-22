// syntax.cpp - small table-driven lexers for syntax colouring
#include "syntax.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <set>
#include <string>
#include "screen.h"

namespace {

// line-start states carried between paragraphs
enum : uint8_t {
    ST_NORMAL = 0,
    ST_BLOCK,       // /* ... */ (C family, CSS, SQL, JS ...)
    ST_PY3D,        // """ ... """
    ST_PY3S,        // ''' ... '''
    ST_MLCOMMENT,   // <!-- ... -->
    ST_INTAG,       // inside an HTML/XML tag that spans lines
    ST_TEMPLATE,    // JS `...`
    ST_PAS_PAREN,   // (* ... *)
    ST_PAS_BRACE,   // { ... }
    ST_FENCE,       // markdown ``` block
    ST_PSBLOCK,     // PowerShell <# ... #>
    ST_HEREDOC,     // PowerShell @" ... "@
};

enum Kind { K_CLIKE, K_PY, K_BAT, K_PS, K_INI, K_MARKUP, K_CSS, K_JSON, K_PAS, K_BAS, K_ASM, K_SH, K_MD, K_SQL, K_MAKE };

struct LangDef {
    const char* name;
    const char* exts;      // ";.c;.h;"
    Kind kind;
    bool icase;
    const char* keywords;  // space separated
    const char* types;
    bool preproc;          // '#' at line start
    bool slashComments;    // // and /* */
    bool hashComments;     // # to end of line
};

const LangDef kLangs[SL_COUNT] = {
    {"Text", "", K_CLIKE, false, "", "", false, false, false},
    {"C", ";.c;.h;", K_CLIKE, false,
     "auto break case const continue default do else enum extern for goto if inline register restrict return "
     "sizeof static struct switch typedef union volatile while _Bool _Complex NULL",
     "char double float int long short signed unsigned void size_t FILE bool uint8_t uint16_t uint32_t uint64_t "
     "int8_t int16_t int32_t int64_t wchar_t",
     true, true, false},
    {"C++", ";.cpp;.cc;.cxx;.hpp;.hh;.hxx;.inl;", K_CLIKE, false,
     "alignas alignof and asm auto break case catch class const constexpr const_cast continue decltype default "
     "delete do dynamic_cast else enum explicit export extern false final for friend goto if inline mutable "
     "namespace new noexcept not nullptr operator or override private protected public register "
     "reinterpret_cast return sizeof static static_assert static_cast struct switch template this throw true "
     "try typedef typeid typename union using virtual volatile while co_await co_return co_yield concept requires",
     "bool char char16_t char32_t char8_t double float int long short signed unsigned void wchar_t size_t "
     "std string vector map set unique_ptr shared_ptr uint8_t uint16_t uint32_t uint64_t int8_t int16_t int32_t int64_t",
     true, true, false},
    {"C#", ";.cs;", K_CLIKE, false,
     "abstract as base break case catch checked class const continue default delegate do else enum event "
     "explicit extern false finally fixed for foreach goto if implicit in interface internal is lock namespace "
     "new null operator out override params private protected public readonly ref return sealed sizeof "
     "stackalloc static struct switch this throw true try typeof unchecked unsafe using virtual volatile while "
     "var async await get set value yield record init",
     "bool byte char decimal double float int long object sbyte short string uint ulong ushort void dynamic",
     true, true, false},
    {"Java", ";.java;", K_CLIKE, false,
     "abstract assert break case catch class const continue default do else enum extends final finally for goto "
     "if implements import instanceof interface native new package private protected public return static "
     "strictfp super switch synchronized this throw throws transient try volatile while true false null var",
     "boolean byte char double float int long short void String Object", false, true, false},
    {"JavaScript", ";.js;.mjs;.ts;.tsx;.jsx;", K_CLIKE, false,
     "await break case catch class const continue debugger default delete do else export extends false finally "
     "for function if import in instanceof let new null return super switch this throw true try typeof var void "
     "while with yield async of undefined interface type enum implements private public protected readonly",
     "Array Boolean Date Error JSON Map Math Number Object Promise RegExp Set String Symbol console window document "
     "string number boolean any never unknown",
     false, true, false},
    {"Python", ";.py;.pyw;", K_PY, false,
     "and as assert async await break class continue def del elif else except False finally for from global if "
     "import in is lambda None nonlocal not or pass raise return True try while with yield match case self",
     "int float str list dict set tuple bool bytes object range len print open super isinstance Exception",
     false, false, true},
    {"Batch", ";.bat;.cmd;", K_BAT, true,
     "if else for in do goto call exit set setlocal endlocal echo off on not exist defined errorlevel shift pause "
     "cd chdir pushd popd rem start title cls copy del move ren mkdir md rmdir rd type find findstr choice",
     "", false, false, false},
    {"PowerShell", ";.ps1;.psm1;.psd1;", K_PS, true,
     "begin break catch class continue data define do dynamicparam else elseif end exit filter finally for "
     "foreach from function if in param process return switch throw trap try until using var while workflow "
     "-eq -ne -gt -ge -lt -le -like -notlike -match -notmatch -contains -notcontains -and -or -not -is -as",
     "string int bool array hashtable object datetime", false, false, true},
    {"INI", ";.ini;.cfg;.conf;.inf;.reg;.properties;.toml;", K_INI, true, "", "", false, false, false},
    {"HTML", ";.html;.htm;.xhtml;.php;.asp;", K_MARKUP, true, "", "", false, false, false},
    {"XML", ";.xml;.xsl;.xslt;.svg;.xaml;.csproj;.vcxproj;.config;.manifest;.plist;.rss;", K_MARKUP, false, "", "",
     false, false, false},
    {"CSS", ";.css;.scss;.less;", K_CSS, true,
     "important media import charset font-face keyframes supports", "", false, true, false},
    {"JSON", ";.json;.jsonc;.geojson;", K_JSON, false, "true false null", "", false, true, false},
    {"Pascal", ";.pas;.pp;.dpr;.inc;", K_PAS, true,
     "and array as asm begin case class const constructor destructor div do downto else end except exports file "
     "finally for function goto if implementation in inherited initialization inline interface is label library "
     "mod nil not object of or packed procedure program property raise record repeat set shl shr string then to "
     "try type unit until uses var while with xor true false",
     "integer real boolean char byte word longint shortint double single extended pointer text cardinal", false,
     false, false},
    {"BASIC", ";.bas;.bi;.vb;.vbs;.frm;", K_BAS, true,
     "and as byval byref call case const declare dim do else elseif end exit false for function gosub goto if "
     "input let loop mod next not on option or print randomize redim rem resume return select shared static step "
     "sub then to true type until wend while xor open close line locate cls screen color data read restore",
     "integer long single double string variant boolean byte object", false, false, false},
    {"Assembler", ";.asm;.s;.a86;.nasm;", K_ASM, true,
     "mov add sub mul div imul idiv inc dec and or xor not neg shl shr sal sar rol ror cmp test jmp je jne jz jnz "
     "jg jge jl jle ja jae jb jbe jc jnc call ret push pop lea int iret loop nop hlt cli sti cld std rep movs "
     "stos lods scas cmps in out xchg cbw cwd",
     "ax bx cx dx si di bp sp cs ds es ss fs gs al ah bl bh cl ch dl dh eax ebx ecx edx esi edi ebp esp rax rbx rcx "
     "rdx rsi rdi rbp rsp r8 r9 r10 r11 r12 r13 r14 r15 byte word dword qword ptr db dw dd dq segment ends proc endp "
     "org equ assume end model stack code data",
     false, false, false},
    {"Shell", ";.sh;.bash;.zsh;.ksh;", K_SH, false,
     "if then else elif fi case esac for while until do done in function select return exit break continue local "
     "export readonly declare unset shift source alias echo printf read cd test true false",
     "", false, false, true},
    {"Markdown", ";.md;.markdown;", K_MD, false, "", "", false, false, false},
    {"SQL", ";.sql;", K_SQL, true,
     "add all alter and any as asc between by case check column constraint create database default delete desc "
     "distinct drop else end exists foreign from full group having in index inner insert into is join key left "
     "like limit not null on or order outer primary references right select set table then top union unique "
     "update values view when where with begin commit rollback transaction declare procedure function returns",
     "int integer varchar char text date datetime decimal numeric float real bit bigint smallint boolean blob",
     false, false, false},
    {"Makefile", ";.mak;.mk;", K_MAKE, false, "ifeq ifneq ifdef ifndef else endif include define endef export",
     "", false, false, true},
};

struct WordSets {
    std::set<std::u32string> kw, ty;
    bool built = false;
};
WordSets gSets[SL_COUNT];

std::u32string lowerU(const std::u32string& s) {
    std::u32string o = s;
    for (auto& c : o)
        if (c >= U'A' && c <= U'Z') c += 32;
    return o;
}

const WordSets& sets(int lang) {
    WordSets& w = gSets[lang];
    if (w.built) return w;
    auto split = [](const char* s, std::set<std::u32string>& out, bool icase) {
        std::u32string cur;
        for (const char* p = s;; ++p) {
            if (*p == ' ' || *p == 0) {
                if (!cur.empty()) out.insert(icase ? lowerU(cur) : cur);
                cur.clear();
                if (!*p) break;
            } else cur += (char32_t)(unsigned char)*p;
        }
    };
    split(kLangs[lang].keywords, w.kw, kLangs[lang].icase);
    split(kLangs[lang].types, w.ty, kLangs[lang].icase);
    w.built = true;
    return w;
}

bool isIdStart(char32_t c) { return (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || c == U'_' || c >= 0x80; }
bool isId(char32_t c) { return isIdStart(c) || (c >= U'0' && c <= U'9'); }
bool isDigit(char32_t c) { return c >= U'0' && c <= U'9'; }

// lex one line: fills cls (may be null) and returns the end state
uint8_t lexLine(int lang, const std::vector<Ch>& t, uint8_t state, std::vector<uint8_t>* cls) {
    const LangDef& L = kLangs[lang];
    const int n = (int)t.size();
    if (cls) cls->assign(n, SY_TEXT);
    auto C = [&](int i) -> char32_t { return i >= 0 && i < n ? (char32_t)t[i].c : 0; };
    auto mark = [&](int a, int b, uint8_t c) {
        if (!cls) return;
        for (int k = std::max(0, a); k < b && k < n; ++k) (*cls)[k] = c;
    };
    auto startsWith = [&](int i, const char* s) {
        for (int k = 0; s[k]; ++k)
            if (C(i + k) != (char32_t)(unsigned char)s[k]) return false;
        return true;
    };
    auto startsWithI = [&](int i, const char* s) {
        for (int k = 0; s[k]; ++k) {
            char32_t c = C(i + k);
            if (c >= U'A' && c <= U'Z') c += 32;
            if (c != (char32_t)(unsigned char)s[k]) return false;
        }
        return true;
    };
    const WordSets& W = sets(lang);
    int i = 0;
    // ---- continue multi-line constructs
    auto closeBlock = [&](const char* close, uint8_t cl) {
        int len = (int)strlen(close);
        for (int k = i; k + len <= n; ++k)
            if (startsWith(k, close)) {
                mark(i, k + len, cl);
                i = k + len;
                state = ST_NORMAL;
                return;
            }
        mark(i, n, cl);
        i = n;
    };
    switch (state) {
        case ST_BLOCK: closeBlock("*/", SY_COMMENT); break;
        case ST_PY3D: closeBlock("\"\"\"", SY_STRING); break;
        case ST_PY3S: closeBlock("'''", SY_STRING); break;
        case ST_MLCOMMENT: closeBlock("-->", SY_COMMENT); break;
        case ST_TEMPLATE: closeBlock("`", SY_STRING); break;
        case ST_PAS_PAREN: closeBlock("*)", SY_COMMENT); break;
        case ST_PAS_BRACE: closeBlock("}", SY_COMMENT); break;
        case ST_PSBLOCK: closeBlock("#>", SY_COMMENT); break;
        case ST_HEREDOC: closeBlock("\"@", SY_STRING); break;
        case ST_FENCE:
            if (startsWith(0, "```")) {
                mark(0, n, SY_PREPROC);
                return ST_NORMAL;
            }
            mark(0, n, SY_STRING);
            return ST_FENCE;
        default: break;
    }
    if (i >= n && state != ST_INTAG) return state;

    // ---- whole-line forms
    int first = 0;
    while (first < n && (C(first) == U' ' || C(first) == U'\t')) ++first;
    switch (L.kind) {
        case K_INI:
            if (C(first) == U';' || C(first) == U'#') {
                mark(first, n, SY_COMMENT);
                return ST_NORMAL;
            }
            if (C(first) == U'[') {
                mark(first, n, SY_KEYWORD);
                return ST_NORMAL;
            }
            for (int k = first; k < n; ++k)
                if (C(k) == U'=' || C(k) == U':') {
                    mark(first, k, SY_ATTR);
                    mark(k, k + 1, SY_OPERATOR);
                    mark(k + 1, n, SY_STRING);
                    return ST_NORMAL;
                }
            return ST_NORMAL;
        case K_MD:
            if (startsWith(first, "```")) {
                mark(0, n, SY_PREPROC);
                return ST_FENCE;
            }
            if (C(first) == U'#') {
                mark(0, n, SY_HEADING);
                return ST_NORMAL;
            }
            if (C(first) == U'>') mark(first, n, SY_COMMENT);
            if ((C(first) == U'-' || C(first) == U'*' || C(first) == U'+') && C(first + 1) == U' ') mark(first, first + 1, SY_KEYWORD);
            for (int k = 0; k < n; ++k) {  // `code` and **bold**
                if (C(k) == U'`') {
                    int e = k + 1;
                    while (e < n && C(e) != U'`') ++e;
                    mark(k, e + 1, SY_STRING);
                    k = e;
                } else if (C(k) == U'*' && C(k + 1) == U'*') {
                    int e = k + 2;
                    while (e + 1 < n && !(C(e) == U'*' && C(e + 1) == U'*')) ++e;
                    mark(k, e + 2, SY_KEYWORD);
                    k = e + 1;
                } else if (C(k) == U'[') {
                    int e = k;
                    while (e < n && C(e) != U')') ++e;
                    if (e < n) mark(k, e + 1, SY_TAG);
                    k = e;
                }
            }
            return ST_NORMAL;
        case K_BAT:
            if (startsWithI(first, "rem") && (first + 3 >= n || C(first + 3) == U' ')) {
                mark(first, n, SY_COMMENT);
                return ST_NORMAL;
            }
            if (startsWith(first, "::")) {
                mark(first, n, SY_COMMENT);
                return ST_NORMAL;
            }
            if (C(first) == U':') {
                mark(first, n, SY_PREPROC);
                return ST_NORMAL;
            }
            if (C(first) == U'@') mark(first, first + 1, SY_OPERATOR);
            break;
        case K_ASM:
            break;
        case K_MAKE:
            if (C(0) == U'\t') break;
            for (int k = first; k < n; ++k)
                if (C(k) == U':' && C(k + 1) != U'=') {
                    mark(first, k, SY_TAG);
                    break;
                } else if (C(k) == U'=' || C(k) == U'#') break;
            break;
        default: break;
    }
    if (L.preproc && C(first) == U'#') {
        // preprocessor line (comments still recognised)
        int e = n;
        for (int k = first; k + 1 < n; ++k)
            if (C(k) == U'/' && (C(k + 1) == U'/' || C(k + 1) == U'*')) {
                e = k;
                break;
            }
        mark(first, e, SY_PREPROC);
        // a quoted/angled include name as a string
        for (int k = first; k < e; ++k)
            if (C(k) == U'"' || C(k) == U'<') {
                char32_t close = C(k) == U'"' ? U'"' : U'>';
                int q = k + 1;
                while (q < e && C(q) != close) ++q;
                if (q < e) mark(k, q + 1, SY_STRING);
                break;
            }
        i = e;
        if (i >= n) return ST_NORMAL;
    }

    // ---- markup (HTML/XML)
    if (L.kind == K_MARKUP) {
        bool inTag = state == ST_INTAG;
        while (i < n) {
            if (!inTag) {
                if (startsWith(i, "<!--")) {
                    int e = i + 4;
                    bool closed = false;
                    for (; e + 2 < n + 1 && e < n; ++e)
                        if (startsWith(e, "-->")) {
                            closed = true;
                            break;
                        }
                    if (!closed) {
                        mark(i, n, SY_COMMENT);
                        return ST_MLCOMMENT;
                    }
                    mark(i, e + 3, SY_COMMENT);
                    i = e + 3;
                    continue;
                }
                if (C(i) == U'<') {
                    int e = i + 1;
                    if (C(e) == U'/' || C(e) == U'?' || C(e) == U'!') ++e;
                    while (e < n && (isId(C(e)) || C(e) == U':' || C(e) == U'-' || C(e) == U'.')) ++e;
                    mark(i, e, SY_TAG);
                    i = e;
                    inTag = true;
                    continue;
                }
                if (C(i) == U'&') {
                    int e = i + 1;
                    while (e < n && e - i < 10 && C(e) != U';' && C(e) != U' ') ++e;
                    if (C(e) == U';') {
                        mark(i, e + 1, SY_NUMBER);
                        i = e + 1;
                        continue;
                    }
                }
                ++i;
                continue;
            }
            // inside a tag: attributes, values, the closing >
            char32_t c = C(i);
            if (c == U'>' || (c == U'/' && C(i + 1) == U'>') || (c == U'?' && C(i + 1) == U'>')) {
                int e = c == U'>' ? i + 1 : i + 2;
                mark(i, e, SY_TAG);
                i = e;
                inTag = false;
                continue;
            }
            if (c == U'"' || c == U'\'') {
                int e = i + 1;
                while (e < n && C(e) != c) ++e;
                mark(i, e + 1, SY_STRING);
                i = e + 1;
                continue;
            }
            if (isIdStart(c)) {
                int e = i;
                while (e < n && (isId(C(e)) || C(e) == U':' || C(e) == U'-')) ++e;
                mark(i, e, SY_ATTR);
                i = e;
                continue;
            }
            ++i;
        }
        return inTag ? ST_INTAG : ST_NORMAL;
    }

    // ---- token loop (code languages)
    while (i < n) {
        char32_t c = C(i);
        // comments
        if (L.slashComments && c == U'/' && C(i + 1) == U'/') {
            mark(i, n, SY_COMMENT);
            return ST_NORMAL;
        }
        if (L.slashComments && c == U'/' && C(i + 1) == U'*') {
            int e = i + 2;
            for (; e + 1 < n; ++e)
                if (C(e) == U'*' && C(e + 1) == U'/') break;
            if (e + 1 >= n) {
                mark(i, n, SY_COMMENT);
                return ST_BLOCK;
            }
            mark(i, e + 2, SY_COMMENT);
            i = e + 2;
            continue;
        }
        if (L.kind == K_PS && c == U'<' && C(i + 1) == U'#') {
            int e = i + 2;
            for (; e + 1 < n; ++e)
                if (C(e) == U'#' && C(e + 1) == U'>') break;
            if (e + 1 >= n) {
                mark(i, n, SY_COMMENT);
                return ST_PSBLOCK;
            }
            mark(i, e + 2, SY_COMMENT);
            i = e + 2;
            continue;
        }
        if (L.hashComments && c == U'#' && !(L.kind == K_SH && i > 0 && C(i - 1) == U'$')) {
            mark(i, n, SY_COMMENT);
            return ST_NORMAL;
        }
        if ((L.kind == K_SQL || L.kind == K_CSS) && c == U'/' && C(i + 1) == U'*') {
            int e = i + 2;
            for (; e + 1 < n; ++e)
                if (C(e) == U'*' && C(e + 1) == U'/') break;
            if (e + 1 >= n) {
                mark(i, n, SY_COMMENT);
                return ST_BLOCK;
            }
            mark(i, e + 2, SY_COMMENT);
            i = e + 2;
            continue;
        }
        if (L.kind == K_SQL && c == U'-' && C(i + 1) == U'-') {
            mark(i, n, SY_COMMENT);
            return ST_NORMAL;
        }
        if (L.kind == K_ASM && c == U';') {
            mark(i, n, SY_COMMENT);
            return ST_NORMAL;
        }
        if (L.kind == K_BAS && (c == U'\'' || (startsWithI(i, "rem") && (i == first) && !isId(C(i + 3))))) {
            mark(i, n, SY_COMMENT);
            return ST_NORMAL;
        }
        if (L.kind == K_PAS) {
            if (c == U'/' && C(i + 1) == U'/') {
                mark(i, n, SY_COMMENT);
                return ST_NORMAL;
            }
            if (c == U'{' || (c == U'(' && C(i + 1) == U'*')) {
                bool brace = c == U'{';
                int e = i + (brace ? 1 : 2);
                bool closed = false;
                for (; e < n; ++e)
                    if (brace ? C(e) == U'}' : (C(e) == U'*' && C(e + 1) == U')')) {
                        closed = true;
                        break;
                    }
                bool directive = brace && C(i + 1) == U'$';
                if (!closed) {
                    mark(i, n, directive ? SY_PREPROC : SY_COMMENT);
                    return brace ? ST_PAS_BRACE : ST_PAS_PAREN;
                }
                int end = brace ? e + 1 : e + 2;
                mark(i, end, directive ? SY_PREPROC : SY_COMMENT);
                i = end;
                continue;
            }
        }
        // strings
        if (L.kind == K_PY && (startsWith(i, "\"\"\"") || startsWith(i, "'''"))) {
            const char* q = c == U'"' ? "\"\"\"" : "'''";
            int e = i + 3;
            for (; e + 2 < n + 0 && e < n; ++e)
                if (startsWith(e, q)) break;
            if (e >= n || !startsWith(e, q)) {
                mark(i, n, SY_STRING);
                return c == U'"' ? ST_PY3D : ST_PY3S;
            }
            mark(i, e + 3, SY_STRING);
            i = e + 3;
            continue;
        }
        if (L.kind == K_PS && c == U'@' && C(i + 1) == U'"' && i + 2 >= n) {
            mark(i, n, SY_STRING);
            return ST_HEREDOC;
        }
        if (L.kind == K_CLIKE && lang == SL_JS && c == U'`') {
            int e = i + 1;
            while (e < n && C(e) != U'`') ++e;
            if (e >= n) {
                mark(i, n, SY_STRING);
                return ST_TEMPLATE;
            }
            mark(i, e + 1, SY_STRING);
            i = e + 1;
            continue;
        }
        bool quote = c == U'"' || (c == U'\'' && L.kind != K_BAS && L.kind != K_BAT && L.kind != K_ASM &&
                                   !(L.kind == K_SQL && false));
        if (L.kind == K_BAT && c == U'\'') quote = false;
        if (quote) {
            int e = i + 1;
            bool esc = L.kind != K_PAS && L.kind != K_SQL && L.kind != K_BAS && L.kind != K_BAT;
            while (e < n && C(e) != c) {
                if (esc && C(e) == U'\\') ++e;
                ++e;
            }
            mark(i, e + 1, SY_STRING);
            i = e + 1;
            continue;
        }
        // variables
        if ((L.kind == K_PS || L.kind == K_SH || L.kind == K_MAKE) && c == U'$') {
            int e = i + 1;
            if (C(e) == U'{' || C(e) == U'(') {
                char32_t close = C(e) == U'{' ? U'}' : U')';
                while (e < n && C(e) != close) ++e;
                ++e;
            } else
                while (e < n && (isId(C(e)) || C(e) == U':')) ++e;
            mark(i, e, SY_VARIABLE);
            i = std::max(e, i + 1);
            continue;
        }
        if (L.kind == K_BAT && (c == U'%' || c == U'!')) {
            int e = i + 1;
            if (C(e) == U'~' || isDigit(C(e)) || C(e) == U'*') {
                while (e < n && (isId(C(e)) || C(e) == U'~')) ++e;
                mark(i, e, SY_VARIABLE);
                i = e;
                continue;
            }
            while (e < n && C(e) != c && C(e) != U' ') ++e;
            if (C(e) == c) {
                mark(i, e + 1, SY_VARIABLE);
                i = e + 1;
                continue;
            }
        }
        if (L.kind == K_CSS && (c == U'#' || c == U'.') && isIdStart(C(i + 1)) && (i == first || C(i - 1) == U' ')) {
            int e = i + 1;
            while (e < n && (isId(C(e)) || C(e) == U'-')) ++e;
            mark(i, e, SY_TAG);
            i = e;
            continue;
        }
        // numbers
        if (isDigit(c) || (c == U'.' && isDigit(C(i + 1)))) {
            if (i > 0 && isId(C(i - 1))) {
                ++i;
                continue;
            }
            int e = i;
            if (c == U'0' && (C(i + 1) == U'x' || C(i + 1) == U'X')) e += 2;
            while (e < n && (isId(C(e)) || C(e) == U'.' ||
                             ((C(e) == U'+' || C(e) == U'-') && (C(e - 1) == U'e' || C(e - 1) == U'E'))))
                ++e;
            mark(i, e, SY_NUMBER);
            i = e;
            continue;
        }
        // words
        if (isIdStart(c) || (L.kind == K_PS && c == U'-' && isIdStart(C(i + 1)))) {
            int e = i + 1;
            while (e < n && (isId(C(e)) || (L.kind == K_CSS && C(e) == U'-') || (L.kind == K_PS && C(e) == U'-'))) ++e;
            std::u32string w;
            for (int k = i; k < e; ++k) w += C(k);
            if (L.icase) w = lowerU(w);
            if (W.kw.count(w)) mark(i, e, SY_KEYWORD);
            else if (W.ty.count(w)) mark(i, e, SY_TYPE);
            else if (L.kind == K_JSON) {
            } else if (L.kind == K_CSS) {
                int k = e;
                while (k < n && C(k) == U' ') ++k;
                if (C(k) == U':') mark(i, e, SY_ATTR);
            } else if (L.kind == K_ASM && C(e) == U':') mark(i, e + 1, SY_TAG);
            i = e;
            continue;
        }
        if (L.kind == K_JSON && c == U':') {  // keys are the strings before a colon
            if (cls)
                for (int k = i - 1; k >= 0; --k) {
                    if ((*cls)[k] == SY_STRING) (*cls)[k] = SY_ATTR;
                    else if (C(k) != U' ') break;
                }
        }
        if (std::strchr("+-*/%=<>!&|^~?:;,.()[]{}@", (int)(c < 128 ? c : 0)) && c) mark(i, i + 1, SY_OPERATOR);
        ++i;
    }
    return ST_NORMAL;
}

}  // namespace

int synLangFor(const std::wstring& path) {
    std::wstring name = path;
    size_t slash = name.find_last_of(L"\\/");
    if (slash != std::wstring::npos) name = name.substr(slash + 1);
    std::string lname;
    for (wchar_t c : name) lname += (char)(c < 128 ? tolower(c) : '_');
    if (lname == "makefile" || lname == "gnumakefile") return SL_MAKE;
    size_t dot = lname.rfind('.');
    if (dot == std::string::npos) return SL_NONE;
    std::string key = ";" + lname.substr(dot) + ";";
    for (int l = 1; l < SL_COUNT; ++l)
        if (strstr(kLangs[l].exts, key.c_str())) return l;
    return SL_NONE;
}

const char* synLangName(int lang) { return (lang >= 0 && lang < SL_COUNT) ? kLangs[lang].name : "Text"; }

int synLangByName(const std::string& name) {
    std::string n;
    for (char c : name) n += (char)tolower((unsigned char)c);
    for (int l = 0; l < SL_COUNT; ++l) {
        std::string k;
        for (const char* p = kLangs[l].name; *p; ++p) k += (char)tolower((unsigned char)*p);
        if (k == n) return l;
    }
    if (n == "cpp" || n == "c++") return SL_CPP;
    if (n == "js" || n == "ts") return SL_JS;
    if (n == "py") return SL_PY;
    if (n == "bat" || n == "cmd") return SL_BAT;
    if (n == "ps1" || n == "ps") return SL_PS;
    if (n == "sh" || n == "bash") return SL_SH;
    if (n == "md") return SL_MD;
    if (n == "asm") return SL_ASM;
    return SL_NONE;
}

void synLine(Document& d, int lang, int p, std::vector<uint8_t>& out) {
    out.clear();
    if (p < 0 || p >= (int)d.paras.size()) return;
    if (lang <= SL_NONE || lang >= SL_COUNT) {
        out.assign(d.paras[p].t.size(), SY_TEXT);
        return;
    }
    if (d.synLang != lang) {
        d.synLang = lang;
        d.synState.clear();
        d.synDirty = 0;
    }
    // states [0, valid) are good; state[k] = state at the start of paragraph k
    int valid = std::min((int)d.synState.size(), d.synDirty + 1);
    if (valid < 1) valid = 0;
    d.synState.resize(valid);
    if (d.synState.empty()) d.synState.push_back(ST_NORMAL);
    while ((int)d.synState.size() <= p) {
        int k = (int)d.synState.size() - 1;
        d.synState.push_back(lexLine(lang, d.paras[k].t, d.synState[k], nullptr));
    }
    d.synDirty = 0x3fffffff;  // everything cached is valid until the next change
    lexLine(lang, d.paras[p].t, d.synState[p], &out);
}

uint8_t synAttr(int cls, uint8_t baseAttr, int style) {
    uint8_t bg = baseAttr & 0xF0, fg = baseAttr & 0x0F;
    bool dark = (bg >> 4) == BLACK || (bg >> 4) == BLUE;
    auto on = [&](uint8_t f) {
        if ((bg >> 4) == f) f ^= 8;  // never the background colour itself (dark grey on black stays grey)
        return (uint8_t)(bg | f);
    };
    if (style == 2) {  // monochrome: keywords bright, comments dim
        switch (cls) {
            case SY_KEYWORD: case SY_PREPROC: case SY_TAG: case SY_HEADING: return on(WHITE);
            case SY_COMMENT: return on(DARKGRAY);
            default: return baseAttr;
        }
    }
    if (style == 1) {  // Brief / QEdit flavour
        switch (cls) {
            case SY_KEYWORD: return on(WHITE);
            case SY_TYPE: return on(LIGHTCYAN);
            case SY_STRING: return on(LIGHTGREEN);
            case SY_NUMBER: return on(LIGHTMAGENTA);
            case SY_COMMENT: return on(dark ? LIGHTGRAY : DARKGRAY);
            case SY_PREPROC: return on(LIGHTRED);
            case SY_OPERATOR: return on(dark ? YELLOW : BROWN);
            case SY_TAG: return on(YELLOW);
            case SY_ATTR: return on(LIGHTCYAN);
            case SY_HEADING: return on(WHITE);
            case SY_VARIABLE: return on(LIGHTGREEN);
            default: return baseAttr;
        }
    }
    // Borland C++ 3.1 defaults on blue: keywords white, comments light grey, strings/numbers light cyan,
    // preprocessor light green, identifiers yellow (the base)
    switch (cls) {
        case SY_KEYWORD: return on(WHITE);
        case SY_TYPE: return on(WHITE);
        case SY_STRING: return on(LIGHTCYAN);
        case SY_NUMBER: return on(LIGHTCYAN);
        case SY_COMMENT: return on(dark ? LIGHTGRAY : DARKGRAY);
        case SY_PREPROC: return on(LIGHTGREEN);
        case SY_OPERATOR: return (uint8_t)(bg | fg);
        case SY_TAG: return on(WHITE);
        case SY_ATTR: return on(LIGHTGREEN);
        case SY_HEADING: return on(WHITE);
        case SY_VARIABLE: return on(LIGHTGREEN);
        default: return baseAttr;
    }
}

bool matchBracket(const Document& d, Pos at, Pos& bracket, Pos& match) {
    static const char32_t open[] = U"([{", close[] = U")]}";
    auto kind = [&](char32_t c, int& dir, char32_t& partner) {
        for (int k = 0; k < 3; ++k) {
            if (c == open[k]) {
                dir = 1;
                partner = close[k];
                return true;
            }
            if (c == close[k]) {
                dir = -1;
                partner = open[k];
                return true;
            }
        }
        return false;
    };
    if (at.p < 0 || at.p >= (int)d.paras.size()) return false;
    const auto& t = d.paras[at.p].t;
    int dir = 0;
    char32_t partner = 0, self = 0;
    Pos b = at;
    if (at.o < (int)t.size() && kind(t[at.o].c, dir, partner)) self = t[at.o].c;
    else if (at.o > 0 && at.o <= (int)t.size() && kind(t[at.o - 1].c, dir, partner)) {
        self = t[at.o - 1].c;
        b.o = at.o - 1;
    } else return false;
    int depth = 0, scanned = 0;
    Pos q = b;
    while (true) {
        // step
        if (dir > 0) {
            if (++q.o >= (int)d.paras[q.p].t.size()) {
                do {
                    if (++q.p >= (int)d.paras.size()) return false;
                } while (d.paras[q.p].t.empty());
                q.o = 0;
            }
        } else {
            if (--q.o < 0) {
                do {
                    if (--q.p < 0) return false;
                } while (d.paras[q.p].t.empty());
                q.o = (int)d.paras[q.p].t.size() - 1;
            }
        }
        if (++scanned > 200000) return false;
        char32_t c = d.paras[q.p].t[q.o].c;
        if (c == self) ++depth;
        else if (c == partner) {
            if (depth == 0) {
                bracket = b;
                match = q;
                return true;
            }
            --depth;
        }
    }
}
