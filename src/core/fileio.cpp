#include "fileio.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <windows.h>
#include "layout.h"
#include "util.h"
#include "vgafont.h"
#include "worddoc.h"
#include "third_party/miniz.h"

// ============================================================ basics
std::u32string gRevisionAuthor;

// revisions and comments we write are dated now (UTC)
static SYSTEMTIME utcNow() {
    SYSTEMTIME t;
    GetSystemTime(&t);
    return t;
}
static std::string isoDate(const SYSTEMTIME& t) {  // 2026-10-12T14:30:00Z
    char b[32];
    snprintf(b, sizeof b, "%04u-%02u-%02uT%02u:%02u:%02uZ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return b;
}
static long rtfDttm(const SYSTEMTIME& t) {  // RTF packed date: minute, hour, day, month, year-1900, weekday
    return (long)(t.wMinute | (t.wHour << 6) | (t.wDay << 11) | (t.wMonth << 16) | ((t.wYear - 1900) << 20) |
                  ((unsigned long)t.wDayOfWeek << 29));
}
static std::u32string isoFromDttm(long v) {
    unsigned long u = (unsigned long)v;
    char b[32];
    snprintf(b, sizeof b, "%04lu-%02lu-%02luT%02lu:%02lu:00Z", ((u >> 20) & 0x1FF) + 1900, (u >> 16) & 0xF, (u >> 11) & 0x1F,
             (u >> 6) & 0x1F, u & 0x3F);
    return fromUtf8(b);
}
static std::u32string revisionAuthor() { return gRevisionAuthor.empty() ? std::u32string(U"RetroWrite") : gRevisionAuthor; }

// ---------------------------------------------------------------- headers, page numbers, styles
static std::u32string romanNumeral(int n, bool upper) {
    static const struct { int v; const char* s; } tab[] = {{1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"}, {100, "c"}, {90, "xc"},
                                                         {50, "l"}, {40, "xl"}, {10, "x"}, {9, "ix"}, {5, "v"}, {4, "iv"}, {1, "i"}};
    if (n <= 0 || n >= 4000) return itou(n);
    std::u32string o;
    for (auto& t : tab)
        while (n >= t.v) {
            for (const char* c = t.s; *c; ++c) o += (char32_t)(upper ? toupper((unsigned char)*c) : *c);
            n -= t.v;
        }
    return o;
}

std::u32string pageNumberText(const DocSettings& s, int page) {
    int n = s.pageNumStart + page - 1;
    return s.pageNumFmt == 1 ? romanNumeral(n, false) : s.pageNumFmt == 2 ? romanNumeral(n, true) : itou(n);
}

std::u32string fieldText(const DocSettings& s, char32_t field, int page, int pages) {
    if (field == FIELD_PAGE) return pageNumberText(s, page);
    if (field == FIELD_PAGES) return itou(pages);  // like Word's NUMPAGES: how many, not the last number
    return U"";
}

// Word's style id for one of ours: "Heading1", "Title", or the name without spaces
static std::string styleIdOf(const StyleDef& st) {
    std::string id;
    for (char32_t c : st.name)
        if ((c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') || (c >= U'0' && c <= U'9')) id += (char)c;
    return id.empty() ? std::string("Style") : id;
}

// a mail-merge field «Name» starting at t[i] (not a statement like «IF ...» or «DATA ...»)
static bool mergeFieldAt(const std::vector<Ch>& t, size_t i, size_t& end, std::u32string& name) {
    if (i >= t.size() || t[i].c != 0xAB) return false;
    name.clear();
    for (size_t j = i + 1; j < t.size() && j < i + 64; ++j) {
        char32_t c = t[j].c;
        if (c == 0xBB) {
            if (name.empty()) return false;
            static const char* stmts[] = {"IF", "ELSE", "ENDIF", "DATA", "NEXT", "SET", "ASK", "INCLUDE", "NEXTIF", "SKIPIF", nullptr};
            std::u32string up;
            for (char32_t k : name) up += (k >= U'a' && k <= U'z') ? k - 32 : k;
            for (int q = 0; stmts[q]; ++q)
                if (up == fromUtf8(stmts[q])) return false;
            end = j + 1;
            return true;
        }
        bool ok = (c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') || (c >= U'0' && c <= U'9') || c == U'_' || c >= 0xC0;
        if (!ok || isSpecialChar(c)) return false;
        name += c;
    }
    return false;
}
bool readFileBytes(const std::wstring& path, std::string& out) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    out.clear();
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}

bool writeFileBytes(const std::wstring& path, const std::string& data) {
    // write to a temp file then replace, so a failed save never eats the original
    std::wstring tmp = path + L".rw$";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        _wremove(tmp.c_str());
        return false;
    }
    _wremove(path.c_str());
    if (_wrename(tmp.c_str(), path.c_str()) != 0) {
        _wremove(tmp.c_str());
        return false;
    }
    return true;
}

FileFmt fmtFromExt(const std::wstring& ext) {
    if (ext == L".docx" || ext == L".docm") return FMT_DOCX;
    if (ext == L".rtf") return FMT_RTF;
    if (ext == L".doc" || ext == L".dot") return FMT_RTF;  // Word reads RTF under a .doc name (WordPad saved .doc this way)
    return FMT_TXT;
}

static void normalize(std::vector<Para>& v) {
    if (v.empty()) v.resize(1);
}

// ============================================================ TEXT
static int g_lossy = 0;
int lastSaveLossy() { return g_lossy; }

const char* encName(TextEnc e, bool bom) {
    switch (e) {
        case ENC_UTF8: return bom ? "UTF-8 BOM" : "UTF-8";
        case ENC_CP437: return "DOS-437";
        case ENC_CP1252: return "ANSI-1252";
        case ENC_UTF16LE: return "UTF-16LE";
        case ENC_UTF16BE: return "UTF-16BE";
        default: return "Auto";
    }
}
const char* eolName(Eol e) { return e == EOL_LF ? "LF" : e == EOL_CR ? "CR" : "CRLF"; }

bool fileStamp(const std::wstring& path, unsigned long long& mtime, long long& size) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa)) return false;
    mtime = ((unsigned long long)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime;
    size = ((long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    return true;
}

static std::u32string fromUtf16(const std::string& raw, size_t start, bool be) {
    std::u32string s;
    s.reserve((raw.size() - start) / 2);
    for (size_t i = start; i + 1 < raw.size(); i += 2) {
        unsigned u = be ? ((unsigned char)raw[i] << 8 | (unsigned char)raw[i + 1])
                        : ((unsigned char)raw[i] | (unsigned char)raw[i + 1] << 8);
        if (u >= 0xD800 && u < 0xDC00 && i + 3 < raw.size()) {
            unsigned v = be ? ((unsigned char)raw[i + 2] << 8 | (unsigned char)raw[i + 3])
                            : ((unsigned char)raw[i + 2] | (unsigned char)raw[i + 3] << 8);
            if (v >= 0xDC00 && v < 0xE000) {
                s += (char32_t)(0x10000 + ((u - 0xD800) << 10) + (v - 0xDC00));
                i += 2;
                continue;
            }
        }
        s += (char32_t)u;
    }
    return s;
}

static void putUtf16(std::string& o, char32_t c, bool be) {
    auto put = [&](unsigned u) {
        if (be) { o += (char)(u >> 8); o += (char)(u & 0xFF); }
        else { o += (char)(u & 0xFF); o += (char)(u >> 8); }
    };
    if (c >= 0x10000) {
        c -= 0x10000;
        put(0xD800 + (unsigned)(c >> 10));
        put(0xDC00 + (unsigned)(c & 0x3FF));
    } else put((unsigned)c);
}

static bool loadText(const std::string& raw, Document& d, TextEnc enc) {
    std::u32string s;
    const unsigned char* u = (const unsigned char*)raw.data();
    size_t n = raw.size();
    d.bom = false;
    if (n >= 2 && u[0] == 0xFF && u[1] == 0xFE && enc != ENC_CP437 && enc != ENC_CP1252) {
        s = fromUtf16(raw, 2, false), d.textEnc = ENC_UTF16LE, d.bom = true;
    } else if (n >= 2 && u[0] == 0xFE && u[1] == 0xFF && enc != ENC_CP437 && enc != ENC_CP1252) {
        s = fromUtf16(raw, 2, true), d.textEnc = ENC_UTF16BE, d.bom = true;
    } else if (n >= 3 && u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF && enc != ENC_CP437 && enc != ENC_CP1252) {
        s = fromUtf8(raw.substr(3)), d.textEnc = ENC_UTF8, d.bom = true;
    } else if (enc == ENC_UTF16LE || enc == ENC_UTF16BE) {
        s = fromUtf16(raw, 0, enc == ENC_UTF16BE), d.textEnc = enc;
    } else if (enc == ENC_CP437) {
        s = fromCodepage(raw, 437), d.textEnc = ENC_CP437;
    } else if (enc == ENC_CP1252) {
        s = fromCodepage(raw, 1252), d.textEnc = ENC_CP1252;
    } else if (enc == ENC_UTF8) {
        s = fromUtf8(raw), d.textEnc = ENC_UTF8;
    } else {
        // UTF-16 without a BOM: lots of zero bytes on one side
        size_t zEven = 0, zOdd = 0, m = std::min(n, (size_t)65536) & ~(size_t)1;
        for (size_t i = 0; i < m; i += 2) {
            if (!u[i]) ++zEven;
            if (!u[i + 1]) ++zOdd;
        }
        if (m >= 4 && zOdd * 10 > m / 2 * 4 && zEven * 20 < m / 2) {
            s = fromUtf16(raw, 0, false), d.textEnc = ENC_UTF16LE;
        } else if (m >= 4 && zEven * 10 > m / 2 * 4 && zOdd * 20 < m / 2) {
            s = fromUtf16(raw, 0, true), d.textEnc = ENC_UTF16BE;
        } else {
            bool valid = true;
            s = fromUtf8(raw, &valid);
            d.textEnc = ENC_UTF8;
            if (!valid) {
                // DOS file? lots of box-drawing range bytes suggests code page 437
                size_t box = 0, hi = 0;
                for (unsigned char c : raw) {
                    if (c >= 0x80) ++hi;
                    if (c >= 0xB0 && c <= 0xDF) ++box;
                }
                d.textEnc = box * 2 > hi ? ENC_CP437 : ENC_CP1252;
                s = fromCodepage(raw, d.textEnc == ENC_CP437 ? 437 : 1252);
            }
        }
    }
    while (!s.empty() && s.back() == 0x1A) s.pop_back();  // DOS EOF marker
    // line endings: remember the most common one
    size_t crlf = 0, lf = 0, cr = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == U'\r') {
            if (i + 1 < s.size() && s[i + 1] == U'\n') ++crlf, ++i;
            else ++cr;
        } else if (s[i] == U'\n') ++lf;
    }
    d.eol = (lf > crlf && lf >= cr) ? EOL_LF : (cr > crlf && cr > lf) ? EOL_CR : EOL_CRLF;
    d.mixedEol = (crlf > 0) + (lf > 0) + (cr > 0) > 1;
    // a final newline ends the last line; it doesn't start a new empty one
    d.finalNewline = !s.empty() && (s.back() == U'\n' || s.back() == U'\r');
    if (!s.empty() && s.back() == U'\n') s.pop_back();
    if (!s.empty() && s.back() == U'\r') s.pop_back();
    Frag f = Document::fragFromText(s);
    d.paras = std::move(f);
    normalize(d.paras);
    return true;
}

static std::string saveText(const Document& d, TextEnc enc) {
    bool bom = false;
    if (enc == ENC_AUTO) enc = d.textEnc, bom = d.bom;
    if (enc == ENC_AUTO) enc = ENC_UTF8;
    if (enc == ENC_UTF16LE || enc == ENC_UTF16BE) bom = bom || enc != d.textEnc || d.bom;
    const char* nl = d.eol == EOL_LF ? "\n" : d.eol == EOL_CR ? "\r" : "\r\n";
    bool w16 = enc == ENC_UTF16LE || enc == ENC_UTF16BE, be = enc == ENC_UTF16BE;
    g_lossy = 0;
    std::string out;
    size_t total = 0;
    for (const Para& P : d.paras) total += P.t.size() + 2;
    out.reserve(w16 ? total * 2 + 2 : total + 3);
    auto putAscii = [&](const char* a) {
        for (; *a; ++a) {
            if (w16) putUtf16(out, (char32_t)*a, be);
            else out += *a;
        }
    };
    if (bom) {
        if (enc == ENC_UTF8) out += "\xEF\xBB\xBF";
        else if (w16) putUtf16(out, 0xFEFF, be);
    }
    unsigned char rev[0x2600] = {0};  // CP437 reverse map for the BMP range it covers
    std::map<char32_t, unsigned char> revHi;
    if (enc == ENC_CP437)
        for (int i = 128; i < 256; ++i) {
            char32_t c = cp437_to_uni[i];
            if (c < 0x2600) rev[c] = (unsigned char)i;
            else revHi[c] = (unsigned char)i;
        }
    for (size_t i = 0; i < d.paras.size(); ++i) {
        const Para& P = d.paras[i];
        if (i) putAscii(nl);
        if (P.pageBefore && i) putAscii("\f");
        for (const Ch& ch : P.t) {
            char32_t c = ch.c;
            if ((ch.a & A_DEL) || isCommentRef(c)) continue;  // plain text: the document as revised, no comments
            if (w16) putUtf16(out, c, be);
            else if (enc == ENC_CP437) {
                if (c < 128) out += (char)c;
                else {
                    unsigned char b = 0;
                    if (c < 0x2600) b = rev[c];
                    else {
                        auto it = revHi.find(c);
                        if (it != revHi.end()) b = it->second;
                    }
                    if (b) out += (char)b;
                    else out += '?', ++g_lossy;
                }
            } else if (enc == ENC_CP1252) {
                int b = uniToCp1252(c);
                if (b >= 0) out += (char)b;
                else out += '?', ++g_lossy;
            } else {
                if (c < 0x80) out += (char)c;
                else if (c < 0x800) out += (char)(0xC0 | c >> 6), out += (char)(0x80 | (c & 0x3F));
                else if (c < 0x10000)
                    out += (char)(0xE0 | c >> 12), out += (char)(0x80 | (c >> 6 & 0x3F)), out += (char)(0x80 | (c & 0x3F));
                else
                    out += (char)(0xF0 | c >> 18), out += (char)(0x80 | (c >> 12 & 0x3F)),
                        out += (char)(0x80 | (c >> 6 & 0x3F)), out += (char)(0x80 | (c & 0x3F));
            }
        }
    }
    if (d.finalNewline) putAscii(nl);
    return out;
}

// ============================================================ RTF
namespace {
struct RState {
    bool b = false, i = false, u = false;
    bool ins = false, del = false;  // \revised, \deleted
    bool skip = false;
    int uc = 1;
};
}  // namespace

// d == nullptr: flat text (table cells become tabs, footnotes are dropped) - for the clipboard.
// With a document, tables, newspaper columns, tab stops and footnotes are kept.
static int takePageNumberLine(std::vector<Para>& ps, bool footer);
namespace {
bool docxFieldOf(const std::string& instr, char32_t& fc, std::u32string& merge);
}

// the text of an RTF group's body without control words and braces (field instructions)
static std::string rtfPlain(const std::string& b) {
    std::string o;
    for (size_t i = 0; i < b.size(); ++i) {
        char c = b[i];
        if (c == '{' || c == '}') continue;
        if (c == '\\') {
            if (i + 1 < b.size() && !isalpha((unsigned char)b[i + 1])) {
                ++i;
                if (b[i] == '\\' || b[i] == '{' || b[i] == '}') o += b[i];
                continue;
            }
            ++i;
            while (i < b.size() && isalpha((unsigned char)b[i])) ++i;
            while (i < b.size() && (b[i] == '-' || isdigit((unsigned char)b[i]))) ++i;
            if (i < b.size() && b[i] != ' ') --i;
            continue;
        }
        if (c != '\r' && c != '\n') o += c;
    }
    return o;
}

// {\fldinst ...} / {\fldrslt ...} inside a \field group body ("" if absent)
static std::string rtfSubgroup(const std::string& body, const char* word) {
    size_t k = body.find(std::string("\\") + word);
    if (k == std::string::npos) return "";
    k += strlen(word) + 1;
    int depth = 1;
    size_t j = k;
    for (; j < body.size(); ++j) {
        if (body[j] == '\\') {
            ++j;
            continue;
        }
        if (body[j] == '{') ++depth;
        else if (body[j] == '}' && --depth == 0) break;
    }
    return body.substr(k, j - k);
}

static bool parseRtfImpl(const std::string& r, std::vector<Para>& out, Document* dd) {
    out.clear();
    out.emplace_back();
    std::vector<RState> st(1);
    Para props;  // current paragraph properties
    int skipChars = 0;
    bool starNext = false;
    // structure state (d != nullptr)
    std::vector<TabStop> tabs;
    uint8_t tabKind = TAB_LEFT;
    bool intbl = false;
    std::vector<long> cellx;
    int curTable = 0, row = 0, col = 0, sectCols = 0, rowBorder = 0;
    std::map<long, int> styleMap;              // RTF \sN -> our style index
    std::map<std::string, std::vector<Para>> hfText;  // "header", "footerl" ... (with \facingp)
    auto applyProps = [&](Para& P) {
        P.style = props.style;
        P.align = props.align;
        P.indL = props.indL;
        P.indR = props.indR;
        if (props.pageBefore) P.pageBefore = true;
        if (!dd) return;
        P.tabSet = (uint16_t)dd->addTabSet(tabs);
        if (intbl) {
            if (!curTable) {
                TableDef def;
                long prev = 0;
                for (long x : cellx) {
                    def.widths.push_back((int16_t)std::max(2L, (x - prev + 72) / 144 - 1));
                    prev = x;
                }
                if (def.widths.empty()) def.widths.push_back(20);
                def.border = (uint8_t)rowBorder;
                curTable = dd->addTable(def);
                row = col = 0;
            }
            P.table = (uint16_t)curTable;
            P.row = (uint16_t)row;
            P.col = (uint8_t)std::min(col, 250);
            P.pageBefore = false;
        } else {
            curTable = 0;
            P.ncols = (uint8_t)(sectCols >= 2 ? sectCols : 0);
        }
    };
    auto attr = [&]() {
        uint8_t a = 0;
        if (st.back().b) a |= A_BOLD;
        if (st.back().i) a |= A_ITALIC;
        if (st.back().u) a |= A_UNDER;
        if (st.back().ins) a |= A_INS;
        if (st.back().del) a |= A_DEL;
        return a;
    };
    // a comment (annotation) in progress: {\*\atnid ..}{\*\atnauthor ..}\chatn{\*\annotation ..}
    std::u32string atnIni, atnAuthor;
    // the text of the group starting at r[i] (up to its closing brace); i moves past the brace
    auto groupBody = [&](size_t& i) {
        size_t j = i;
        int depth = 1;
        for (; j < r.size(); ++j) {
            if (r[j] == '\\') {
                ++j;
                continue;
            }
            if (r[j] == '{') ++depth;
            else if (r[j] == '}' && --depth == 0) break;
        }
        std::string body = r.substr(i, j - i);
        i = j < r.size() ? j + 1 : r.size();
        if (st.size() > 1) st.pop_back();
        return body;
    };
    auto groupText = [&](size_t& i) {
        std::vector<Para> ps;
        parseRtfImpl("{\\rtf1 " + groupBody(i) + "}", ps, nullptr);
        std::u32string t;
        for (const Ch& c : ps[0].t) t += c.c;
        while (!t.empty() && t.back() == U' ') t.pop_back();
        return t;
    };
    auto put = [&](char32_t c) {
        if (st.back().skip) return;
        if (skipChars > 0) {
            --skipChars;
            return;
        }
        Para& P = out.back();
        if (P.t.empty()) applyProps(P);
        P.t.push_back(Ch{c, attr()});
    };
    auto newPara = [&](bool page) {
        if (st.back().skip) return;
        Para& P = out.back();
        if (P.t.empty()) applyProps(P);
        out.emplace_back();
        if (page) out.back().pageBefore = true;
    };
    static const char* skipDest[] = {"fonttbl", "colortbl", "stylesheet", "info", "pict", "object", "header",
                                     "footer", "headerl", "headerr", "headerf", "footerl", "footerr", "footerf",
                                     "footnote", "fldinst", "listtable", "listoverridetable", "rsidtbl",
                                     "generator", "xmlnstbl", "themedata", "colorschememapping", "latentstyles",
                                     "datastore", "mmathPr", "pgdsctbl", "filetbl", "revtbl", "annotation",
                                     "atnid", "atnauthor", "bkmkstart", "bkmkend", "userprops", "nonshppict",
                                     "shppict", "sp", "shp", "objdata", "xe", "tc", "txe", "pntext", "pntxta",
                                     "pntxtb", "listtext", nullptr};
    size_t i = 0, n = r.size();
    while (i < n) {
        char c = r[i];
        if (c == '{') {
            st.push_back(st.back());
            ++i;
            continue;
        }
        if (c == '}') {
            if (st.size() > 1) st.pop_back();
            ++i;
            continue;
        }
        if (c == '\r' || c == '\n') {
            ++i;
            continue;
        }
        if (c != '\\') {
            put((unsigned char)c >= 0x80 ? fromCodepage(std::string(1, c), 1252)[0] : (char32_t)(unsigned char)c);
            ++i;
            continue;
        }
        // control
        ++i;
        if (i >= n) break;
        char d = r[i];
        if (!isalpha((unsigned char)d)) {
            ++i;
            switch (d) {
                case '\\': case '{': case '}': put((char32_t)d); break;
                case '~': put(0xA0); break;
                case '_': put(U'-'); break;
                case '-': break;
                case '*': starNext = true; break;
                case '\'': {
                    if (i + 1 < n) {
                        int v = (int)strtol(r.substr(i, 2).c_str(), nullptr, 16);
                        i += 2;
                        put(fromCodepage(std::string(1, (char)v), 1252)[0]);
                    }
                    break;
                }
                case '\r': case '\n': newPara(false); break;
                default: break;
            }
            continue;
        }
        std::string word;
        while (i < n && isalpha((unsigned char)r[i])) word += r[i++];
        bool hasParam = false;
        long param = 0;
        if (i < n && (r[i] == '-' || isdigit((unsigned char)r[i]))) {
            size_t j = i;
            if (r[j] == '-') ++j;
            while (j < n && isdigit((unsigned char)r[j])) ++j;
            param = strtol(r.substr(i, j - i).c_str(), nullptr, 10);
            hasParam = true;
            i = j;
        }
        if (i < n && r[i] == ' ') ++i;
        if (dd && (word == "atnid" || word == "atnauthor") && !st.back().skip) {
            starNext = false;
            (word == "atnid" ? atnIni : atnAuthor) = groupText(i);
            continue;
        }
        if (dd && word == "annotation" && !st.back().skip) {
            starNext = false;
            std::string body = groupBody(i);
            Comment cm;
            cm.author = atnAuthor;
            cm.initials = atnIni;
            size_t dt = body.find("\\atndate");
            if (dt != std::string::npos) cm.date = isoFromDttm(strtol(body.c_str() + dt + 8, nullptr, 10));
            parseRtfImpl("{\\rtf1 " + body + "}", cm.text, nullptr);
            for (Para& cp : cm.text) {  // the leading reference mark Word repeats in the text
                while (!cp.t.empty() && cp.t[0].c == U' ') cp.t.erase(cp.t.begin());
                break;
            }
            int id = dd->newComment(cm);
            Para& P = out.back();
            if (P.t.empty()) applyProps(P);
            P.t.push_back(Ch{COMMENT_BASE + (char32_t)id, 0});
            atnIni.clear();
            atnAuthor.clear();
            continue;
        }
        if (dd && !st.back().skip && word == "stylesheet") {  // paragraph styles: {\sN \b \outlinelevel0 Name;}
            starNext = false;
            std::string body = groupBody(i);
            for (size_t k = 0; k < body.size(); ++k) {
                if (body[k] != '{') continue;
                int depth = 1;
                size_t e = k + 1;
                for (; e < body.size(); ++e) {
                    if (body[e] == '\\') {
                        ++e;
                        continue;
                    }
                    if (body[e] == '{') ++depth;
                    else if (body[e] == '}' && --depth == 0) break;
                }
                std::string ent = body.substr(k + 1, e - k - 1);
                k = e;
                if (ent.find("\\cs") != std::string::npos || ent.find("\\ts") != std::string::npos ||
                    ent.find("\\ds") != std::string::npos)
                    continue;
                long num = 0;
                StyleDef def;
                bool lvl = false;
                for (size_t q = 0; q < ent.size(); ++q) {
                    if (ent[q] != '\\') continue;
                    size_t w0 = ++q;
                    while (q < ent.size() && isalpha((unsigned char)ent[q])) ++q;
                    std::string cw = ent.substr(w0, q - w0);
                    size_t v0 = q;
                    while (q < ent.size() && (ent[q] == '-' || isdigit((unsigned char)ent[q]))) ++q;
                    bool hp = q > v0;
                    long v = hp ? strtol(ent.substr(v0, q - v0).c_str(), nullptr, 10) : 1;
                    --q;
                    if (cw == "s") num = v;
                    else if (cw == "b") def.attr = v ? (def.attr | A_BOLD) : (def.attr & ~A_BOLD);
                    else if (cw == "i") def.attr = v ? (def.attr | A_ITALIC) : (def.attr & ~A_ITALIC);
                    else if (cw == "ul") def.attr |= A_UNDER;
                    else if (cw == "qc") def.align = AL_CENTER;
                    else if (cw == "qr") def.align = AL_RIGHT;
                    else if (cw == "qj") def.align = AL_JUSTIFY;
                    else if (cw == "li") def.indL = (int16_t)std::max(0L, (v + 72) / 144);
                    else if (cw == "ri") def.indR = (int16_t)std::max(0L, (v + 72) / 144);
                    else if (cw == "outlinelevel" && v >= 0 && v < 9) def.level = (uint8_t)(v + 1), lvl = true;
                }
                std::string nm = rtfPlain(ent);
                size_t semi = nm.find(';');
                if (semi != std::string::npos) nm = nm.substr(0, semi);
                while (!nm.empty() && nm[0] == ' ') nm.erase(0, 1);
                while (!nm.empty() && nm.back() == ' ') nm.pop_back();
                if (nm.empty()) continue;
                std::string low = nm;
                for (char& c : low) c = (char)tolower((unsigned char)c);
                if (!lvl && low.size() == 9 && low.compare(0, 8, "heading ") == 0 && low[8] >= '1' && low[8] <= '9')
                    def.level = (uint8_t)(low[8] - '0');
                if (low.compare(0, 7, "heading") == 0) nm[0] = 'H';
                def.name = fromUtf8(nm);
                styleMap[num] = num == 0 ? 0 : dd->addStyle(def);
            }
            continue;
        }
        if (dd && !st.back().skip &&
            (word == "header" || word == "headerr" || word == "headerl" || word == "footer" || word == "footerr" || word == "footerl")) {
            starNext = false;
            std::string body = groupBody(i);
            std::vector<Para> ps;
            parseRtfImpl("{\\rtf1 " + body + "}", ps, nullptr);
            std::string key = word == "headerr" ? "header" : word == "footerr" ? "footer" : word;
            hfText[key] = ps;
            continue;
        }
        if (!st.back().skip && word == "field") {  // PAGE, NUMPAGES, MERGEFIELD become ours; others show their result
            starNext = false;
            std::string body = groupBody(i);
            char32_t fc = 0;
            std::u32string mg;
            if (docxFieldOf(rtfPlain(rtfSubgroup(body, "fldinst")), fc, mg)) {
                if (fc) put(fc);
                else {
                    put(0xAB);
                    for (char32_t c : mg) put(c);
                    put(0xBB);
                }
            } else {
                std::vector<Para> rs;
                parseRtfImpl("{\\rtf1 " + rtfSubgroup(body, "fldrslt") + "}", rs, nullptr);
                for (size_t k = 0; k < rs.size(); ++k) {
                    if (k) newPara(false);
                    for (const Ch& c : rs[k].t) put(c.c);
                }
            }
            continue;
        }
        if (starNext) {
            starNext = false;
            if (word != "fldrslt" && word != "fldinst") {
                st.back().skip = true;
                continue;
            }
        }
        if (dd && word == "footnote" && !st.back().skip) {
            // the rest of this group is the note's text: parse it on its own
            size_t j = i;
            int depth = 1;
            for (; j < n; ++j) {
                if (r[j] == '\\') {
                    ++j;
                    continue;
                }
                if (r[j] == '{') ++depth;
                else if (r[j] == '}' && --depth == 0) break;
            }
            std::vector<Para> note;
            parseRtfImpl("{\\rtf1 " + r.substr(i, j - i) + "}", note, nullptr);
            for (Para& np : note) {  // drop the leading reference mark
                while (!np.t.empty() && (np.t[0].c == U' ')) np.t.erase(np.t.begin());
                break;
            }
            int id = dd->newNote(note);
            put(NOTE_BASE + (char32_t)id);
            i = j < n ? j + 1 : n;
            if (st.size() > 1) st.pop_back();
            continue;
        }
        bool isSkip = false;
        for (int k = 0; skipDest[k]; ++k)
            if (word == skipDest[k]) isSkip = true;
        if (isSkip) {
            st.back().skip = true;
            continue;
        }
        RState& s = st.back();
        if (word == "par" || word == "sect") newPara(false);
        else if (word == "line") newPara(false);
        else if (word == "page") newPara(true);
        else if (word == "row") {
            if (dd) {
                ++row;
                col = 0;
            } else newPara(false);
        } else if (word == "cell") {
            if (dd) {
                Para& P = out.back();
                if (P.t.empty()) applyProps(P);
                out.emplace_back();
                ++col;
            } else put(U'\t');
        } else if (word == "s" && hasParam) {
            auto sm = styleMap.find(param);
            props.style = (uint8_t)(sm != styleMap.end() ? sm->second : 0);
        } else if (word == "chpgn") put(FIELD_PAGE);
        else if (dd && word == "pgnstarts" && hasParam) dd->set.pageNumStart = (int)param;
        else if (dd && word == "pgnlcrm") dd->set.pageNumFmt = 1;
        else if (dd && word == "pgnucrm") dd->set.pageNumFmt = 2;
        else if (dd && word == "titlepg") dd->set.hfSkipFirst = true;
        else if (word == "pard") {
            props = Para{};
            tabs.clear();
            tabKind = TAB_LEFT;
            intbl = false;
        } else if (word == "intbl") intbl = true;
        else if (word == "trowd") {
            cellx.clear();
            rowBorder = 0;
        } else if (word == "brdrdb") rowBorder = 2;
        else if (word.size() > 4 && word.compare(0, 4, "brdr") == 0 && word != "brdrnone" && word != "brdrnil" &&
                 word != "brdrw" && word != "brdrcf" && word != "brdrtbl")
            rowBorder = std::max(rowBorder, 1);
        else if (word == "cellx") cellx.push_back(param);
        else if (word == "tqr") tabKind = TAB_RIGHT;
        else if (word == "tqc") tabKind = TAB_CENTER;
        else if (word == "tqdec") tabKind = TAB_DECIMAL;
        else if (word == "tx") {
            tabs.push_back(TabStop{(int16_t)std::max(0L, (param + 72) / 144), tabKind});
            tabKind = TAB_LEFT;
        } else if (word == "sectd") sectCols = 0;
        else if (word == "cols") sectCols = (int)param;
        else if (word == "pagebb") props.pageBefore = true;
        else if (word == "plain") { s.b = s.i = s.u = s.ins = s.del = false; }
        else if (word == "revised") s.ins = !(hasParam && param == 0);
        else if (word == "revisions") {
            if (dd) dd->set.trackChanges = true;
        }
        else if (word == "deleted") s.del = !(hasParam && param == 0);
        else if (word == "b") s.b = !(hasParam && param == 0);
        else if (word == "i") s.i = !(hasParam && param == 0);
        else if (word == "ul" || word == "uld" || word == "uldb" || word == "ulw") s.u = !(hasParam && param == 0);
        else if (word == "ulnone") s.u = false;
        else if (word == "ql") props.align = AL_LEFT;
        else if (word == "qc") props.align = AL_CENTER;
        else if (word == "qr") props.align = AL_RIGHT;
        else if (word == "qj") props.align = AL_JUSTIFY;
        else if (word == "li") props.indL = (int16_t)(param > 0 ? (param + 72) / 144 : 0);
        else if (word == "ri") props.indR = (int16_t)(param > 0 ? (param + 72) / 144 : 0);
        else if (word == "tab") put(U'\t');
        else if (word == "uc") s.uc = (int)param;
        else if (word == "u") {
            long v = param < 0 ? param + 65536 : param;
            put((char32_t)v);
            skipChars = s.uc;
        } else if (word == "emdash") put(0x2014);
        else if (word == "endash") put(0x2013);
        else if (word == "lquote") put(0x2018);
        else if (word == "rquote") put(0x2019);
        else if (word == "ldblquote") put(0x201C);
        else if (word == "rdblquote") put(0x201D);
        else if (word == "bullet") put(0x2022);
        else if (word == "emspace" || word == "enspace") put(U' ');
        // everything else ignored
    }
    // trailing empty paragraph produced by the final \par
    if (out.size() > 1 && out.back().t.empty() && !out.back().pageBefore && !out.back().table) out.pop_back();
    normalize(out);
    if (dd)  // a styled paragraph's own formatting comes from its style
        for (Para& P : out)
            if (P.style && P.style < dd->styles.size())
                for (Ch& c : P.t) c.a &= ~dd->styles[P.style].attr;
    if (dd)  // headers and footers: a line holding only the page number is the page-number position
        for (int footer = 0; footer < 2; ++footer) {
            auto it = hfText.find(footer ? "footer" : "header");
            if (it == hfText.end()) continue;
            std::vector<Para> ps = it->second;
            for (Para& P : ps) P.style = 0;
            int pos = takePageNumberLine(ps, footer != 0);
            auto ev = hfText.find(footer ? "footerl" : "headerl");
            if (pos && ev != hfText.end()) {
                std::vector<Para> pe = ev->second;
                if (takePageNumberLine(pe, footer != 0)) pos = footer ? 8 : 4;
            }
            if (pos) dd->set.pageNumPos = (uint8_t)pos;
            (footer ? dd->set.footer : dd->set.header) = ps;
        }
    return true;
}

bool parseRtf(const std::string& r, std::vector<Para>& out) { return parseRtfImpl(r, out, nullptr); }

// make every table well-formed: each row has columns 0..n-1 in order, a definition exists
static void fixTables(Document& d) {
    std::vector<Para> out;
    out.reserve(d.paras.size());
    size_t n = d.paras.size();
    for (size_t p = 0; p < n;) {
        Para& P = d.paras[p];
        if (!P.table) {
            out.push_back(std::move(P));
            ++p;
            continue;
        }
        int t = P.table;
        size_t q = p;
        while (q + 1 < n && d.paras[q + 1].table == t) ++q;
        // rows
        std::vector<std::vector<std::vector<Para>>> rows;  // row -> col -> paras
        for (size_t a = p; a <= q;) {
            size_t b = a;
            while (b + 1 <= q && d.paras[b + 1].row == d.paras[a].row) ++b;
            std::vector<std::vector<Para>> cells;
            for (size_t k = a; k <= b; ++k) {
                int c = d.paras[k].col;
                if ((int)cells.size() <= c) cells.resize(c + 1);
                cells[c].push_back(std::move(d.paras[k]));
            }
            rows.push_back(std::move(cells));
            a = b + 1;
        }
        size_t ncol = 1;
        for (auto& r : rows) ncol = std::max(ncol, r.size());
        TableDef def;
        if (t <= (int)d.tables.size()) def = d.tables[t - 1];
        while (def.widths.size() < ncol) def.widths.push_back(10);
        def.widths.resize(ncol);
        int id = d.addTable(def);
        for (size_t r = 0; r < rows.size(); ++r) {
            rows[r].resize(ncol);
            for (size_t c = 0; c < ncol; ++c) {
                if (rows[r][c].empty()) rows[r][c].push_back(Para{});
                for (Para& cp : rows[r][c]) {
                    cp.table = (uint16_t)id;
                    cp.row = (uint16_t)r;
                    cp.col = (uint8_t)c;
                    cp.ncols = 0;
                    cp.pageBefore = false;
                    out.push_back(std::move(cp));
                }
            }
        }
        p = q + 1;
    }
    if (out.empty()) out.resize(1);
    if (out.back().table) out.push_back(Para{});  // somewhere to type after a final table
    d.paras = std::move(out);
}

static void rtfText(std::string& o, char32_t c) {
    if (isField(c)) {
        o += c == FIELD_PAGE ? "{\\field{\\*\\fldinst PAGE }{\\fldrslt 1}}" : "{\\field{\\*\\fldinst NUMPAGES }{\\fldrslt 1}}";
        return;
    }
    if (isSpecialChar(c)) return;
    if (c == U'\\' || c == U'{' || c == U'}') {
        o += '\\';
        o += (char)c;
    } else if (c == U'\t') {
        o += "\\tab ";
    } else if (c < 0x80) {
        o += (char)c;
    } else if (c < 0x10000) {
        int b = uniToCp1252(c);
        o += "\\u" + std::to_string((int)(short)(unsigned short)c) + "\\'" ;
        char hx[4];
        snprintf(hx, sizeof hx, "%02x", b >= 0 ? b : '?');
        o += hx;
    } else {
        // surrogate pair
        c -= 0x10000;
        unsigned short h = (unsigned short)(0xD800 + (c >> 10)), l = (unsigned short)(0xDC00 + (c & 0x3FF));
        o += "\\u" + std::to_string((int)(short)h) + "?\\u" + std::to_string((int)(short)l) + "?";
    }
}

// a comment as an RTF annotation (the anchor's place in the text)
static void rtfAnnotation(std::string& o, const Comment& c, long dttmNow) {
    auto plain = [&](const std::u32string& s) {
        for (char32_t ch : s) rtfText(o, ch);
    };
    o += "{\\*\\atnid ";
    plain(c.initials.empty() ? std::u32string(U"?") : c.initials);
    o += "}{\\*\\atnauthor ";
    plain(c.author);
    o += "}\\chatn{\\*\\annotation{\\*\\atndate " + std::to_string(dttmNow) + "}\\pard\\plain\\f0\\fs20 ";
    for (size_t k = 0; k < c.text.size(); ++k) {
        if (k) o += "\\par ";
        for (const Ch& ch : c.text[k].t)
            if (!isSpecialChar(ch.c)) rtfText(o, ch.c);
    }
    o += "}";
}

std::string buildRtf(const Document& d) {
    SYSTEMTIME now = utcNow();
    long dttm = rtfDttm(now);
    bool anyRev = false;
    for (const Para& P : d.paras) {
        for (const Ch& c : P.t)
            if (c.a & (A_INS | A_DEL)) {
                anyRev = true;
                break;
            }
        if (anyRev) break;
    }
    std::string o = "{\\rtf1\\ansi\\ansicpg1252\\deff0\\uc1{\\fonttbl{\\f0\\fmodern\\fcharset0 Courier New;}}\r\n";
    if (anyRev) {  // revision authors: 0 is "Unknown" by convention, 1 is us
        o += "{\\*\\revtbl {Unknown;}{";
        for (char32_t ch : revisionAuthor()) rtfText(o, ch);
        o += ";}}\r\n";
    }
    // paragraph styles: \s0 is Normal, \sN our style N
    o += "{\\stylesheet{\\s0\\f0\\fs24 Normal;}";
    for (size_t k = 1; k < d.styles.size(); ++k) {
        const StyleDef& st = d.styles[k];
        o += "{\\s" + std::to_string(k);
        if (st.align == AL_CENTER) o += "\\qc";
        else if (st.align == AL_RIGHT) o += "\\qr";
        else if (st.align == AL_JUSTIFY) o += "\\qj";
        if (st.indL) o += "\\li" + std::to_string(st.indL * 144);
        if (st.indR) o += "\\ri" + std::to_string(st.indR * 144);
        if (st.level) o += "\\outlinelevel" + std::to_string(st.level - 1) + "\\keepn";
        if (st.spaceBefore) o += "\\sb" + std::to_string(st.spaceBefore * 240);
        o += "\\sbasedon0\\snext0\\f0\\fs24";
        if (st.attr & A_BOLD) o += "\\b";
        if (st.attr & A_ITALIC) o += "\\i";
        if (st.attr & A_UNDER) o += "\\ul";
        std::u32string nm = st.name;
        if (st.level && nm.compare(0, 7, U"Heading") == 0) nm[0] = U'h';
        o += ' ';
        for (char32_t ch : nm) rtfText(o, ch);
        o += ";}";
    }
    o += "}\r\n";
    if (d.set.pageNumPos == 4 || d.set.pageNumPos == 8) o += "\\facingp";
    o += "\\paperw12240\\paperh15840\\margl" + std::to_string(d.set.marginL * 144) + "\\margr" +
         std::to_string((84 - d.set.marginR) * 144) + "\\margt1440\\margb1440\\deftab" +
         std::to_string(d.set.tab * 144) + (d.set.trackChanges ? "\\revisions" : "") + "\r\n";
    // section formatting: page numbering, first page, headers and footers (repeated after every \sectd)
    auto hfGroup = [&](const char* word, const std::vector<Para>& text, int numPos, bool footer) {
        std::string g = std::string("{\\") + word;
        auto numPara = [&]() {
            if (!numPos) return;
            g += std::string("\\pard\\plain\\f0\\fs24") + (numPos == 2 ? "\\qc" : numPos == 3 ? "\\qr" : "") +
                 " {\\field{\\*\\fldinst PAGE }{\\fldrslt 1}}\\par";
        };
        if (!footer) numPara();
        for (const Para& P : text) {
            g += "\\pard\\plain\\f0\\fs24";
            if (P.align == AL_CENTER) g += "\\qc";
            else if (P.align == AL_RIGHT) g += "\\qr";
            g += ' ';
            uint8_t a = 0;
            for (const Ch& c : P.t) {
                uint8_t ca = c.a & A_FORMAT;
                if (ca != a) {
                    if ((ca ^ a) & A_BOLD) g += (ca & A_BOLD) ? "\\b " : "\\b0 ";
                    if ((ca ^ a) & A_ITALIC) g += (ca & A_ITALIC) ? "\\i " : "\\i0 ";
                    if ((ca ^ a) & A_UNDER) g += (ca & A_UNDER) ? "\\ul " : "\\ulnone ";
                    a = ca;
                }
                rtfText(g, c.c);
            }
            g += "\\par";
        }
        if (footer) numPara();
        return g + "}";
    };
    auto sectProps = [&]() {
        const DocSettings& st = d.set;
        std::string x;
        if (st.pageNumStart != 1) x += "\\pgnstarts" + std::to_string(st.pageNumStart) + "\\pgnrestart";
        if (st.pageNumFmt == 1) x += "\\pgnlcrm";
        else if (st.pageNumFmt == 2) x += "\\pgnucrm";
        if (st.hfSkipFirst) x += "\\titlepg";
        int pos = st.pageNumPos;
        bool alt = pos == 4 || pos == 8;
        int top = pos >= 1 && pos <= 4 ? pos : 0, bot = pos >= 5 ? pos - 4 : 0;
        if (!st.header.empty() || top) {
            x += hfGroup(alt ? "headerr" : "header", st.header, alt ? 3 : top, false);
            if (alt) x += hfGroup("headerl", st.header, 1, false);
        }
        if (!st.footer.empty() || bot) {
            x += hfGroup(alt ? "footerr" : "footer", st.footer, alt ? 3 : bot, true);
            if (alt) x += hfGroup("footerl", st.footer, 1, true);
        }
        if (st.hfSkipFirst) x += "{\\headerf\\pard\\par}{\\footerf\\pard\\par}";
        return x;
    };
    o += "\\sectd" + sectProps() + "\r\n";
    int sectCols = 0;
    for (size_t pi = 0; pi < d.paras.size(); ++pi) {
        const Para& P = d.paras[pi];
        if (!P.table && P.ncols != sectCols) {  // newspaper columns: a new continuous section
            sectCols = P.ncols;
            if (pi) o += "\\sect";
            o += "\\sectd\\sbknone" + sectProps();
            if (sectCols >= 2) o += "\\cols" + std::to_string(sectCols) + "\\colsx720";
            o += "\r\n";
        }
        const TableDef* tdef = P.table ? d.tableOf(P) : nullptr;
        bool rowStart = tdef && (pi == 0 || d.paras[pi - 1].table != P.table || d.paras[pi - 1].row != P.row);
        if (rowStart) {
            o += "\\trowd\\trgaph108";
            long x = 0;
            for (int16_t w : tdef->widths) {
                x += (w + 1) * 144;
                if (tdef->border) {
                    const char* b = tdef->border == 2 ? "\\brdrdb" : "\\brdrs";
                    for (const char* side : {"\\clbrdrt", "\\clbrdrl", "\\clbrdrb", "\\clbrdrr"}) {
                        o += side;
                        o += b;
                    }
                }
                o += "\\cellx" + std::to_string(x);
            }
            o += "\r\n";
        }
        o += "\\pard\\plain";
        if (P.style && P.style < d.styles.size()) {
            o += "\\s" + std::to_string(P.style);
            if (int lv = d.levelOf(P)) o += "\\outlinelevel" + std::to_string(lv - 1);
        }
        o += "\\f0\\fs24";
        if (tdef) o += "\\intbl";
        if (const std::vector<TabStop>* ts = d.tabsOf(P))
            for (const TabStop& t : *ts) {
                if (t.kind == TAB_RIGHT) o += "\\tqr";
                else if (t.kind == TAB_CENTER) o += "\\tqc";
                else if (t.kind == TAB_DECIMAL) o += "\\tqdec";
                o += "\\tx" + std::to_string(t.pos * 144);
            }
        if (P.pageBefore && pi && !tdef) o += "\\pagebb";
        if (P.align == AL_CENTER) o += "\\qc";
        else if (P.align == AL_RIGHT) o += "\\qr";
        else if (P.align == AL_JUSTIFY) o += "\\qj";
        if (P.indL) o += "\\li" + std::to_string(P.indL * 144);
        if (P.indR) o += "\\ri" + std::to_string(P.indR * 144);
        o += ' ';
        uint8_t a = 0;
        const uint8_t sattr = d.styleOf(P).attr;  // RTF readers expect the style's formatting spelled out
        for (const Ch& c : P.t) {
            if (isCommentRef(c.c)) {
                auto ct = d.comments.find((int)(c.c - COMMENT_BASE));
                if (ct != d.comments.end()) rtfAnnotation(o, ct->second, dttm);
                continue;
            }
            const uint8_t ca = (uint8_t)(c.a | sattr);
            if (ca != a) {
                if ((ca ^ a) & A_BOLD) o += (ca & A_BOLD) ? "\\b " : "\\b0 ";
                if ((ca ^ a) & A_ITALIC) o += (ca & A_ITALIC) ? "\\i " : "\\i0 ";
                if ((ca ^ a) & A_UNDER) o += (ca & A_UNDER) ? "\\ul " : "\\ulnone ";
                if ((ca ^ a) & A_INS) o += (ca & A_INS) ? "\\revised\\revauth1\\revdttm" + std::to_string(dttm) + " " : "\\revised0 ";
                if ((ca ^ a) & A_DEL) o += (ca & A_DEL) ? "\\deleted\\revauthdel1\\revdttmdel" + std::to_string(dttm) + " " : "\\deleted0 ";
                a = ca;
            }
            if (isNoteRef(c.c)) {
                auto it = d.notes.find((int)(c.c - NOTE_BASE));
                o += "{\\super\\chftn}{\\footnote\\pard\\plain\\f0\\fs20{\\super\\chftn} ";
                if (it != d.notes.end())
                    for (size_t k = 0; k < it->second.size(); ++k) {
                        if (k) o += "\\par ";
                        for (const Ch& nc : it->second[k].t)
                            if (!isNoteRef(nc.c)) rtfText(o, nc.c);
                    }
                o += "}";
                continue;
            }
            rtfText(o, c.c);
        }
        if (tdef) {
            bool cellEnd = pi + 1 >= d.paras.size() || d.paras[pi + 1].table != P.table ||
                           d.paras[pi + 1].row != P.row || d.paras[pi + 1].col != P.col;
            bool rowEnd = pi + 1 >= d.paras.size() || d.paras[pi + 1].table != P.table || d.paras[pi + 1].row != P.row;
            o += cellEnd ? "\\cell" : "\\par";
            if (rowEnd) o += "\\row";
            o += "\r\n";
            continue;
        }
        o += "\\par\r\n";
    }
    o += "}\r\n";
    return o;
}

// ============================================================ XML (tiny pull parser)
namespace {
struct XTag {
    std::string name;
    std::map<std::string, std::string> attr;
    bool end = false, selfClose = false;
};

std::string xmlUnescape(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            o += s[i];
            continue;
        }
        size_t semi = s.find(';', i);
        if (semi == std::string::npos) {
            o += s[i];
            continue;
        }
        std::string e = s.substr(i + 1, semi - i - 1);
        if (e == "amp") o += '&';
        else if (e == "lt") o += '<';
        else if (e == "gt") o += '>';
        else if (e == "quot") o += '"';
        else if (e == "apos") o += '\'';
        else if (!e.empty() && e[0] == '#') {
            unsigned long v = (e.size() > 1 && (e[1] == 'x' || e[1] == 'X')) ? strtoul(e.c_str() + 2, nullptr, 16)
                                                                             : strtoul(e.c_str() + 1, nullptr, 10);
            o += toUtf8(std::u32string(1, (char32_t)v));
        } else {
            o += s.substr(i, semi - i + 1);
        }
        i = semi;
    }
    return o;
}

std::string xmlEscape(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            default: o += c;
        }
    }
    return o;
}

// Calls onTag(tag) and onText(text) in document order.
template <class FT, class FX>
void xmlWalk(const std::string& x, FT onTag, FX onText) {
    size_t i = 0, n = x.size();
    while (i < n) {
        if (x[i] != '<') {
            size_t j = x.find('<', i);
            if (j == std::string::npos) j = n;
            onText(xmlUnescape(x.substr(i, j - i)));
            i = j;
            continue;
        }
        if (x.compare(i, 4, "<!--") == 0) {
            size_t j = x.find("-->", i);
            i = j == std::string::npos ? n : j + 3;
            continue;
        }
        if (x.compare(i, 9, "<![CDATA[") == 0) {
            size_t j = x.find("]]>", i);
            if (j == std::string::npos) j = n;
            onText(x.substr(i + 9, j - i - 9));
            i = j + 3;
            continue;
        }
        if (x.compare(i, 2, "<?") == 0 || x.compare(i, 2, "<!") == 0) {
            size_t j = x.find('>', i);
            i = j == std::string::npos ? n : j + 1;
            continue;
        }
        size_t j = i + 1;
        char q = 0;
        while (j < n) {
            if (q) {
                if (x[j] == q) q = 0;
            } else if (x[j] == '"' || x[j] == '\'') q = x[j];
            else if (x[j] == '>') break;
            ++j;
        }
        std::string body = x.substr(i + 1, j - i - 1);
        i = j + 1;
        XTag t;
        if (!body.empty() && body[0] == '/') {
            t.end = true;
            body = body.substr(1);
        }
        if (!body.empty() && body.back() == '/') {
            t.selfClose = true;
            body.pop_back();
        }
        size_t k = 0;
        while (k < body.size() && !isspace((unsigned char)body[k])) ++k;
        t.name = body.substr(0, k);
        while (k < body.size()) {
            while (k < body.size() && isspace((unsigned char)body[k])) ++k;
            size_t eq = body.find('=', k);
            if (eq == std::string::npos) break;
            std::string an = body.substr(k, eq - k);
            while (!an.empty() && isspace((unsigned char)an.back())) an.pop_back();
            size_t v1 = eq + 1;
            while (v1 < body.size() && isspace((unsigned char)body[v1])) ++v1;
            if (v1 >= body.size()) break;
            char qq = body[v1];
            size_t v2 = body.find(qq, v1 + 1);
            if (v2 == std::string::npos) v2 = body.size();
            t.attr[an] = xmlUnescape(body.substr(v1 + 1, v2 - v1 - 1));
            k = v2 + 1;
        }
        onTag(t);
    }
}

bool onOff(const XTag& t) {
    auto it = t.attr.find("w:val");
    if (it == t.attr.end()) return true;
    return !(it->second == "0" || it->second == "false" || it->second == "off" || it->second == "none");
}
}  // namespace

// DOCX loading: styles from styles.xml, and what the body's sectPr says about headers and numbering
namespace {
struct DocxLoad {
    std::map<std::string, StyleDef> styles;      // styleId -> definition
    std::map<std::string, std::string> hf;       // "header-default", "footer-even" ... -> relationship id
    bool titlePg = false;
    long pgStart = -1;
    int pgFmt = 0;
} g_dl;

// field instruction -> FIELD_PAGE / FIELD_PAGES, or a MERGEFIELD name; false: show the field's result
bool docxFieldOf(const std::string& instr, char32_t& fc, std::u32string& merge) {
    std::vector<std::string> w;
    std::string cur;
    for (char c : instr) {
        if (isspace((unsigned char)c)) {
            if (!cur.empty()) w.push_back(cur);
            cur.clear();
        } else if (c != '"') cur += c;
    }
    if (!cur.empty()) w.push_back(cur);
    fc = 0;
    merge.clear();
    if (w.empty()) return false;
    std::string k = w[0];
    for (char& c : k) c = (char)toupper((unsigned char)c);
    if (k == "PAGE") fc = FIELD_PAGE;
    else if (k == "NUMPAGES" || k == "SECTIONPAGES") fc = FIELD_PAGES;
    else if (k == "MERGEFIELD" && w.size() > 1) merge = fromUtf8(w[1]);
    return fc || !merge.empty();
}
}  // namespace

// d == nullptr: paragraphs only (tables become paragraphs); with a document, tables, tab stops,
// newspaper columns and footnotes (from fns: docx footnote id -> paragraphs) are kept
// (cms: docx comment id -> comment, for w:commentReference)
static bool parseDocxImpl(const std::string& xml, std::vector<Para>& out, Document* d,
                          const std::map<std::string, std::vector<Para>>* fns,
                          const std::map<std::string, Comment>* cms = nullptr) {
    out.clear();
    Para cur;
    // structure state
    int tblDepth = 0, curTable = 0, row = -1, col = -1, tblBorder = -1;  // -1: no tblBorders seen
    std::vector<int16_t> grid;
    size_t cellParas = 0;
    std::vector<TabStop> tabs;
    bool inTabs = false, inSect = false;
    int sectCols = 0, pendingSect = -1;
    size_t sectionStart = 0;
    auto applySection = [&](size_t endIncl, int n) {
        for (size_t k = sectionStart; k <= endIncl && k < out.size(); ++k)
            if (!out[k].table) out[k].ncols = (uint8_t)(n >= 2 ? n : 0);
        sectionStart = endIncl + 1;
    };
    bool inP = false, inPPr = false, inRPr = false, inRun = false, inT = false;
    bool b = false, it = false, u = false;
    int insDepth = 0, delDepth = 0;  // inside w:ins / w:moveTo, w:del / w:moveFrom
    auto runAttr = [&]() {
        return (uint8_t)((b ? A_BOLD : 0) | (it ? A_ITALIC : 0) | (u ? A_UNDER : 0) | (insDepth ? A_INS : 0) | (delDepth ? A_DEL : 0));
    };
    bool pendingPage = false;
    int skipDepth = 0;
    std::string skipName;
    std::string pStyle;
    bool pJc = false, pInd = false;  // the paragraph sets its own alignment / indents
    int pDepth = 0;  // nested w:p (text boxes)
    // fields: complex (w:fldChar begin / instrText / separate / result / end) and w:fldSimple
    int fld = 0;             // 1 instruction, 2 result
    bool fldKnown = false;   // the field became a character of ours: its result is not shown
    bool inInstr = false;
    std::string fldInstr;
    auto emitField = [&](char32_t fc, const std::u32string& merge) {
        if (!inP) return;
        uint8_t a = runAttr();
        if (fc) {
            cur.t.push_back(Ch{fc, a});
            return;
        }
        cur.t.push_back(Ch{0xAB, a});
        for (char32_t c : merge) cur.t.push_back(Ch{c, a});
        cur.t.push_back(Ch{0xBB, a});
    };

    auto flushPara = [&]() {
        if (!pStyle.empty()) {
            auto sit = g_dl.styles.find(pStyle);
            if (d && sit != g_dl.styles.end()) {  // a style of ours: its look comes from the style
                cur.style = (uint8_t)d->addStyle(sit->second);
                const StyleDef& sd = d->styleOf(cur);
                if (!pJc) cur.align = sd.align;
                if (!pInd) {
                    cur.indL = sd.indL;
                    cur.indR = sd.indR;
                }
            } else {
                std::string ps = pStyle;
                for (auto& c : ps) c = (char)tolower((unsigned char)c);
                if (ps.rfind("heading", 0) == 0 || ps == "title") {
                    for (auto& c : cur.t) c.a |= A_BOLD;
                }
            }
        }
        if (d) {
            cur.tabSet = (uint16_t)d->addTabSet(tabs);
            if (curTable && tblDepth >= 1) {
                cur.table = (uint16_t)curTable;
                cur.row = (uint16_t)std::max(0, row);
                cur.col = (uint8_t)std::clamp(col, 0, 250);
                cur.pageBefore = false;
                ++cellParas;
            }
        }
        out.push_back(cur);
        if (pendingSect >= 0) {
            applySection(out.size() - 1, pendingSect);
            pendingSect = -1;
        }
        Para np;
        np.align = cur.align;
        np.indL = cur.indL;
        np.indR = cur.indR;
        cur = np;
    };

    xmlWalk(
        xml,
        [&](const XTag& t) {
            if (skipDepth) {
                if (t.name == skipName) {
                    if (t.end) --skipDepth;
                    else if (!t.selfClose) ++skipDepth;
                }
                return;
            }
            const std::string& nm = t.name;
            // revisions: inserted / deleted runs (moves count as a deletion and an insertion); the
            // self-closing forms inside w:rPr mark a paragraph mark as changed - not kept
            if (!t.selfClose && (nm == "w:ins" || nm == "w:moveTo")) {
                insDepth = std::max(0, insDepth + (t.end ? -1 : 1));
                return;
            }
            if (!t.selfClose && (nm == "w:del" || nm == "w:moveFrom")) {
                delDepth = std::max(0, delDepth + (t.end ? -1 : 1));
                return;
            }
            if (!t.end && !t.selfClose &&
                (nm == "w:drawing" || nm == "w:pict" || nm == "mc:Fallback" || nm == "w:object" ||
                 (!d && nm == "w:footnoteReference") || nm == "w:txbxContent" ||
                 // formatting revisions hold the old formatting: not ours to apply
                 nm == "w:rPrChange" || nm == "w:pPrChange" || nm == "w:sectPrChange" || nm == "w:tblPrChange" ||
                 nm == "w:trPrChange" || nm == "w:tcPrChange" || nm == "w:tblGridChange" || nm == "w:numberingChange")) {
                skipName = nm;
                skipDepth = 1;
                return;
            }
            if (nm == "w:fldSimple") {
                if (!t.end) {
                    char32_t fc = 0;
                    std::u32string mg;
                    if (t.attr.count("w:instr") && docxFieldOf(t.attr.at("w:instr"), fc, mg)) {
                        emitField(fc, mg);
                        if (!t.selfClose) {  // its result runs are not ours to show
                            skipName = nm;
                            skipDepth = 1;
                        }
                    }
                }
                return;
            }
            if (nm == "w:fldChar" && !t.end) {
                std::string ty = t.attr.count("w:fldCharType") ? t.attr.at("w:fldCharType") : "";
                if (ty == "begin") {
                    fld = 1;
                    fldKnown = false;
                    fldInstr.clear();
                } else if (ty == "separate" && fld == 1) {
                    fld = 2;
                    char32_t fc = 0;
                    std::u32string mg;
                    fldKnown = docxFieldOf(fldInstr, fc, mg);
                    if (fldKnown) emitField(fc, mg);
                } else if (ty == "end") {
                    if (fld == 1) {  // no result part
                        char32_t fc = 0;
                        std::u32string mg;
                        if (docxFieldOf(fldInstr, fc, mg)) emitField(fc, mg);
                    }
                    fld = 0;
                    fldKnown = false;
                }
                return;
            }
            if (nm == "w:instrText") {
                inInstr = !t.end && !t.selfClose;
                return;
            }
            if (d) {
                if (nm == "w:tbl") {
                    if (!t.end && !t.selfClose) {
                        if (++tblDepth == 1) {
                            grid.clear();
                            curTable = 0;
                            row = -1;
                            tblBorder = -1;
                        }
                    } else if (t.end && --tblDepth == 0) {
                        curTable = 0;
                    }
                    return;
                }
                if (tblDepth == 1) {
                    if (nm == "w:gridCol" && !t.end) {
                        long w = t.attr.count("w:w") ? strtol(t.attr.at("w:w").c_str(), nullptr, 10) : 1440;
                        grid.push_back((int16_t)std::max(2L, (w + 72) / 144 - 1));
                        return;
                    }
                    if (!curTable && !t.end && (nm == "w:top" || nm == "w:left" || nm == "w:bottom" || nm == "w:right" ||
                                                nm == "w:insideH" || nm == "w:insideV") && t.attr.count("w:val")) {
                        // a w:tblBorders side (only seen before the first row): double, single or none
                        const std::string& v = t.attr.at("w:val");
                        int b = v == "nil" || v == "none" ? 0 : v.find("double") != std::string::npos ? 2 : 1;
                        tblBorder = std::max(tblBorder, b);
                        return;
                    }
                    if (nm == "w:tr" && !t.end && !t.selfClose) {
                        if (!curTable) {
                            TableDef def;
                            def.widths = grid.empty() ? std::vector<int16_t>{20} : grid;
                            if (tblBorder >= 0) def.border = (uint8_t)tblBorder;
                            curTable = d->addTable(def);
                        }
                        ++row;
                        col = -1;
                        return;
                    }
                    if (nm == "w:tc") {
                        if (!t.end && !t.selfClose) {
                            ++col;
                            cellParas = 0;
                        } else if (t.end && cellParas == 0) {  // a cell without paragraphs
                            Para e;
                            e.table = (uint16_t)curTable;
                            e.row = (uint16_t)std::max(0, row);
                            e.col = (uint8_t)std::max(0, col);
                            out.push_back(e);
                        }
                        return;
                    }
                    if (nm == "w:gridSpan" && !t.end && t.attr.count("w:val")) {
                        // a merged cell: keep the columns lined up with empty cells after it
                        long span = strtol(t.attr.at("w:val").c_str(), nullptr, 10);
                        (void)span;
                    }
                }
                if (nm == "w:commentReference" && !t.end && cms && t.attr.count("w:id")) {
                    auto cit = cms->find(t.attr.at("w:id"));
                    if (cit != cms->end() && inP) cur.t.push_back(Ch{COMMENT_BASE + (char32_t)d->newComment(cit->second), 0});
                    return;
                }
                if (nm == "w:footnoteReference" && !t.end && fns && t.attr.count("w:id")) {
                    auto fit = fns->find(t.attr.at("w:id"));
                    uint8_t a = runAttr();
                    int id = d->newNote(fit != fns->end() ? fit->second : std::vector<Para>(1));
                    if (inP) cur.t.push_back(Ch{NOTE_BASE + (char32_t)id, a});
                    return;
                }
                if (nm == "w:sectPr") {
                    if (!t.end && !t.selfClose) {
                        inSect = true;
                        sectCols = 0;
                    } else if (t.end) {
                        inSect = false;
                        if (inP) pendingSect = sectCols;               // ends with this paragraph
                        else if (!out.empty()) applySection(out.size() - 1, sectCols);  // the final section
                    }
                    return;
                }
                if (inSect) {
                    if (nm == "w:cols" && t.attr.count("w:num")) sectCols = (int)strtol(t.attr.at("w:num").c_str(), nullptr, 10);
                    else if ((nm == "w:headerReference" || nm == "w:footerReference") && !t.end && t.attr.count("r:id")) {
                        std::string ty = t.attr.count("w:type") ? t.attr.at("w:type") : "default";
                        g_dl.hf[std::string(nm == "w:headerReference" ? "header-" : "footer-") + ty] = t.attr.at("r:id");
                    } else if (nm == "w:titlePg" && !t.end) g_dl.titlePg = onOff(t);
                    else if (nm == "w:pgNumType" && !t.end) {
                        if (t.attr.count("w:start")) g_dl.pgStart = strtol(t.attr.at("w:start").c_str(), nullptr, 10);
                        std::string f = t.attr.count("w:fmt") ? t.attr.at("w:fmt") : "";
                        g_dl.pgFmt = f == "lowerRoman" ? 1 : f == "upperRoman" ? 2 : 0;
                    }
                    return;
                }
            }
            if (nm == "w:p") {
                if (t.end) {
                    if (--pDepth == 0) {
                        flushPara();
                        inP = false;
                    }
                } else if (t.selfClose) {
                    Para np;
                    if (pendingPage) np.pageBefore = true;
                    pendingPage = false;
                    out.push_back(np);
                } else {
                    if (pDepth++ == 0) {
                        inP = true;
                        cur = Para{};
                        pStyle.clear();
                        pJc = pInd = false;
                        if (pendingPage) cur.pageBefore = true;
                        pendingPage = false;
                    }
                }
                return;
            }
            if (!inP) return;
            if (nm == "w:pPr") {
                inPPr = !t.end && !t.selfClose;
                if (inPPr) tabs.clear();
                return;
            }
            if (nm == "w:tabs") {
                inTabs = !t.end && !t.selfClose;
                return;
            }
            if (inTabs && nm == "w:tab" && !t.end) {
                std::string v = t.attr.count("w:val") ? t.attr.at("w:val") : "left";
                long pos = t.attr.count("w:pos") ? strtol(t.attr.at("w:pos").c_str(), nullptr, 10) : 0;
                if (v == "clear" || v == "bar" || pos < 0) return;
                TabStop ts;
                ts.pos = (int16_t)((pos + 72) / 144);
                ts.kind = v == "right" || v == "end" ? TAB_RIGHT : v == "center" ? TAB_CENTER : v == "decimal" ? TAB_DECIMAL : TAB_LEFT;
                tabs.push_back(ts);
                return;
            }
            if (nm == "w:r") {
                if (!t.end && !t.selfClose) {
                    inRun = true;
                    b = it = u = false;
                } else inRun = false;
                return;
            }
            if (nm == "w:rPr") {
                inRPr = !t.end && !t.selfClose && inRun;
                return;
            }
            if (nm == "w:t" || nm == "w:delText") {
                inT = !t.end && !t.selfClose;
                return;
            }
            if (t.end) return;
            if (inPPr && !inRun) {
                if (nm == "w:jc") {
                    pJc = true;
                    std::string v = t.attr.count("w:val") ? t.attr.at("w:val") : "";
                    cur.align = v == "center" ? AL_CENTER : (v == "right" || v == "end") ? AL_RIGHT : v == "both" ? AL_JUSTIFY : AL_LEFT;
                } else if (nm == "w:ind") {
                    pInd = true;
                    for (const char* k : {"w:left", "w:start"})
                        if (t.attr.count(k)) cur.indL = (int16_t)std::max(0L, (strtol(t.attr.at(k).c_str(), nullptr, 10) + 72) / 144);
                    for (const char* k : {"w:right", "w:end"})
                        if (t.attr.count(k)) cur.indR = (int16_t)std::max(0L, (strtol(t.attr.at(k).c_str(), nullptr, 10) + 72) / 144);
                } else if (nm == "w:pageBreakBefore") {
                    if (onOff(t)) cur.pageBefore = true;
                } else if (nm == "w:pStyle") {
                    if (t.attr.count("w:val")) pStyle = t.attr.at("w:val");
                }
                return;
            }
            if (inRPr) {
                if (nm == "w:b") b = onOff(t);
                else if (nm == "w:i") it = onOff(t);
                else if (nm == "w:u") u = onOff(t);
                return;
            }
            if (inRun) {
                if (fld == 2 && fldKnown) return;  // the result of a field we keep as a character
                uint8_t a = runAttr();
                if (nm == "w:tab") cur.t.push_back(Ch{U'\t', a});
                else if (nm == "w:br" || nm == "w:cr") {
                    bool page = t.attr.count("w:type") && t.attr.at("w:type") == "page";
                    flushPara();
                    if (page) cur.pageBefore = true;
                } else if (nm == "w:noBreakHyphen") cur.t.push_back(Ch{U'-', a});
                else if (nm == "w:sym" && t.attr.count("w:char")) {
                    unsigned long v = strtoul(t.attr.at("w:char").c_str(), nullptr, 16);
                    if (v >= 0xF000) v -= 0xF000;
                    cur.t.push_back(Ch{(char32_t)v, a});
                }
            }
        },
        [&](const std::string& text) {
            if (skipDepth) return;
            if (inInstr) {
                fldInstr += text;
                return;
            }
            if (!inT || !inRun || (fld == 2 && fldKnown) || fld == 1) return;
            uint8_t a = runAttr();
            for (char32_t c : fromUtf8(text)) {
                if (c == U'\r' || c == U'\n') continue;
                cur.t.push_back(Ch{c, a});
            }
        });
    if (inP) flushPara();
    normalize(out);
    return true;
}

bool parseDocxXml(const std::string& xml, std::vector<Para>& out) { return parseDocxImpl(xml, out, nullptr, nullptr); }

// ============================================================ DOCX
// paragraph styles of styles.xml (styleId -> our definition)
static void parseDocxStyles(const std::string& x, std::map<std::string, StyleDef>& out) {
    std::string id;
    StyleDef def;
    bool inStyle = false, para = false, inRPr = false, hasLevel = false;
    xmlWalk(
        x,
        [&](const XTag& t) {
            const std::string& nm = t.name;
            auto val = [&]() { return t.attr.count("w:val") ? t.attr.at("w:val") : std::string(); };
            if (nm == "w:style") {
                if (!t.end && !t.selfClose) {
                    inStyle = true;
                    para = !t.attr.count("w:type") || t.attr.at("w:type") == "paragraph";
                    id = t.attr.count("w:styleId") ? t.attr.at("w:styleId") : "";
                    def = StyleDef();
                    hasLevel = false;
                } else if (t.end && inStyle) {
                    inStyle = false;
                    if (para && !id.empty() && !def.name.empty()) {
                        std::u32string ln;
                        for (char32_t c : def.name) ln += (c >= U'A' && c <= U'Z') ? c + 32 : c;
                        if (!hasLevel && ln.size() == 9 && ln.compare(0, 8, U"heading ") == 0 && ln[8] >= U'1' && ln[8] <= U'9')
                            def.level = (uint8_t)(ln[8] - U'0');
                        if (ln.compare(0, 7, U"heading") == 0 && def.name[0] == U'h') def.name[0] = U'H';
                        out[id] = def;
                    }
                }
                return;
            }
            if (!inStyle || t.end) {
                if (nm == "w:rPr" && t.end) inRPr = false;
                return;
            }
            if (nm == "w:rPr") inRPr = !t.selfClose;
            else if (nm == "w:name") def.name = fromUtf8(val());
            else if (nm == "w:outlineLvl") {
                long v = strtol(val().c_str(), nullptr, 10);
                if (v >= 0 && v < 9) {
                    def.level = (uint8_t)(v + 1);
                    hasLevel = true;
                }
            } else if (nm == "w:jc") {
                std::string v = val();
                def.align = v == "center" ? AL_CENTER : (v == "right" || v == "end") ? AL_RIGHT : v == "both" ? AL_JUSTIFY : AL_LEFT;
            } else if (nm == "w:ind") {
                for (const char* k : {"w:left", "w:start"})
                    if (t.attr.count(k)) def.indL = (int16_t)std::max(0L, (strtol(t.attr.at(k).c_str(), nullptr, 10) + 72) / 144);
                for (const char* k : {"w:right", "w:end"})
                    if (t.attr.count(k)) def.indR = (int16_t)std::max(0L, (strtol(t.attr.at(k).c_str(), nullptr, 10) + 72) / 144);
            } else if (inRPr && nm == "w:b") def.attr = onOff(t) ? (def.attr | A_BOLD) : (def.attr & ~A_BOLD);
            else if (inRPr && nm == "w:i") def.attr = onOff(t) ? (def.attr | A_ITALIC) : (def.attr & ~A_ITALIC);
            else if (inRPr && nm == "w:u") def.attr = onOff(t) ? (def.attr | A_UNDER) : (def.attr & ~A_UNDER);
        },
        [](const std::string&) {});
}

// header / footer paragraphs: a line that is only the page number becomes the page-number position
// (top: 1 left 2 centre 3 right; bottom: 5 6 7); returns that position or 0
static int takePageNumberLine(std::vector<Para>& ps, bool footer) {
    int pos = 0;
    for (size_t k = 0; k < ps.size(); ++k) {
        int fields = 0, other = 0;
        for (const Ch& c : ps[k].t) {
            if (c.c == FIELD_PAGE) ++fields;
            else if (c.c != U' ' && c.c != U'\t' && c.c != U'-') ++other;
        }
        if (fields == 1 && other == 0) {
            int k3 = ps[k].align == AL_CENTER ? 2 : ps[k].align == AL_RIGHT ? 3 : 1;
            pos = (footer ? 4 : 0) + k3;
            ps.erase(ps.begin() + k);
            break;
        }
    }
    bool empty = true;
    for (const Para& P : ps)
        if (!P.t.empty()) empty = false;
    if (empty) ps.clear();
    return pos;
}

static bool loadDocx(const std::string& raw, Document& d, std::wstring& err) {
    mz_zip_archive z;
    memset(&z, 0, sizeof z);
    if (!mz_zip_reader_init_mem(&z, raw.data(), raw.size(), 0)) {
        err = L"Not a valid DOCX (zip) file";
        return false;
    }
    size_t sz = 0;
    void* p = mz_zip_reader_extract_file_to_heap(&z, "word/document.xml", &sz, 0);
    size_t fsz = 0;
    void* fp = mz_zip_reader_extract_file_to_heap(&z, "word/footnotes.xml", &fsz, 0);
    std::string commentsXml, settingsXml, stylesXml, relsXml;
    for (auto part : {std::make_pair("word/comments.xml", &commentsXml), std::make_pair("word/settings.xml", &settingsXml),
                      std::make_pair("word/styles.xml", &stylesXml), std::make_pair("word/_rels/document.xml.rels", &relsXml)}) {
        size_t n = 0;
        if (void* q = mz_zip_reader_extract_file_to_heap(&z, part.first, &n, 0)) {
            part.second->assign((const char*)q, n);
            mz_free(q);
        }
    }
    g_dl = DocxLoad();
    parseDocxStyles(stylesXml, g_dl.styles);
    // relationship id -> part, for the headers and footers the body's sectPr names
    std::map<std::string, std::string> rels;
    xmlWalk(relsXml, [&](const XTag& t) {
        if (t.name == "Relationship" && t.attr.count("Id") && t.attr.count("Target")) rels[t.attr.at("Id")] = t.attr.at("Target");
    }, [](const std::string&) {});
    auto partXml = [&](const std::string& rid) {
        std::string out;
        auto it = rels.find(rid);
        if (it == rels.end()) return out;
        std::string name = it->second;
        if (name.rfind("/", 0) == 0) name = name.substr(1);
        else name = "word/" + name;
        size_t n = 0;
        if (void* q = mz_zip_reader_extract_file_to_heap(&z, name.c_str(), &n, 0)) {
            out.assign((const char*)q, n);
            mz_free(q);
        }
        return out;
    };
    if (!p) {
        if (fp) mz_free(fp);
        mz_zip_reader_end(&z);
        err = L"DOCX has no word/document.xml";
        return false;
    }
    std::string xml((const char*)p, sz);
    mz_free(p);
    std::map<std::string, std::vector<Para>> fns;
    if (fp) {
        std::string fx((const char*)fp, fsz);
        mz_free(fp);
        size_t at = 0;
        while ((at = fx.find("<w:footnote ", at)) != std::string::npos) {
            size_t tagEnd = fx.find('>', at);
            size_t close = fx.find("</w:footnote>", at);
            if (tagEnd == std::string::npos || close == std::string::npos) break;
            std::string tag = fx.substr(at, tagEnd - at);
            size_t ip = tag.find("w:id=\"");
            if (ip != std::string::npos && tag.find("w:type=") == std::string::npos) {
                std::string id = tag.substr(ip + 6, tag.find('"', ip + 6) - (ip + 6));
                std::vector<Para> np;
                parseDocxImpl(fx.substr(tagEnd + 1, close - tagEnd - 1), np, nullptr, nullptr);
                for (Para& q : np)  // the number at the start of the note
                    while (!q.t.empty() && q.t[0].c == U' ') q.t.erase(q.t.begin());
                fns[id] = np;
            }
            at = close + 13;
        }
    }
    // comments: <w:comment w:id w:author w:date w:initials> paragraphs </w:comment>
    std::map<std::string, Comment> cms;
    for (size_t at = 0; (at = commentsXml.find("<w:comment ", at)) != std::string::npos;) {
        size_t tagEnd = commentsXml.find('>', at), close = commentsXml.find("</w:comment>", at);
        if (tagEnd == std::string::npos) break;
        std::string id;
        Comment c;
        xmlWalk(commentsXml.substr(at, tagEnd - at + 1), [&](const XTag& t) {
            auto get = [&](const char* k) { return t.attr.count(k) ? t.attr.at(k) : std::string(); };
            id = get("w:id");
            c.author = fromUtf8(get("w:author"));
            c.initials = fromUtf8(get("w:initials"));
            c.date = fromUtf8(get("w:date"));
        }, [](const std::string&) {});
        bool selfClose = commentsXml[tagEnd - 1] == '/';
        if (!selfClose && close != std::string::npos) parseDocxImpl(commentsXml.substr(tagEnd + 1, close - tagEnd - 1), c.text, nullptr, nullptr);
        if (c.text.empty()) c.text.resize(1);
        if (!id.empty()) cms[id] = c;
        at = selfClose || close == std::string::npos ? tagEnd + 1 : close + 12;
    }
    {
        size_t tr = settingsXml.find("<w:trackRevisions");
        if (tr != std::string::npos) {
            std::string tag = settingsXml.substr(tr, settingsXml.find('>', tr) - tr);
            d.set.trackChanges = tag.find("w:val=\"0\"") == std::string::npos && tag.find("w:val=\"false\"") == std::string::npos;
        }
    }
    std::vector<Para> paras;
    parseDocxImpl(xml, paras, &d, &fns, &cms);
    d.paras = std::move(paras);
    fixTables(d);
    // headers, footers and page numbering (from the last sectPr: the document's main section)
    for (int footer = 0; footer < 2; ++footer) {
        const char* kind = footer ? "footer-" : "header-";
        auto it = g_dl.hf.find(std::string(kind) + "default");
        if (it == g_dl.hf.end()) continue;
        std::string hx = partXml(it->second);
        std::vector<Para> ps;
        if (!hx.empty()) parseDocxImpl(hx, ps, nullptr, nullptr);
        int pos = takePageNumberLine(ps, footer != 0);
        auto ev = g_dl.hf.find(std::string(kind) + "even");
        if (pos && ev != g_dl.hf.end()) {  // a number on the even pages too: alternating
            std::vector<Para> pe;
            std::string ex = partXml(ev->second);
            if (!ex.empty()) parseDocxImpl(ex, pe, nullptr, nullptr);
            if (takePageNumberLine(pe, footer != 0)) pos = footer ? 8 : 4;
        }
        if (pos) d.set.pageNumPos = (uint8_t)pos;
        (footer ? d.set.footer : d.set.header) = ps;
    }
    d.set.hfSkipFirst = g_dl.titlePg;
    if (g_dl.pgStart > 0) d.set.pageNumStart = (int)g_dl.pgStart;
    d.set.pageNumFmt = (uint8_t)g_dl.pgFmt;
    g_dl.styles.clear();
    mz_zip_reader_end(&z);
    // page margins from sectPr, if present
    auto grab = [&](const char* attr) -> long {
        size_t s = xml.find("<w:pgMar");
        if (s == std::string::npos) return -1;
        size_t e = xml.find('>', s);
        std::string tag = xml.substr(s, e - s);
        std::string key = std::string(attr) + "=\"";
        size_t k = tag.find(key);
        if (k == std::string::npos) return -1;
        return strtol(tag.c_str() + k + key.size(), nullptr, 10);
    };
    long ml = grab("w:left"), mr = grab("w:right");
    if (ml > 0) d.set.marginL = (int)std::max(1L, (ml + 72) / 144);
    if (mr > 0) d.set.marginR = (int)std::max((long)d.set.marginL + 20, 84 - (mr + 72) / 144);
    return true;
}

// while saving a DOCX: revision ids, who and when, and the comments referred to (docx id = index)
namespace {
struct DocxSave {
    int revId = 1;
    std::string author, date;
    std::vector<int> comments;
} g_dx;
}  // namespace

static std::string docxRuns(const Document& d, const Para& P, std::vector<int>* notesOut) {
    std::string o;
    size_t i = 0;
    while (i < P.t.size()) {
        if (isCommentRef(P.t[i].c)) {  // a comment anchor: an empty range and the reference mark
            int id = (int)(P.t[i].c - COMMENT_BASE);
            if (notesOut && d.comments.count(id)) {
                std::string k = std::to_string(g_dx.comments.size());
                g_dx.comments.push_back(id);
                o += "<w:commentRangeStart w:id=\"" + k + "\"/><w:commentRangeEnd w:id=\"" + k +
                     "\"/><w:r><w:rPr><w:rStyle w:val=\"CommentReference\"/></w:rPr><w:commentReference w:id=\"" + k + "\"/></w:r>";
            }
            ++i;
            continue;
        }
        uint8_t a = P.t[i].a;
        std::string rpr;
        if (a & A_FORMAT) {
            rpr = "<w:rPr>";
            if (a & A_BOLD) rpr += "<w:b/>";
            if (a & A_ITALIC) rpr += "<w:i/>";
            if (a & A_UNDER) rpr += "<w:u w:val=\"single\"/>";
            rpr += "</w:rPr>";
        }
        // revisions wrap the run: <w:ins>, <w:del> (its text in w:delText)
        std::string post;
        auto rev = [&](const char* tag) {
            o += std::string("<") + tag + " w:id=\"" + std::to_string(g_dx.revId++) + "\" w:author=\"" + xmlEscape(g_dx.author) +
                 "\" w:date=\"" + g_dx.date + "\">";
            post = std::string("</") + tag + ">" + post;
        };
        if (a & A_INS) rev("w:ins");
        if (a & A_DEL) rev("w:del");
        const char* tt = (a & A_DEL) ? "w:delText" : "w:t";
        o += "<w:r>" + rpr;
        std::u32string run;
        auto flush = [&]() {
            if (!run.empty()) o += std::string("<") + tt + " xml:space=\"preserve\">" + xmlEscape(toUtf8(run)) + "</" + tt + ">";
            run.clear();
        };
        while (i < P.t.size() && P.t[i].a == a && !isCommentRef(P.t[i].c)) {
            char32_t c = P.t[i].c;
            size_t mEnd = 0;
            std::u32string mName;
            if (isField(c) || (!(a & A_DEL) && mergeFieldAt(P.t, i, mEnd, mName))) {
                // PAGE / NUMPAGES / MERGEFIELD: a simple field with its current result
                flush();
                std::string instr = c == FIELD_PAGE ? " PAGE " : c == FIELD_PAGES ? " NUMPAGES " : " MERGEFIELD " + toUtf8(mName) + " ";
                std::string res = isField(c) ? "1" : toUtf8(U"\u00AB" + mName + U"\u00BB");
                o += "</w:r><w:fldSimple w:instr=\"" + xmlEscape(instr) + "\"><w:r>" + rpr + "<w:t>" + xmlEscape(res) +
                     "</w:t></w:r></w:fldSimple><w:r>" + rpr;
                i = isField(c) ? i + 1 : mEnd;
                continue;
            }
            if (c == U'\t') {
                flush();
                o += "<w:tab/>";
            } else if (isNoteRef(c)) {
                flush();
                if (notesOut) {
                    notesOut->push_back((int)(c - NOTE_BASE));
                    o += "</w:r><w:r><w:rPr><w:rStyle w:val=\"FootnoteReference\"/><w:vertAlign w:val=\"superscript\"/></w:rPr>"
                         "<w:footnoteReference w:id=\"" + std::to_string(notesOut->size()) + "\"/></w:r><w:r>" + rpr;
                }
            } else if (c >= 0x20 && c != 0xFFFE && c != 0xFFFF && c < 0x110000 && !isSpecialChar(c)) run += c;
            ++i;
        }
        flush();
        o += "</w:r>" + post;
    }
    return o;
}

static std::string docxCommentsXml(const Document& d) {
    std::string o =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<w:comments xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">";
    for (size_t k = 0; k < g_dx.comments.size(); ++k) {
        const Comment& c = d.comments.at(g_dx.comments[k]);
        o += "<w:comment w:id=\"" + std::to_string(k) + "\" w:author=\"" + xmlEscape(toUtf8(c.author)) + "\"";
        if (!c.date.empty()) o += " w:date=\"" + xmlEscape(toUtf8(c.date)) + "\"";
        o += " w:initials=\"" + xmlEscape(toUtf8(c.initials)) + "\">";
        std::vector<Para> paras = c.text.empty() ? std::vector<Para>(1) : c.text;
        for (size_t q = 0; q < paras.size(); ++q) {
            o += "<w:p><w:pPr><w:pStyle w:val=\"CommentText\"/></w:pPr>";
            if (q == 0) o += "<w:r><w:rPr><w:rStyle w:val=\"CommentReference\"/></w:rPr><w:annotationRef/></w:r>";
            o += docxRuns(d, paras[q], nullptr) + "</w:p>";
        }
        o += "</w:comment>";
    }
    return o + "</w:comments>";
}

static bool hasHeaderPart(const DocSettings& s) { return !s.header.empty() || (s.pageNumPos >= 1 && s.pageNumPos <= 4); }
static bool hasFooterPart(const DocSettings& s) { return !s.footer.empty() || s.pageNumPos >= 5; }
static bool alternatingPages(const DocSettings& s) { return s.pageNumPos == 4 || s.pageNumPos == 8; }

static std::string docxSectPr(const Document& d, int ncols, bool continuous) {
    std::string o = "<w:sectPr>";
    const DocSettings& st = d.set;
    if (hasHeaderPart(st)) {
        o += "<w:headerReference w:type=\"default\" r:id=\"rIdH1\"/>";
        if (alternatingPages(st)) o += "<w:headerReference w:type=\"even\" r:id=\"rIdH2\"/>";
    }
    if (hasFooterPart(st)) {
        o += "<w:footerReference w:type=\"default\" r:id=\"rIdF1\"/>";
        if (alternatingPages(st)) o += "<w:footerReference w:type=\"even\" r:id=\"rIdF2\"/>";
    }
    if (continuous) o += "<w:type w:val=\"continuous\"/>";
    o += "<w:pgSz w:w=\"12240\" w:h=\"15840\"/><w:pgMar w:top=\"1440\" w:right=\"" +
         std::to_string(std::max(0, 84 - d.set.marginR) * 144) + "\" w:bottom=\"1440\" w:left=\"" +
         std::to_string(d.set.marginL * 144) + "\" w:header=\"720\" w:footer=\"720\" w:gutter=\"0\"/>";
    if (st.pageNumStart != 1 || st.pageNumFmt) {
        o += "<w:pgNumType";
        if (st.pageNumFmt) o += st.pageNumFmt == 1 ? " w:fmt=\"lowerRoman\"" : " w:fmt=\"upperRoman\"";
        if (st.pageNumStart != 1 && !continuous) o += " w:start=\"" + std::to_string(st.pageNumStart) + "\"";
        o += "/>";
    }
    if (ncols >= 2) o += "<w:cols w:num=\"" + std::to_string(ncols) + "\" w:space=\"720\"/>";
    if (st.hfSkipFirst) o += "<w:titlePg/>";
    o += "</w:sectPr>";
    return o;
}

// word/header1.xml etc.: the header or footer text plus the page number line (even: the left-hand
// pages of alternating numbering)
static std::string docxHdrFtrXml(const Document& d, bool footer, bool even) {
    const DocSettings& st = d.set;
    const char* root = footer ? "w:ftr" : "w:hdr";
    std::string o = std::string("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<") + root +
                    " xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
                    "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">";
    int pos = st.pageNumPos;
    bool numHere = footer ? pos >= 5 : (pos >= 1 && pos <= 4);
    std::string numPara;
    if (numHere) {
        int k = footer ? pos - 4 : pos;  // 1 left 2 centre 3 right 4 alternating
        const char* jc = k == 1 ? "left" : k == 2 ? "center" : k == 3 ? "right" : (even ? "left" : "right");
        numPara = std::string("<w:p><w:pPr><w:pStyle w:val=\"") + (footer ? "Footer" : "Header") + "\"/><w:jc w:val=\"" + jc +
                  "\"/></w:pPr><w:fldSimple w:instr=\" PAGE \"><w:r><w:t>1</w:t></w:r></w:fldSimple></w:p>";
    }
    if (!footer) o += numPara;
    const std::vector<Para>& text = footer ? st.footer : st.header;
    for (const Para& P : text) {
        o += std::string("<w:p><w:pPr><w:pStyle w:val=\"") + (footer ? "Footer" : "Header") + "\"/>";
        if (P.align == AL_CENTER) o += "<w:jc w:val=\"center\"/>";
        else if (P.align == AL_RIGHT) o += "<w:jc w:val=\"right\"/>";
        o += "</w:pPr>" + docxRuns(d, P, nullptr) + "</w:p>";
    }
    if (footer) o += numPara;
    if (text.empty() && numPara.empty()) o += "<w:p/>";
    return o + "</" + root + ">";
}

// styles.xml: Normal and every style the document has (built-in ones with Word's names)
static std::string docxStylesXml(const Document& d) {
    std::string o =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\" "
        "w:cs=\"Courier New\" w:eastAsia=\"Courier New\"/><w:sz w:val=\"24\"/><w:szCs w:val=\"24\"/>"
        "<w:lang w:val=\"en-US\"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr>"
        "<w:spacing w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault></w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/></w:style>";
    for (size_t i = 1; i < d.styles.size(); ++i) {
        const StyleDef& st = d.styles[i];
        std::string name = toUtf8(st.name);
        if (st.level && name.rfind("Heading", 0) == 0) name[0] = 'h';  // Word's built-in names are "heading 1" ...
        o += "<w:style w:type=\"paragraph\" w:styleId=\"" + styleIdOf(st) + "\"><w:name w:val=\"" + xmlEscape(name) +
             "\"/><w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/><w:pPr>";
        if (st.level) o += "<w:keepNext/>";
        if (st.spaceBefore) o += "<w:spacing w:before=\"" + std::to_string(st.spaceBefore * 240) + "\"/>";
        if (st.indL || st.indR)
            o += "<w:ind w:left=\"" + std::to_string(st.indL * 144) + "\" w:right=\"" + std::to_string(st.indR * 144) + "\"/>";
        if (st.align == AL_CENTER) o += "<w:jc w:val=\"center\"/>";
        else if (st.align == AL_RIGHT) o += "<w:jc w:val=\"right\"/>";
        else if (st.align == AL_JUSTIFY) o += "<w:jc w:val=\"both\"/>";
        if (st.level) o += "<w:outlineLvl w:val=\"" + std::to_string(st.level - 1) + "\"/>";
        o += "</w:pPr><w:rPr>";
        if (st.attr & A_BOLD) o += "<w:b/>";
        if (st.attr & A_ITALIC) o += "<w:i/>";
        if (st.attr & A_UNDER) o += "<w:u w:val=\"single\"/>";
        o += "</w:rPr></w:style>";
    }
    o += "<w:style w:type=\"paragraph\" w:styleId=\"Header\"><w:name w:val=\"header\"/><w:basedOn w:val=\"Normal\"/></w:style>"
         "<w:style w:type=\"paragraph\" w:styleId=\"Footer\"><w:name w:val=\"footer\"/><w:basedOn w:val=\"Normal\"/></w:style>";
    return o + "</w:styles>";
}

// document.xml; the footnote ids it refers to are appended to notes (docx id = index + 1)
static std::string docxDocumentXml(const Document& d, std::vector<int>* notes = nullptr) {
    std::string o =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><w:body>";
    const size_t n = d.paras.size();
    bool hadSect = false;  // later sections continue on the same page
    auto paraXml = [&](size_t pi, const std::string& extraPPr) {
        const Para& P = d.paras[pi];
        std::string x = "<w:p>";
        std::string ppr;
        if (P.pageBefore && pi && !P.table) ppr += "<w:pageBreakBefore/>";
        if (const std::vector<TabStop>* ts = d.tabsOf(P)) {
            ppr += "<w:tabs>";
            for (const TabStop& t : *ts) {
                const char* k = t.kind == TAB_RIGHT ? "right" : t.kind == TAB_CENTER ? "center" : t.kind == TAB_DECIMAL ? "decimal" : "left";
                ppr += std::string("<w:tab w:val=\"") + k + "\" w:pos=\"" + std::to_string(t.pos * 144) + "\"/>";
            }
            ppr += "</w:tabs>";
        }
        if (P.indL || P.indR)
            ppr += "<w:ind w:left=\"" + std::to_string(P.indL * 144) + "\" w:right=\"" + std::to_string(P.indR * 144) + "\"/>";
        if (P.align == AL_CENTER) ppr += "<w:jc w:val=\"center\"/>";
        else if (P.align == AL_RIGHT) ppr += "<w:jc w:val=\"right\"/>";
        else if (P.align == AL_JUSTIFY) ppr += "<w:jc w:val=\"both\"/>";
        ppr += extraPPr;
        if (P.style && P.style < d.styles.size()) ppr = "<w:pStyle w:val=\"" + styleIdOf(d.styles[P.style]) + "\"/>" + ppr;
        if (!ppr.empty()) x += "<w:pPr>" + ppr + "</w:pPr>";
        x += docxRuns(d, P, notes);
        x += "</w:p>";
        return x;
    };
    for (size_t pi = 0; pi < n;) {
        const Para& P = d.paras[pi];
        const TableDef* tdef = P.table ? d.tableOf(P) : nullptr;
        if (tdef) {
            size_t q = pi;
            while (q + 1 < n && d.paras[q + 1].table == P.table) ++q;
            o += "<w:tbl><w:tblPr><w:tblW w:w=\"0\" w:type=\"auto\"/>";
            {
                const char* v = tdef->border == 2 ? "double" : tdef->border ? "single" : "nil";
                o += "<w:tblBorders>";
                for (const char* side : {"top", "left", "bottom", "right", "insideH", "insideV"})
                    o += std::string("<w:") + side + " w:val=\"" + v + "\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>";
                o += "</w:tblBorders>";
            }
            o += "<w:tblLayout w:type=\"fixed\"/></w:tblPr><w:tblGrid>";
            for (int16_t w : tdef->widths) o += "<w:gridCol w:w=\"" + std::to_string((w + 1) * 144) + "\"/>";
            o += "</w:tblGrid>";
            for (size_t r = pi; r <= q;) {
                size_t re = r;
                while (re + 1 <= q && d.paras[re + 1].row == d.paras[r].row) ++re;
                o += "<w:tr>";
                for (size_t c = r; c <= re;) {
                    size_t ce = c;
                    while (ce + 1 <= re && d.paras[ce + 1].col == d.paras[c].col) ++ce;
                    int col = d.paras[c].col;
                    int w = col < (int)tdef->widths.size() ? tdef->widths[col] : 10;
                    o += "<w:tc><w:tcPr><w:tcW w:w=\"" + std::to_string((w + 1) * 144) + "\" w:type=\"dxa\"/></w:tcPr>";
                    for (size_t k = c; k <= ce; ++k) o += paraXml(k, "");
                    o += "</w:tc>";
                    c = ce + 1;
                }
                o += "</w:tr>";
                r = re + 1;
            }
            o += "</w:tbl>";
            pi = q + 1;
            continue;
        }
        // a newspaper-column section ends where the column count changes (at a body paragraph)
        std::string sect;
        size_t nx = pi + 1;
        while (nx < n && d.paras[nx].table) ++nx;  // tables don't change sections
        if (nx < n && d.paras[nx].ncols != P.ncols) {
            sect = docxSectPr(d, P.ncols, hadSect);
            hadSect = true;
        }
        o += paraXml(pi, sect);
        ++pi;
    }
    int lastCols = 0;
    for (size_t k = n; k-- > 0;)
        if (!d.paras[k].table) {
            lastCols = d.paras[k].ncols;
            break;
        }
    o += docxSectPr(d, lastCols, hadSect) + "</w:body></w:document>";
    return o;
}

static std::string docxFootnotesXml(const Document& d, const std::vector<int>& ids) {
    std::string o =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<w:footnotes xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:footnote w:type=\"separator\" w:id=\"-1\"><w:p><w:r><w:separator/></w:r></w:p></w:footnote>"
        "<w:footnote w:type=\"continuationSeparator\" w:id=\"0\"><w:p><w:r><w:continuationSeparator/></w:r></w:p></w:footnote>";
    for (size_t k = 0; k < ids.size(); ++k) {
        o += "<w:footnote w:id=\"" + std::to_string(k + 1) + "\">";
        auto it = d.notes.find(ids[k]);
        std::vector<Para> paras = it != d.notes.end() ? it->second : std::vector<Para>(1);
        if (paras.empty()) paras.resize(1);
        for (size_t q = 0; q < paras.size(); ++q) {
            o += "<w:p><w:pPr><w:pStyle w:val=\"FootnoteText\"/></w:pPr>";
            if (q == 0)
                o += "<w:r><w:rPr><w:rStyle w:val=\"FootnoteReference\"/><w:vertAlign w:val=\"superscript\"/></w:rPr>"
                     "<w:footnoteRef/></w:r><w:r><w:t xml:space=\"preserve\"> </w:t></w:r>";
            o += docxRuns(d, paras[q], nullptr);
            o += "</w:p>";
        }
        o += "</w:footnote>";
    }
    o += "</w:footnotes>";
    return o;
}

static std::string saveDocx(const Document& d, std::wstring& err) {
    const char* ct =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/word/document.xml\" "
        "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" "
        "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
        "<Override PartName=\"/word/settings.xml\" "
        "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.settings+xml\"/>"
        "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>"
        "<Override PartName=\"/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.extended-properties+xml\"/>"
        "</Types>";
    const char* rels =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>"
        "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/extended-properties\" Target=\"docProps/app.xml\"/>"
        "</Relationships>";
    const char* docRels =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/settings\" Target=\"settings.xml\"/>"
        "</Relationships>";
    const char* styles =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\" "
        "w:cs=\"Courier New\" w:eastAsia=\"Courier New\"/><w:sz w:val=\"24\"/><w:szCs w:val=\"24\"/>"
        "<w:lang w:val=\"en-US\"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr>"
        "<w:spacing w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault></w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/></w:style>"
        "</w:styles>";
    std::string settings =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<w:settings xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:defaultTabStop w:val=\"" + std::to_string(d.set.tab * 144) + "\"/>"
        "<w:compat><w:compatSetting w:name=\"compatibilityMode\" w:uri=\"http://schemas.microsoft.com/office/word\" w:val=\"15\"/></w:compat>"
        "</w:settings>";
    const char* core =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" "
        "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" "
        "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"><dc:creator>RetroWrite</dc:creator></cp:coreProperties>";
    const char* app =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\">"
        "<Application>RetroWrite</Application></Properties>";
    g_dx = DocxSave();
    g_dx.author = toUtf8(revisionAuthor());
    g_dx.date = isoDate(utcNow());
    std::vector<int> noteIds;
    std::string docXml = docxDocumentXml(d, &noteIds);
    std::string ctS = ct, docRelsS = docRels, settingsS = settings;
    std::string stylesS = docxStylesXml(d);
    (void)styles;
    std::vector<std::pair<std::string, std::string>> hfParts;  // part name, xml
    auto addHf = [&](bool footer, bool even) {
        std::string part = std::string(footer ? "footer" : "header") + (even ? "2" : "1") + ".xml";
        hfParts.push_back({"word/" + part, docxHdrFtrXml(d, footer, even)});
        ctS.insert(ctS.find("</Types>"), "<Override PartName=\"/word/" + part +
                                             "\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml." +
                                             (footer ? "footer" : "header") + "+xml\"/>");
        docRelsS.insert(docRelsS.find("</Relationships>"),
                        std::string("<Relationship Id=\"rId") + (footer ? "F" : "H") + (even ? "2" : "1") +
                            "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/" + (footer ? "footer" : "header") +
                            "\" Target=\"" + part + "\"/>");
    };
    if (hasHeaderPart(d.set)) {
        addHf(false, false);
        if (alternatingPages(d.set)) addHf(false, true);
    }
    if (hasFooterPart(d.set)) {
        addHf(true, false);
        if (alternatingPages(d.set)) addHf(true, true);
    }
    if (alternatingPages(d.set)) settingsS.insert(settingsS.find("<w:defaultTabStop"), "<w:evenAndOddHeaders/>");
    std::string fnXml;
    if (!noteIds.empty()) {
        fnXml = docxFootnotesXml(d, noteIds);
        ctS.insert(ctS.find("</Types>"),
                   "<Override PartName=\"/word/footnotes.xml\" "
                   "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.footnotes+xml\"/>");
        docRelsS.insert(docRelsS.find("</Relationships>"),
                        "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/footnotes\" "
                        "Target=\"footnotes.xml\"/>");
        settingsS.insert(settingsS.find("<w:compat>"), "<w:footnotePr><w:footnote w:id=\"-1\"/><w:footnote w:id=\"0\"/></w:footnotePr>");
    }
    std::string cmXml;
    if (!g_dx.comments.empty()) {
        cmXml = docxCommentsXml(d);
        ctS.insert(ctS.find("</Types>"),
                   "<Override PartName=\"/word/comments.xml\" "
                   "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.comments+xml\"/>");
        docRelsS.insert(docRelsS.find("</Relationships>"),
                        "<Relationship Id=\"rId4\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/comments\" "
                        "Target=\"comments.xml\"/>");
    }
    if (d.set.trackChanges) settingsS.insert(settingsS.find("<w:defaultTabStop"), "<w:trackRevisions/>");

    mz_zip_archive z;
    memset(&z, 0, sizeof z);
    if (!mz_zip_writer_init_heap(&z, 0, 64 * 1024)) {
        err = L"zip init failed";
        return {};
    }
    struct E { const char* name; std::string data; };
    std::vector<E> files = {{"[Content_Types].xml", ctS}, {"_rels/.rels", rels}, {"word/document.xml", docXml},
                            {"word/_rels/document.xml.rels", docRelsS}, {"word/styles.xml", stylesS},
                            {"word/settings.xml", settingsS}, {"docProps/core.xml", core}, {"docProps/app.xml", app}};
    if (!fnXml.empty()) files.push_back({"word/footnotes.xml", fnXml});
    if (!cmXml.empty()) files.push_back({"word/comments.xml", cmXml});
    for (auto& hp : hfParts) files.push_back({hp.first.c_str(), hp.second});
    for (auto& f : files) {
        if (!mz_zip_writer_add_mem(&z, f.name, f.data.data(), f.data.size(), MZ_DEFAULT_COMPRESSION)) {
            err = L"zip write failed";
            mz_zip_writer_end(&z);
            return {};
        }
    }
    void* buf = nullptr;
    size_t sz = 0;
    if (!mz_zip_writer_finalize_heap_archive(&z, &buf, &sz)) {
        err = L"zip finalize failed";
        mz_zip_writer_end(&z);
        return {};
    }
    std::string out((const char*)buf, sz);
    mz_zip_writer_end(&z);
    return out;
}

// ============================================================ PDF
void printLayout(const Document& d, Layout& lay) {
    LayoutParams lp;
    lp.width = d.set.width();
    lp.tab = d.set.tab;
    lp.wrap = true;
    lp.linesPerPage = d.set.linesPerPage;
    lp.showPageLines = false;
    lay.build(d, lp);
}

static char32_t asciiBorder(char32_t c) {
    switch (c) {
        case 0x2500: case 0x2550: return U'-';
        case 0x2502: case 0x2551: return U'|';
        default: return (c >= 0x2500 && c < 0x2580) ? U'+' : c;
    }
}

void pageRuns(const Document& d, const Layout& lay, int page, std::vector<PrintRun>& out, bool asciiBorders) {
    out.clear();
    std::vector<RowCell> cells;
    int lastRow = -1;
    for (int li = 0; li < (int)lay.lines.size(); ++li) {
        const VLine& v = lay.lines[li];
        if (v.page != page || (v.kind != LK_TEXT && v.kind != LK_BORDER)) continue;
        int row = v.lineInPage - 1;
        lastRow = std::max(lastRow, row);
        lay.rowCells(d, li, cells);
        PrintRun cur;
        bool open = false;
        uint8_t curKey = 0;  // attributes of the open run, revision marks included
        for (int x = 0; x <= (int)cells.size(); ++x) {
            // comment anchors are not printed: the cell stays blank
            bool end = x == (int)cells.size() || cells[x].kind == RC_EMPTY || cells[x].kind == RC_COMMENT;
            uint8_t a = end ? 0 : cells[x].kind == RC_BORDER ? 0 : cells[x].a;
            if (open && (end || a != curKey)) {
                if (!cur.text.empty()) out.push_back(cur);
                open = false;
            }
            if (end) continue;
            if (!open) {
                // revisions print like WordPerfect's redline / strikeout: inserted text underlined,
                // deleted text struck through
                cur = PrintRun();
                cur.row = row;
                cur.col = x;
                cur.a = (uint8_t)((a & ~(A_INS | A_DEL)) | ((a & A_INS) ? A_UNDER : 0));
                cur.strike = (a & A_DEL) != 0;
                curKey = a;
                open = true;
            }
            char32_t c = cells[x].ch;
            if (cells[x].kind == RC_NOTE) {  // footnote number: a small raised run in its one cell
                if (!cur.text.empty()) out.push_back(cur);
                PrintRun sm = cur;
                sm.col = x;
                sm.text = isNoteGlyph(c) ? itou((int)(c - NOTE_GLYPH)) : std::u32string(1, c);
                sm.small = true;
                out.push_back(sm);
                cur.text.clear();
                cur.col = x + 1;
                continue;
            }
            if (cells[x].kind == RC_BORDER && asciiBorders) c = asciiBorder(c);
            cur.text += c;
        }
    }
    // header (and a page number at the top) above the body, footer (and a bottom page number)
    // below it, in the margins: rows < 0 and rows >= linesPerPage
    if (!(d.set.hfSkipFirst && page == 1)) {
        const DocSettings& st = d.set;
        const int W = std::max(20, st.width()), lpp = st.linesPerPage > 0 ? st.linesPerPage : 54;
        auto lineRuns = [&](const Para& P, int row) {
            std::vector<std::pair<char32_t, uint8_t>> chars;
            for (const Ch& c : P.t) {
                if (isField(c.c)) {
                    for (char32_t f : fieldText(st, c.c, page, lay.pages())) chars.push_back({f, (uint8_t)(c.a & A_FORMAT)});
                } else if (!isSpecialChar(c.c) && !(c.a & A_DEL))
                    chars.push_back({c.c == U'\t' ? U' ' : (char32_t)c.c, (uint8_t)(c.a & A_FORMAT)});
            }
            if ((int)chars.size() > W) chars.resize(W);
            int x0 = P.align == AL_CENTER ? (W - (int)chars.size()) / 2 : P.align == AL_RIGHT ? W - (int)chars.size() : 0;
            for (size_t k = 0; k < chars.size();) {
                PrintRun r;
                r.row = row;
                r.col = x0 + (int)k;
                r.a = chars[k].second;
                while (k < chars.size() && chars[k].second == r.a) r.text += chars[k++].first;
                out.push_back(r);
            }
        };
        int pos = st.pageNumPos;
        bool alt = pos == 4 || pos == 8;
        auto numLine = [&]() {
            Para P;
            int k = pos > 4 ? pos - 4 : pos;
            P.align = k == 2 ? AL_CENTER : k == 3 ? AL_RIGHT : k == 1 ? AL_LEFT : (alt && page % 2 == 0 ? AL_LEFT : AL_RIGHT);
            P.t.push_back(Ch{FIELD_PAGE, 0});
            return P;
        };
        std::vector<Para> top = st.header, bottom = st.footer;
        if (pos >= 1 && pos <= 4) top.insert(top.begin(), numLine());
        if (pos >= 5) bottom.push_back(numLine());
        if (top.size() > 4) top.resize(4);  // the top margin holds 6 lines; keep a blank one above the text
        if (bottom.size() > 4) bottom.resize(4);
        for (size_t k = 0; k < top.size(); ++k) lineRuns(top[k], -1 - (int)top.size() + (int)k);
        for (size_t k = 0; k < bottom.size(); ++k) lineRuns(bottom[k], lpp + 1 + (int)k);
    }
    // footnotes at the foot of the page
    if (page - 1 < (int)lay.pageNotes.size() && !lay.pageNotes[page - 1].empty()) {
        int W = std::max(20, d.set.width());
        std::vector<PrintRun> notes;
        PrintRun sep;
        sep.text.assign(20, asciiBorders ? U'_' : (char32_t)0x2500);
        notes.push_back(sep);
        size_t numW = 1;  // numbers right-aligned so the note texts line up
        for (int id : lay.pageNotes[page - 1]) numW = std::max(numW, itou(lay.noteNumber(id)).size());
        for (int id : lay.pageNotes[page - 1]) {
            auto it = d.notes.find(id);
            std::u32string num = itou(lay.noteNumber(id));
            std::u32string prefix = std::u32string(numW - num.size(), U' ') + num + U"  ";
            bool first = true;
            std::vector<Para> paras = it != d.notes.end() ? it->second : std::vector<Para>(1);
            for (const Para& P : paras) {
                // word-wrap the note text; runs keep their attributes
                std::vector<std::pair<char32_t, uint8_t>> chars;
                if (first)
                    for (char32_t c : prefix) chars.push_back({c, 0});
                for (const Ch& c : P.t) chars.push_back({isNoteRef(c.c) ? U'*' : c.c == U'\t' ? U' ' : (char32_t)c.c, (uint8_t)c.a});
                first = false;
                size_t s = 0;
                do {
                    size_t e = std::min(chars.size(), s + (size_t)W);
                    if (e < chars.size()) {
                        size_t sp = e;
                        while (sp > s && chars[sp - 1].first != U' ') --sp;
                        if (sp > s) e = sp;
                    }
                    PrintRun line;
                    std::vector<PrintRun> parts;
                    for (size_t k = s; k < e; ++k) {
                        if (parts.empty() || parts.back().a != chars[k].second) {
                            PrintRun r;
                            r.col = (int)(k - s);
                            r.a = chars[k].second;
                            parts.push_back(r);
                        }
                        parts.back().text += chars[k].first;
                    }
                    if (parts.empty()) parts.push_back(PrintRun());
                    for (auto& r : parts) r.row = -1;  // placed below
                    notes.insert(notes.end(), parts.begin(), parts.end());
                    notes.back().row = -2;  // marks the end of a printed line
                    s = e;
                } while (s < chars.size());
            }
        }
        // count lines and place them at the bottom of the page
        int nlines = 1;
        for (auto& r : notes)
            if (r.row == -2) ++nlines;
        int lpp = d.set.linesPerPage > 0 ? d.set.linesPerPage : lastRow + 2 + nlines;
        int row = std::max(lastRow + 1, lpp - nlines);
        for (auto& r : notes) {
            bool eol = r.row == -2 || &r == &notes.front();
            r.row = row;
            if (!r.text.empty()) out.push_back(r);
            if (eol) ++row;
        }
    }
}

bool exportPdf(const std::wstring& path, const Document& d, std::wstring& err) {
    Layout lay;
    printLayout(d, lay);
    int pages = lay.pages();
    const double cw = 7.2, lh = 12.0, x0 = d.set.marginL * 7.2, top = 792 - 72;
    std::vector<std::string> streams(pages);
    std::vector<PrintRun> runs;
    for (int pg = 1; pg <= pages; ++pg) {
        pageRuns(d, lay, pg, runs, true);
        std::string& s = streams[pg - 1];
        for (const PrintRun& r : runs) {
            double y = top - r.row * lh - 9.5;
            std::string txt;
            for (char32_t c : r.text) {
                int b = uniToCp1252(c);
                if (b < 0) b = '?';
                if (b == '(' || b == ')' || b == '\\') txt += '\\';
                txt += (char)b;
            }
            int font = 1 + ((r.a & A_BOLD) ? 1 : 0) + ((r.a & A_ITALIC) ? 2 : 0);
            char buf[160];
            if (r.small)  // a footnote number raised like a superscript; two digits at 6 pt fill one cell
                snprintf(buf, sizeof buf, "BT /F%d %d Tf %.2f %.2f Td (", font, r.text.size() > 1 ? 6 : 8,
                         x0 + r.col * cw + (r.text.size() > 1 ? 0 : 1.2), y + 4.5);
            else
                snprintf(buf, sizeof buf, "BT /F%d 12 Tf %.2f %.2f Td (", font, x0 + r.col * cw, y);
            s += buf;
            s += txt;
            s += ") Tj ET\n";
            if ((r.a & A_UNDER) && !r.small) {
                snprintf(buf, sizeof buf, "%.2f %.2f %.2f 0.6 re f\n", x0 + r.col * cw, y - 2.2, r.text.size() * cw);
                s += buf;
            }
            if (r.strike && !r.small) {
                snprintf(buf, sizeof buf, "%.2f %.2f %.2f 0.6 re f\n", x0 + r.col * cw, y + 3.2, r.text.size() * cw);
                s += buf;
            }
        }
    }
    // assemble
    std::string pdf = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> off;
    auto obj = [&](const std::string& body) {
        off.push_back(pdf.size());
        pdf += std::to_string(off.size()) + " 0 obj\n" + body + "\nendobj\n";
        return (int)off.size();
    };
    // 1 catalog, 2 pages (filled later via known numbering), 3-6 fonts
    obj("<< /Type /Catalog /Pages 2 0 R >>");
    size_t pagesSlot = pdf.size();
    obj("PAGES_PLACEHOLDER");
    const char* fnames[4] = {"Courier", "Courier-Bold", "Courier-Oblique", "Courier-BoldOblique"};
    for (int f = 0; f < 4; ++f)
        obj(std::string("<< /Type /Font /Subtype /Type1 /BaseFont /") + fnames[f] + " /Encoding /WinAnsiEncoding >>");
    std::vector<int> pageObjs;
    for (int p = 0; p < pages; ++p) {
        const std::string& raw = streams[p];
        mz_ulong clen = mz_compressBound((mz_ulong)raw.size());
        std::string comp(clen, '\0');
        if (mz_compress((unsigned char*)&comp[0], &clen, (const unsigned char*)raw.data(), (mz_ulong)raw.size()) != MZ_OK) {
            err = L"PDF compression failed";
            return false;
        }
        comp.resize(clen);
        int cs = obj("<< /Length " + std::to_string(comp.size()) + " /Filter /FlateDecode >>\nstream\n" + comp + "\nendstream");
        int po = obj("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 3 0 R /F2 4 0 R "
                     "/F3 5 0 R /F4 6 0 R >> >> /Contents " + std::to_string(cs) + " 0 R >>");
        pageObjs.push_back(po);
    }
    // rebuild the Pages object in place (it is object 2)
    std::string kids;
    for (int po : pageObjs) kids += std::to_string(po) + " 0 R ";
    std::string pagesBody = "<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pages) + " >>";
    std::string oldObj = "2 0 obj\nPAGES_PLACEHOLDER\nendobj\n";
    std::string newObj = "2 0 obj\n" + pagesBody + "\nendobj\n";
    pdf.replace(pagesSlot, oldObj.size(), newObj);
    long delta = (long)newObj.size() - (long)oldObj.size();
    for (size_t k = 2; k < off.size(); ++k) off[k] += delta;
    size_t xref = pdf.size();
    pdf += "xref\n0 " + std::to_string(off.size() + 1) + "\n0000000000 65535 f \n";
    for (size_t o : off) {
        char b[32];
        snprintf(b, sizeof b, "%010lu 00000 n \n", (unsigned long)o);
        pdf += b;
    }
    pdf += "trailer\n<< /Size " + std::to_string(off.size() + 1) + " /Root 1 0 R >>\nstartxref\n" +
           std::to_string(xref) + "\n%%EOF\n";
    if (!writeFileBytes(path, pdf)) {
        err = L"Can't write " + path;
        return false;
    }
    return true;
}

// ============================================================ dispatch
bool loadDocument(const std::wstring& path, Document& d, std::wstring& err, TextEnc enc) {
    std::string raw;
    if (!readFileBytes(path, raw)) {
        err = L"File not found -- " + path;
        return false;
    }
    std::wstring ext = extOf(path);
    FileFmt f = fmtFromExt(ext);
    bool word = isWordDoc(raw);
    if (raw.size() >= 4 && raw.compare(0, 4, "PK\x03\x04") == 0) f = FMT_DOCX;
    else if (raw.size() >= 5 && raw.compare(0, 5, "{\\rtf") == 0) f = FMT_RTF;
    else if (word) f = FMT_RTF;   // Word 97-2003: read here, saved as RTF
    else if (f != FMT_TXT) f = FMT_TXT;
    d.undoStack.clear();
    d.redoStack.clear();
    d.set = DocSettings{};
    bool ok = true;
    if (word) {
        std::vector<WordPara> wp;
        std::string e8;
        ok = loadWordDoc(raw, wp, e8);
        if (!ok) err = L"Can't read this Word file: " + utf8ToW(e8);
        else {
            d.paras.clear();
            for (const WordPara& w : wp) {
                Para p;
                p.align = w.align;
                p.pageBefore = w.pageBefore;
                for (const WordChar& c : w.text) p.t.push_back(Ch(c.c, c.attr));
                d.paras.push_back(std::move(p));
            }
            normalize(d.paras);
        }
    } else if (f == FMT_DOCX) ok = loadDocx(raw, d, err);
    else if (f == FMT_RTF) {
        std::vector<Para> v;
        ok = parseRtfImpl(raw, v, &d);
        d.paras = std::move(v);
        fixTables(d);
    } else ok = loadText(raw, d, enc);
    if (!ok) return false;
    if (f != FMT_TXT) {
        d.textEnc = ENC_UTF8;
        d.bom = false;
        d.eol = EOL_CRLF;
        d.finalNewline = true;
        d.mixedEol = false;
    }
    fileStamp(path, d.diskMtime, d.diskSize);
    d.journalAll();
    d.path = path;
    d.fmt = f;
    d.dirty = false;
    ++d.version;
    return true;
}

bool saveDocument(const std::wstring& path, FileFmt fmt, const Document& d, std::wstring& err, TextEnc enc) {
    std::string data;
    if (fmt == FMT_DOCX) {
        data = saveDocx(d, err);
        if (data.empty()) return false;
    } else if (fmt == FMT_RTF) {
        data = buildRtf(d);
    } else {
        data = saveText(d, enc);
    }
    if (!writeFileBytes(path, data)) {
        DWORD at = GetFileAttributesW(path.c_str());
        if (at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_READONLY)) err = L"The file is read-only: " + path;
        else err = L"Can't write " + path;
        return false;
    }
    return true;
}
