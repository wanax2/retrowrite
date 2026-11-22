// merge.cpp - mail merge engine (1.7): data sources and the merge itself (no UI; the overlay is
// shell/merge_ui.cpp)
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

// ============================================================ small helpers
namespace {

bool isSp(char32_t c) { return c == U' ' || c == U'\t' || c == 0xA0; }

std::u32string trim(const std::u32string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (isSp(s[a]) || s[a] == U'\r' || s[a] == U'\n' || s[a] == 0xFEFF)) ++a;
    while (b > a && (isSp(s[b - 1]) || s[b - 1] == U'\r' || s[b - 1] == U'\n')) --b;
    return s.substr(a, b - a);
}

char32_t lowerC(char32_t c) {
    if (c >= U'A' && c <= U'Z') return c + 32;
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 32;
    return c;
}
char32_t upperC(char32_t c) {
    if (c >= U'a' && c <= U'z') return c - 32;
    return c;
}
std::u32string lowerS(std::u32string s) {
    for (char32_t& c : s) c = lowerC(c);
    return s;
}
std::u32string upperS(std::u32string s) {
    for (char32_t& c : s) c = upperC(c);
    return s;
}
// field name as looked up: trimmed, lower case
std::u32string normName(const std::u32string& s) { return lowerS(trim(s)); }

bool allDigits(const std::u32string& s) {
    if (s.empty() || s.size() > 6) return false;
    for (char32_t c : s)
        if (c < U'0' || c > U'9') return false;
    return true;
}

std::vector<std::u32string> splitList(const std::u32string& s, char32_t sep) {
    std::vector<std::u32string> v;
    size_t a = 0;
    for (;;) {
        size_t b = s.find(sep, a);
        std::u32string part = trim(s.substr(a, b == std::u32string::npos ? std::u32string::npos : b - a));
        if (!part.empty()) v.push_back(part);
        if (b == std::u32string::npos) break;
        a = b + 1;
    }
    return v;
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

std::wstring resolveAgainst(const Document& main, const std::u32string& name) {
    std::wstring p = toW(unquote(name));
    if (p.empty() || isAbsPath(p) || main.path.empty()) return p;
    std::wstring d = dirOf(main.path);
    return d.empty() ? p : d + L"\\" + p;
}

std::u32string paraText(const Para& P) {
    std::u32string s;
    s.reserve(P.t.size());
    for (const Ch& c : P.t) s += (char32_t)c.c;
    return s;
}

std::u32string dateText() {
    static const char* months[] = {"January", "February", "March", "April", "May", "June", "July",
                                   "August", "September", "October", "November", "December"};
    time_t t = time(nullptr);
    struct tm* lt = localtime(&t);
    if (!lt) return U"";
    return U(months[lt->tm_mon]) + U" " + itou(lt->tm_mday) + U", " + itou(lt->tm_year + 1900);
}

}  // namespace

// ============================================================ MergeData
int MergeData::fieldIndex(const std::u32string& name) const {
    std::u32string n = normName(name);
    if (n.empty()) return -1;
    for (size_t i = 0; i < names.size(); ++i)
        if (normName(names[i]) == n) return (int)i;
    if (allDigits(n)) {
        int k = atoi(toUtf8(n).c_str());
        size_t width = names.size();
        for (const auto& r : rows) width = std::max(width, r.size());
        if (k >= 1 && (size_t)k <= width) return k - 1;
    }
    return -1;
}

std::u32string MergeData::value(int row, int field) const {
    if (row < 0 || row >= (int)rows.size() || field < 0 || field >= (int)rows[row].size()) return U"";
    return rows[row][field];
}

// ============================================================ text decoding
std::u32string decodeText(const std::string& b) {
    auto utf16 = [&](size_t start, bool be) {
        std::u32string o;
        for (size_t i = start; i + 1 < b.size(); i += 2) {
            unsigned u = be ? ((unsigned char)b[i] << 8 | (unsigned char)b[i + 1])
                            : ((unsigned char)b[i + 1] << 8 | (unsigned char)b[i]);
            if (u >= 0xD800 && u < 0xDC00 && i + 3 < b.size()) {
                unsigned v = be ? ((unsigned char)b[i + 2] << 8 | (unsigned char)b[i + 3])
                                : ((unsigned char)b[i + 3] << 8 | (unsigned char)b[i + 2]);
                if (v >= 0xDC00 && v < 0xE000) {
                    o += (char32_t)(0x10000 + ((u - 0xD800) << 10) + (v - 0xDC00));
                    i += 2;
                    continue;
                }
            }
            o += (char32_t)u;
        }
        return o;
    };
    if (b.size() >= 3 && (unsigned char)b[0] == 0xEF && (unsigned char)b[1] == 0xBB && (unsigned char)b[2] == 0xBF)
        return fromUtf8(b.substr(3));
    if (b.size() >= 2 && (unsigned char)b[0] == 0xFF && (unsigned char)b[1] == 0xFE) return utf16(2, false);
    if (b.size() >= 2 && (unsigned char)b[0] == 0xFE && (unsigned char)b[1] == 0xFF) return utf16(2, true);
    bool valid = true;
    std::u32string u = fromUtf8(b, &valid);
    if (valid) return u;
    return fromCodepage(b, 1252);
}

// ============================================================ CSV / delimited text
void parseDelimited(const std::u32string& text, MergeData& out, bool header, char32_t delim) {
    out.rows.clear();
    if (header) out.names.clear();
    std::u32string s = text;
    while (!s.empty() && (s.back() == 0x1A || s.back() == 0)) s.pop_back();
    if (!s.empty() && s[0] == 0xFEFF) s.erase(0, 1);
    if (!delim) {  // most frequent of , ; tab on the first line (outside quotes)
        int n[3] = {0, 0, 0};
        bool q = false;
        for (char32_t c : s) {
            if (c == U'"') q = !q;
            else if (!q && (c == U'\n' || c == U'\r')) break;
            else if (!q && c == U',') ++n[0];
            else if (!q && c == U';') ++n[1];
            else if (!q && c == U'\t') ++n[2];
        }
        delim = U',';
        if (n[1] > n[0] && n[1] >= n[2]) delim = U';';
        if (n[2] > n[0] && n[2] > n[1]) delim = U'\t';
    }
    std::vector<std::vector<std::u32string>> rows;
    std::vector<std::u32string> row;
    std::u32string f;
    bool quoted = false, wasQuoted = false;
    auto endField = [&]() {
        row.push_back(wasQuoted ? f : trim(f));
        f.clear();
        wasQuoted = false;
    };
    auto endRow = [&]() {
        endField();
        bool any = false;
        for (auto& x : row)
            if (!x.empty()) any = true;
        if (any) rows.push_back(std::move(row));
        row.clear();
    };
    for (size_t i = 0; i < s.size(); ++i) {
        char32_t c = s[i];
        if (quoted) {
            if (c == U'"') {
                if (i + 1 < s.size() && s[i + 1] == U'"') {
                    f += U'"';
                    ++i;
                } else quoted = false;
            } else if (c == U'\r') {
                if (i + 1 < s.size() && s[i + 1] == U'\n') ++i;
                f += U'\n';
            } else f += c;
            continue;
        }
        if (c == U'"' && trim(f).empty()) {
            f.clear();
            quoted = wasQuoted = true;
        } else if (c == delim) endField();
        else if (c == U'\r' || c == U'\n') {
            if (c == U'\r' && i + 1 < s.size() && s[i + 1] == U'\n') ++i;
            endRow();
        } else if (wasQuoted) {
            if (!isSp(c)) f += c;  // text after a closing quote: keep it (lenient)
        } else f += c;
    }
    if (!f.empty() || !row.empty() || wasQuoted) endRow();
    size_t start = 0;
    if (header && !rows.empty()) {
        out.names = rows[0];
        for (auto& n : out.names) n = trim(n);
        start = 1;
    }
    out.rows.assign(rows.begin() + start, rows.end());
    out.kind = MS_CSV;
}

// ============================================================ WordPerfect secondary merge file
static std::u32string wpNormalize(const std::u32string& t) {
    std::u32string s;
    s.reserve(t.size());
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] == U'^' && i + 1 < t.size() && (t[i + 1] == U'R' || t[i + 1] == U'E')) {
            s += t[i + 1] == U'R' ? (char32_t)0x12 : (char32_t)0x05;
            ++i;
        } else if (t.compare(i, 11, U"{END FIELD}") == 0) {
            s += (char32_t)0x12;
            i += 10;
        } else if (t.compare(i, 12, U"{END RECORD}") == 0) {
            s += (char32_t)0x05;
            i += 11;
        } else s += t[i];
    }
    return s;
}

bool isWPSecondary(const std::u32string& text) {
    std::u32string s = wpNormalize(text);
    return s.find((char32_t)0x12) != std::u32string::npos && s.find((char32_t)0x05) != std::u32string::npos;
}

void parseWPSecondary(const std::u32string& text, MergeData& out) {
    std::u32string s = wpNormalize(text);
    out.rows.clear();
    std::vector<std::u32string> names;
    size_t i = 0;
    {  // WP 5.1: {FIELD NAMES}name1~name2~~{END RECORD}
        size_t k = 0;
        while (k < s.size() && (isSp(s[k]) || s[k] == U'\r' || s[k] == U'\n')) ++k;
        if (s.compare(k, 13, U"{FIELD NAMES}") == 0) {
            size_t e = s.find(U"~~", k + 13);
            if (e != std::u32string::npos) {
                std::u32string list = s.substr(k + 13, e - k - 13);
                for (auto& n : splitList(list, U'~')) names.push_back(n);
                size_t r = s.find((char32_t)0x05, e);
                i = r == std::u32string::npos ? e + 2 : r + 1;
            }
        }
    }
    auto skipNl = [&](size_t& k) {
        if (k < s.size() && s[k] == U'\r') ++k;
        if (k < s.size() && s[k] == U'\n') ++k;
    };
    std::vector<std::u32string> rec;
    std::u32string f;
    size_t width = 0;
    auto trimNl = [](const std::u32string& x) {
        size_t a = 0, b = x.size();
        while (a < b && x[a] == U'\n') ++a;
        while (b > a && x[b - 1] == U'\n') --b;
        return x.substr(a, b - a);
    };
    for (; i < s.size(); ++i) {
        char32_t c = s[i];
        if (c == 0x12) {
            rec.push_back(trimNl(f));
            f.clear();
            ++i;
            skipNl(i);
            --i;
        } else if (c == 0x05) {
            if (!trim(f).empty()) rec.push_back(trim(f));
            f.clear();
            width = std::max(width, rec.size());
            out.rows.push_back(std::move(rec));
            rec.clear();
            ++i;
            while (i < s.size() && (s[i] == U'\r' || s[i] == U'\n' || s[i] == U'\f' || s[i] == 0x0C)) ++i;
            --i;
        } else if (c == U'\r') {
            if (i + 1 < s.size() && s[i + 1] == U'\n') ++i;
            f += U'\n';
        } else if (c == 0x1A || c == 0) {
        } else f += c;
    }
    if (!rec.empty() || !trim(f).empty()) {
        if (!trim(f).empty()) rec.push_back(trim(f));
        width = std::max(width, rec.size());
        out.rows.push_back(std::move(rec));
    }
    if (names.empty())
        for (size_t k = 0; k < width; ++k) names.push_back(itou((long long)k + 1));
    out.names = names;
    out.kind = MS_WP;
}

// ============================================================ XLSX
namespace {

std::string xmlUnescape(const std::string& s) {
    if (s.find('&') == std::string::npos) return s;
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            o += s[i];
            continue;
        }
        size_t e = s.find(';', i);
        if (e == std::string::npos || e - i > 10) {
            o += s[i];
            continue;
        }
        std::string ent = s.substr(i + 1, e - i - 1);
        unsigned long cp = 0;
        if (ent == "amp") cp = '&';
        else if (ent == "lt") cp = '<';
        else if (ent == "gt") cp = '>';
        else if (ent == "quot") cp = '"';
        else if (ent == "apos") cp = '\'';
        else if (!ent.empty() && ent[0] == '#')
            cp = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X') ? strtoul(ent.c_str() + 2, nullptr, 16)
                                                                     : strtoul(ent.c_str() + 1, nullptr, 10);
        if (!cp) {
            o += s[i];
            continue;
        }
        o += toUtf8(std::u32string(1, (char32_t)cp));
        i = e;
    }
    return o;
}

// a minimal pull scanner over XML tags
struct XTag {
    std::string name;   // without prefix ("x:c" -> "c")
    std::string attrs;
    bool end = false, selfClose = false;
    size_t after = 0;   // position after '>'
};

bool nextTag(const std::string& x, size_t& pos, XTag& t) {
    for (;;) {
        size_t lt = x.find('<', pos);
        if (lt == std::string::npos) return false;
        if (x.compare(lt, 4, "<!--") == 0) {
            size_t e = x.find("-->", lt);
            pos = e == std::string::npos ? x.size() : e + 3;
            continue;
        }
        if (x.compare(lt, 2, "<?") == 0 || x.compare(lt, 2, "<!") == 0) {
            size_t e = x.find('>', lt);
            pos = e == std::string::npos ? x.size() : e + 1;
            continue;
        }
        size_t gt = x.find('>', lt);
        if (gt == std::string::npos) return false;
        size_t a = lt + 1;
        t.end = x[a] == '/';
        if (t.end) ++a;
        size_t ne = a;
        while (ne < gt && !isspace((unsigned char)x[ne]) && x[ne] != '/') ++ne;
        t.name = x.substr(a, ne - a);
        size_t colon = t.name.find(':');
        if (colon != std::string::npos) t.name = t.name.substr(colon + 1);
        t.selfClose = x[gt - 1] == '/';
        t.attrs = x.substr(ne, gt - ne - (t.selfClose ? 1 : 0));
        t.after = gt + 1;
        pos = gt + 1;
        return true;
    }
}

std::string attr(const std::string& attrs, const char* name) {
    // matches name="..." or prefix:name="..."
    size_t n = strlen(name);
    for (size_t i = 0; i + n < attrs.size(); ++i) {
        if (attrs.compare(i, n, name) != 0) continue;
        if (i > 0 && !(isspace((unsigned char)attrs[i - 1]) || attrs[i - 1] == ':')) continue;
        size_t k = i + n;
        while (k < attrs.size() && isspace((unsigned char)attrs[k])) ++k;
        if (k >= attrs.size() || attrs[k] != '=') continue;
        ++k;
        while (k < attrs.size() && isspace((unsigned char)attrs[k])) ++k;
        if (k >= attrs.size() || (attrs[k] != '"' && attrs[k] != '\'')) continue;
        char q = attrs[k];
        size_t e = attrs.find(q, k + 1);
        if (e == std::string::npos) return "";
        return xmlUnescape(attrs.substr(k + 1, e - k - 1));
    }
    return "";
}

std::string zipFile(mz_zip_archive& z, const std::string& name) {
    size_t sz = 0;
    void* p = mz_zip_reader_extract_file_to_heap(&z, name.c_str(), &sz, 0);
    if (!p) return "";
    std::string s((const char*)p, sz);
    mz_free(p);
    return s;
}

bool isDateFormat(int id, const std::string& code) {
    if ((id >= 14 && id <= 22) || (id >= 45 && id <= 47)) return true;
    if (code.empty()) return false;
    std::string c;
    bool q = false;
    int br = 0;
    for (char ch : code) {  // drop quoted text, [colour]/[$-409] sections and escapes
        if (ch == '"') q = !q;
        else if (q) continue;
        else if (ch == '[') ++br;
        else if (ch == ']') br = std::max(0, br - 1);
        else if (!br) c += (char)tolower((unsigned char)ch);
    }
    return c.find('y') != std::string::npos || c.find('d') != std::string::npos ||
           (c.find('h') != std::string::npos && c.find('0') == std::string::npos);
}

std::u32string fmtNumber(double d) {
    if (std::fabs(d) < 1e15 && d == std::floor(d)) return itou((long long)d);
    char buf[64];
    snprintf(buf, sizeof buf, "%.15g", d);
    return U(buf);
}

std::u32string fmtDate(double serial, bool withTime, bool timeOnly) {
    long long days = (long long)std::floor(serial);
    double frac = serial - (double)days;
    // days since 1899-12-30 -> civil date (Howard Hinnant's algorithm, epoch 1970-01-01 = 25569)
    long long z = days - 25569 + 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = (long long)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned dd = doy - (153 * mp + 2) / 5 + 1;
    unsigned mm = mp < 10 ? mp + 3 : mp - 9;
    if (mm <= 2) ++y;
    char buf[64];
    int secs = (int)std::lround(frac * 86400.0);
    if (secs >= 86400) secs = 86399;
    if (timeOnly) snprintf(buf, sizeof buf, "%d:%02d", secs / 3600, secs / 60 % 60);
    else if (withTime && secs) snprintf(buf, sizeof buf, "%u/%u/%lld %d:%02d", mm, dd, y, secs / 3600, secs / 60 % 60);
    else snprintf(buf, sizeof buf, "%u/%u/%lld", mm, dd, y);
    return U(buf);
}

}  // namespace

bool parseXlsx(const std::string& bytes, MergeData& out, std::wstring& err, bool header) {
    mz_zip_archive z;
    memset(&z, 0, sizeof z);
    if (!mz_zip_reader_init_mem(&z, bytes.data(), bytes.size(), 0)) {
        err = L"Not a valid XLSX (zip) file";
        return false;
    }
    std::string wb = zipFile(z, "xl/workbook.xml");
    std::string rels = zipFile(z, "xl/_rels/workbook.xml.rels");
    std::string sst = zipFile(z, "xl/sharedStrings.xml");
    std::string sty = zipFile(z, "xl/styles.xml");
    // first worksheet
    std::string sheetPath;
    {
        size_t pos = 0;
        XTag t;
        std::string rid;
        while (nextTag(wb, pos, t))
            if (!t.end && t.name == "sheet") {
                rid = attr(t.attrs, "id");
                break;
            }
        pos = 0;
        while (!rid.empty() && nextTag(rels, pos, t))
            if (!t.end && t.name == "Relationship" && attr(t.attrs, "Id") == rid) {
                std::string target = attr(t.attrs, "Target");
                if (!target.empty() && target[0] == '/') sheetPath = target.substr(1);
                else sheetPath = "xl/" + target;
                break;
            }
    }
    std::string sheet = sheetPath.empty() ? "" : zipFile(z, sheetPath);
    if (sheet.empty()) sheet = zipFile(z, "xl/worksheets/sheet1.xml");
    mz_zip_reader_end(&z);
    if (sheet.empty()) {
        err = L"The workbook has no worksheet";
        return false;
    }
    // shared strings
    std::vector<std::u32string> strings;
    {
        size_t pos = 0;
        XTag t;
        std::string cur;
        int phon = 0;
        bool inSi = false;
        while (nextTag(sst, pos, t)) {
            if (t.name == "si") {
                if (!t.end && !t.selfClose) {
                    inSi = true;
                    cur.clear();
                } else {
                    if (t.selfClose) cur.clear();
                    strings.push_back(fromUtf8(xmlUnescape(cur)));
                    inSi = false;
                }
            } else if (t.name == "rPh") {
                if (!t.selfClose) phon += t.end ? -1 : 1;
            } else if (t.name == "t" && !t.end && !t.selfClose && inSi && phon == 0) {
                size_t e = sst.find("</", t.after);
                if (e == std::string::npos) break;
                cur += sst.substr(t.after, e - t.after);
                pos = e;
            }
        }
    }
    // number formats of the cell styles
    std::vector<int> xfFmt;
    std::map<int, std::string> fmtCode;
    {
        size_t pos = 0;
        XTag t;
        bool inXfs = false;
        while (nextTag(sty, pos, t)) {
            if (t.name == "numFmt" && !t.end) fmtCode[atoi(attr(t.attrs, "numFmtId").c_str())] = attr(t.attrs, "formatCode");
            else if (t.name == "cellXfs") inXfs = !t.end && !t.selfClose;
            else if (t.name == "xf" && !t.end && inXfs) xfFmt.push_back(atoi(attr(t.attrs, "numFmtId").c_str()));
        }
    }
    // cells
    std::vector<std::vector<std::u32string>> rows;
    {
        size_t pos = 0;
        XTag t;
        std::vector<std::u32string> row;
        bool inRow = false;
        int col = 0;
        std::string ctype, cval, istr;
        int cstyle = 0, ccol = 0;
        bool inCell = false, inIs = false;
        auto putCell = [&]() {
            std::u32string v;
            if (ctype == "s") {
                int k = atoi(cval.c_str());
                if (k >= 0 && k < (int)strings.size()) v = strings[k];
            } else if (ctype == "inlineStr") v = fromUtf8(xmlUnescape(istr));
            else if (ctype == "b") v = cval == "1" ? U"TRUE" : U"FALSE";
            else if (ctype == "str" || ctype == "e") v = fromUtf8(xmlUnescape(cval));
            else if (!cval.empty()) {
                double d = strtod(cval.c_str(), nullptr);
                int fid = cstyle >= 0 && cstyle < (int)xfFmt.size() ? xfFmt[cstyle] : 0;
                std::string code = fmtCode.count(fid) ? fmtCode[fid] : "";
                if (isDateFormat(fid, code)) {
                    bool timeOnly = (fid >= 18 && fid <= 21) || (fid >= 45 && fid <= 47);
                    std::string lc;
                    for (char ch : code) lc += (char)tolower((unsigned char)ch);
                    if (!code.empty() && lc.find('y') == std::string::npos && lc.find('d') == std::string::npos) timeOnly = true;
                    v = fmtDate(d, fid == 22 || lc.find('h') != std::string::npos, timeOnly);
                } else if (fid == 9 || fid == 10 || code.find('%') != std::string::npos) {
                    double p = d * 100.0;
                    if (fid == 9) p = std::round(p);
                    v = fmtNumber(std::round(p * 1e9) / 1e9) + U"%";
                } else v = fmtNumber(d);
            }
            if (ccol >= (int)row.size()) row.resize(ccol + 1);
            row[ccol] = v;
        };
        while (nextTag(sheet, pos, t)) {
            if (t.name == "row") {
                if (!t.end) {
                    row.clear();
                    col = 0;
                    inRow = true;
                    int r = atoi(attr(t.attrs, "r").c_str());
                    (void)r;
                }
                if (t.end || t.selfClose) {
                    if (inRow) rows.push_back(row);
                    inRow = false;
                }
            } else if (t.name == "c" && inRow) {
                if (!t.end) {
                    ctype = attr(t.attrs, "t");
                    cstyle = atoi(attr(t.attrs, "s").c_str());
                    std::string ref = attr(t.attrs, "r");
                    if (!ref.empty() && isalpha((unsigned char)ref[0])) {
                        int c = 0;
                        for (char ch : ref) {
                            if (!isalpha((unsigned char)ch)) break;
                            c = c * 26 + (toupper((unsigned char)ch) - 'A' + 1);
                        }
                        ccol = c - 1;
                    } else ccol = col;
                    col = ccol + 1;
                    cval.clear();
                    istr.clear();
                    inCell = !t.selfClose;
                }
                if (t.end && inCell) {
                    putCell();
                    inCell = false;
                }
            } else if (t.name == "v" && !t.end && !t.selfClose && inCell) {
                size_t e = sheet.find("</", t.after);
                if (e == std::string::npos) break;
                cval = sheet.substr(t.after, e - t.after);
                pos = e;
            } else if (t.name == "is") {
                inIs = !t.end && !t.selfClose;
            } else if (t.name == "t" && !t.end && !t.selfClose && inIs) {
                size_t e = sheet.find("</", t.after);
                if (e == std::string::npos) break;
                istr += sheet.substr(t.after, e - t.after);
                pos = e;
            }
        }
    }
    // drop empty rows
    std::vector<std::vector<std::u32string>> keep;
    for (auto& r : rows) {
        bool any = false;
        for (auto& v : r)
            if (!trim(v).empty()) any = true;
        if (any) keep.push_back(std::move(r));
    }
    out.rows.clear();
    size_t start = 0;
    if (header) {
        out.names.clear();
        if (!keep.empty()) {
            out.names = keep[0];
            for (auto& n : out.names) n = trim(n);
            while (!out.names.empty() && out.names.back().empty()) out.names.pop_back();
            start = 1;
        }
    }
    out.rows.assign(keep.begin() + std::min(start, keep.size()), keep.end());
    out.kind = MS_XLSX;
    return true;
}

// ============================================================ loading a data file
static void tableToData(const Document& d, MergeData& out, bool header) {
    int tbl = 0;
    for (const Para& P : d.paras)
        if (P.table) {
            tbl = P.table;
            break;
        }
    std::map<int, std::map<int, std::u32string>> cells;
    std::map<int, std::map<int, bool>> seen;
    for (const Para& P : d.paras) {
        if (P.table != tbl) continue;
        std::u32string& c = cells[P.row][P.col];
        if (seen[P.row][P.col]) c += U'\n';
        seen[P.row][P.col] = true;
        for (const Ch& ch : P.t)
            if (!isSpecialChar(ch.c)) c += (char32_t)ch.c;
    }
    std::vector<std::vector<std::u32string>> rows;
    for (auto& r : cells) {
        std::vector<std::u32string> row;
        for (auto& c : r.second) {
            if ((int)row.size() <= c.first) row.resize(c.first + 1);
            row[c.first] = trim(c.second);
        }
        bool any = false;
        for (auto& v : row)
            if (!v.empty()) any = true;
        if (any) rows.push_back(row);
    }
    out.rows.clear();
    size_t start = 0;
    if (header) {
        out.names.clear();
        if (!rows.empty()) out.names = rows[0];
        start = 1;
    }
    out.rows.assign(rows.begin() + std::min(start, rows.size()), rows.end());
    out.kind = MS_DOC;
}

bool loadMergeData(const std::wstring& path0, MergeData& out, std::wstring& err, const std::vector<std::u32string>& hint) {
    out = MergeData();
    std::wstring path = path0;
    if (path.empty()) {
        err = L"No data file given";
        return false;
    }
    if (!fileThere(path) && extOf(path).empty()) {
        for (const wchar_t* e : {L".csv", L".txt", L".dat", L".xlsx", L".sf", L".docx"})
            if (fileThere(path + e)) {
                path += e;
                break;
            }
    }
    if (!fileThere(path)) {
        err = L"Data file not found: " + path;
        return false;
    }
    std::wstring ext = extOf(path);
    bool header = hint.empty();
    if (ext == L".xlsx" || ext == L".xlsm") {
        std::string raw;
        if (!readFileBytes(path, raw)) {
            err = L"Cannot read " + path;
            return false;
        }
        if (!parseXlsx(raw, out, err, header)) return false;
    } else if (ext == L".docx" || ext == L".docm" || ext == L".rtf") {
        Document d;
        if (!loadDocument(path, d, err)) return false;
        bool hasTable = false;
        for (const Para& P : d.paras)
            if (P.table) hasTable = true;
        if (hasTable) tableToData(d, out, header);
        else {
            std::u32string text = Document::fragText(d.paras, U"\n");
            if (isWPSecondary(text)) parseWPSecondary(text, out);
            else parseDelimited(text, out, header);
            out.kind = MS_DOC;
        }
    } else {
        std::string raw;
        if (!readFileBytes(path, raw)) {
            err = L"Cannot read " + path;
            return false;
        }
        if (raw.size() >= 4 && raw.compare(0, 4, "\xFFWPC") == 0) {
            err = L"WordPerfect 5.x binary files are not supported; save the secondary file as text";
            return false;
        }
        if (raw.size() >= 2 && raw[0] == 'P' && raw[1] == 'K') {  // a zip with another extension
            if (!parseXlsx(raw, out, err, header)) return false;
        } else {
            std::u32string text = decodeText(raw);
            if (isWPSecondary(text)) parseWPSecondary(text, out);
            else parseDelimited(text, out, header);
        }
    }
    if (!hint.empty()) out.names = hint;
    if (out.rows.empty() && out.names.empty()) {
        err = L"The data file has no records";
        return false;
    }
    return true;
}

// ============================================================ main document parsing
namespace {

enum TokK { K_CH, K_FIELD, K_IF, K_ELSE, K_ENDIF, K_NEXT, K_SET, K_NOP, K_DATE, K_QUIT, K_CONT, K_PAGEOFF };

struct Cond {
    std::u32string lhs, rhs;
    int op = 0;        // 0 "is not blank", 1 =, 2 <>, 3 <, 4 >, 5 <=, 6 >=
    bool neg = false;  // {IF BLANK}
};

struct Tok {
    TokK k = K_CH;
    Ch ch;
    std::u32string name, value;  // field / SET
    bool omit = false;           // /O or ?: leave the line out when it ends up empty
    bool word = false;           // a Word 5 «field» (empty-line suppression)
    std::vector<Ch> raw;         // as written (unknown fields are output like this)
    Cond cond;
};

struct SrcPara {
    std::vector<Tok> toks;
    bool stmtOnly = false;  // nothing but statements: produces no line
};

Cond parseCond(std::u32string s) {
    Cond c;
    s = trim(s);
    std::u32string up = upperS(s);
    if (up.size() > 5 && up.compare(up.size() - 5, 5, U" THEN") == 0) s = trim(s.substr(0, s.size() - 5));
    bool q = false;
    for (size_t i = 0; i < s.size(); ++i) {
        char32_t ch = s[i];
        if (ch == U'"' || ch == 0x201C || ch == 0x201D) q = !q;
        if (q) continue;
        int op = 0, len = 1;
        if (ch == U'<' && i + 1 < s.size() && s[i + 1] == U'>') op = 2, len = 2;
        else if (ch == U'!' && i + 1 < s.size() && s[i + 1] == U'=') op = 2, len = 2;
        else if (ch == U'<' && i + 1 < s.size() && s[i + 1] == U'=') op = 5, len = 2;
        else if (ch == U'>' && i + 1 < s.size() && s[i + 1] == U'=') op = 6, len = 2;
        else if (ch == U'=') op = 1;
        else if (ch == U'<') op = 3;
        else if (ch == U'>') op = 4;
        if (!op) continue;
        c.op = op;
        c.lhs = trim(s.substr(0, i));
        c.rhs = trim(s.substr(i + len));
        return c;
    }
    c.lhs = s;
    return c;
}

bool nameChar(char32_t c) {
    return (c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') || (c >= U'0' && c <= U'9') || c == U'_' || c == U'-' ||
           (c >= 0xC0 && c < 0x250 && c != 0xD7 && c != 0xF7);
}

std::vector<Ch> sub(const std::vector<Ch>& t, size_t a, size_t b) {
    return std::vector<Ch>(t.begin() + a, t.begin() + std::min(b, t.size()));
}
std::u32string subS(const std::vector<Ch>& t, size_t a, size_t b) {
    std::u32string s;
    for (size_t i = a; i < b && i < t.size(); ++i) s += (char32_t)t[i].c;
    return s;
}

// Word 5 «...»: a statement or a field
Tok wordInner(const std::u32string& inner0, std::vector<Ch> raw) {
    Tok k;
    k.raw = std::move(raw);
    std::u32string inner = trim(inner0);
    size_t sp = 0;
    while (sp < inner.size() && !isSp(inner[sp]) && inner[sp] != U'=') ++sp;
    std::u32string kw = upperS(inner.substr(0, sp)), rest = trim(inner.substr(sp));
    if (kw == U"DATA" && !rest.empty()) k.k = K_NOP;
    else if (kw == U"IF" && !rest.empty()) {
        k.k = K_IF;
        k.cond = parseCond(rest);
    } else if (kw == U"ELSE" && rest.empty()) k.k = K_ELSE;
    else if ((kw == U"ENDIF" && rest.empty()) || (kw == U"END" && upperS(rest) == U"IF")) k.k = K_ENDIF;
    else if (kw == U"NEXT" && rest.empty()) k.k = K_NEXT;
    else if (kw == U"ASK" && !rest.empty()) k.k = K_NOP;
    else if (kw == U"SET" && !rest.empty()) {
        size_t eq = rest.find(U'=');
        std::u32string v = eq == std::u32string::npos ? U"" : trim(rest.substr(eq + 1));
        if (eq == std::u32string::npos || v == U"?" || v.empty()) k.k = K_NOP;
        else {
            k.k = K_SET;
            k.name = trim(rest.substr(0, eq));
            k.value = unquote(v);
        }
    } else {
        k.k = K_FIELD;
        k.name = inner;
        k.word = true;
    }
    return k;
}

// WordPerfect control code at t[i] ("^X" or the control character): its letter and length
char32_t wpCode(const std::vector<Ch>& t, size_t i, size_t& len) {
    char32_t c = t[i].c;
    if (c == U'^' && i + 1 < t.size()) {
        char32_t l = t[i + 1].c;
        if (std::u32string(U"FNDPQECUTO").find(l) != std::u32string::npos) {
            len = 2;
            return l;
        }
        return 0;
    }
    if (c == 3 || c == 4 || c == 5 || c == 6 || c == 14 || c == 15 || c == 16 || c == 17 || c == 20 || c == 21) {
        len = 1;
        return U'A' - 1 + c;
    }
    return 0;
}

size_t findWpCode(const std::vector<Ch>& t, size_t from, char32_t letter, size_t& len) {
    for (size_t j = from; j < t.size(); ++j) {
        size_t l = 0;
        if (wpCode(t, j, l) == letter) {
            len = l;
            return j;
        }
    }
    return std::string::npos;
}

void parsePara(const std::vector<Ch>& t, SrcPara& sp) {
    sp.toks.clear();
    auto add = [&](Tok k) { sp.toks.push_back(std::move(k)); };
    // WordStar dot commands
    if (t.size() >= 3 && t[0].c == U'.' && nameChar(t[1].c) && nameChar(t[2].c) &&
        (t.size() == 3 || !nameChar(t[3].c))) {
        std::u32string cmd = upperS(subS(t, 1, 3)), rest = trim(subS(t, 3, t.size()));
        Tok k;
        k.raw = t;
        bool known = true;
        if (cmd == U"DF" || cmd == U"RV" || cmd == U"AV" || cmd == U"DM" || cmd == U"CS") k.k = K_NOP;
        else if (cmd == U"SV") {
            size_t c = rest.find(U',');
            if (c == std::u32string::npos) c = rest.find(U'=');
            if (c == std::u32string::npos) k.k = K_NOP;
            else {
                k.k = K_SET;
                k.name = trim(rest.substr(0, c));
                k.value = unquote(rest.substr(c + 1));
            }
        } else if (cmd == U"IF") {
            k.k = K_IF;
            k.cond = parseCond(rest);
        } else if (cmd == U"EL") k.k = K_ELSE;
        else if (cmd == U"EF") k.k = K_ENDIF;
        else known = false;
        if (known) {
            add(k);
            sp.stmtOnly = true;
            return;
        }
    }
    for (size_t i = 0; i < t.size();) {
        char32_t c = t[i].c;
        // Word 5 «...» and <<...>>
        if (c == 0xAB || (c == U'<' && i + 1 < t.size() && t[i + 1].c == U'<')) {
            bool chev = c == 0xAB;
            size_t j = i + (chev ? 1 : 2), e = std::string::npos;
            for (size_t m = j; m < t.size(); ++m) {
                char32_t d = t[m].c;
                if (chev && d == 0xBB) { e = m; break; }
                if (!chev && d == U'>' && m + 1 < t.size() && t[m + 1].c == U'>') { e = m; break; }
                if (d == 0xAB || (!chev && d == U'<' && m + 1 < t.size() && t[m + 1].c == U'<') || isSpecialChar(d)) break;
            }
            if (e != std::string::npos && !trim(subS(t, j, e)).empty()) {
                size_t end = e + (chev ? 1 : 2);
                add(wordInner(subS(t, j, e), sub(t, i, end)));
                i = end;
                continue;
            }
        }
        // WordStar &name& / &name/O&
        if (c == U'&') {
            size_t j = i + 1;
            while (j < t.size() && nameChar(t[j].c)) ++j;
            bool omit = false;
            size_t e = j;
            if (j + 1 < t.size() && t[j].c == U'/' && (t[j + 1].c == U'O' || t[j + 1].c == U'o')) {
                omit = true;
                e = j + 2;
            }
            if (j > i + 1 && e < t.size() && t[e].c == U'&') {
                Tok k;
                k.k = K_FIELD;
                k.name = subS(t, i + 1, j);
                k.omit = omit;
                k.raw = sub(t, i, e + 1);
                add(k);
                i = e + 1;
                continue;
            }
        }
        // WordPerfect 5.1 {...} codes in text form
        if (c == U'{') {
            size_t e = i + 1;
            while (e < t.size() && t[e].c != U'}' && e - i < 20) ++e;
            if (e < t.size() && t[e].c == U'}') {
                std::u32string kw = upperS(subS(t, i + 1, e));
                Tok k;
                bool ok = true;
                size_t end = e + 1;
                auto tilde = [&](std::u32string& arg) {
                    size_t m = end;
                    while (m < t.size() && t[m].c != U'~') ++m;
                    if (m >= t.size()) return false;
                    arg = subS(t, end, m);
                    end = m + 1;
                    return true;
                };
                if (kw == U"FIELD") {
                    std::u32string a;
                    if ((ok = tilde(a) && !trim(a).empty())) {
                        k.k = K_FIELD;
                        if (a.back() == U'?') {
                            k.omit = true;
                            a.pop_back();
                        }
                        k.name = trim(a);
                    }
                } else if (kw == U"NEXT RECORD") k.k = K_NEXT;
                else if (kw == U"QUIT" || kw == U"STOP") k.k = K_QUIT;
                else if (kw == U"PAGE OFF") k.k = K_PAGEOFF;
                else if (kw == U"DATE") k.k = K_DATE;
                else if (kw == U"ELSE") k.k = K_ELSE;
                else if (kw == U"END IF") k.k = K_ENDIF;
                else if (kw == U"END FIELD" || kw == U"END RECORD") k.k = K_NOP;
                else if (kw == U"IF BLANK" || kw == U"IF NOT BLANK") {
                    std::u32string a;
                    if ((ok = tilde(a))) {
                        k.k = K_IF;
                        k.cond.lhs = trim(a);
                        k.cond.neg = kw == U"IF BLANK";
                    }
                } else if (kw == U"COMMENT") {
                    std::u32string a;
                    ok = tilde(a);
                    k.k = K_NOP;
                } else ok = false;
                if (ok) {
                    k.raw = sub(t, i, end);
                    add(k);
                    i = end;
                    continue;
                }
            }
        }
        // WordPerfect 4.2 ^codes
        size_t len = 0;
        if (char32_t L = wpCode(t, i, len)) {
            Tok k;
            size_t end = i + len;
            bool ok = true;
            switch (L) {
                case U'F': {
                    size_t j = end;
                    while (j < t.size() && nameChar(t[j].c)) ++j;
                    bool omit = j < t.size() && t[j].c == U'?';
                    size_t e = j + (omit ? 1 : 0);
                    if (j > end && e < t.size() && t[e].c == U'^') {
                        k.k = K_FIELD;
                        k.name = subS(t, end, j);
                        k.omit = omit;
                        end = e + 1;
                    } else ok = false;
                    break;
                }
                case U'N': k.k = K_NEXT; break;
                case U'D': k.k = K_DATE; break;
                case U'Q': k.k = K_QUIT; break;
                case U'E': case U'C': case U'U': case U'T': k.k = K_NOP; break;
                case U'P': case U'O': {
                    size_t l2 = 0, j = findWpCode(t, end, L, l2);
                    k.k = L == U'P' ? K_CONT : K_NOP;
                    if (j != std::string::npos) end = j + l2;
                    else if (L == U'P') k.k = K_NOP;
                    break;
                }
                default: ok = false;
            }
            if (ok) {
                k.raw = sub(t, i, end);
                add(k);
                i = end;
                continue;
            }
        }
        Tok k;
        k.ch = t[i];
        add(k);
        ++i;
    }
    bool stmt = false, other = false;
    for (const Tok& k : sp.toks) {
        if (k.k == K_CH) {
            if (!isSp(k.ch.c)) other = true;
        } else if (k.k == K_FIELD || k.k == K_DATE) other = true;
        else stmt = true;
    }
    sp.stmtOnly = stmt && !other;
}

struct Parsed {
    std::vector<SrcPara> src;
    std::vector<char> supp;  // the break after paragraph i is never output
};

void parseAll(const std::vector<Para>& paras, Parsed& p) {
    int n = (int)paras.size();
    p.src.assign(n, SrcPara());
    p.supp.assign(n, 0);
    for (int i = 0; i < n; ++i) parsePara(paras[i].t, p.src[i]);
    auto dropLine = [&](int i) { return p.src[i].stmtOnly && !paras[i].table; };
    for (int i = 0; i + 1 < n; ++i)
        if (dropLine(i)) p.supp[i] = 1;
    int k = n - 1;
    while (k >= 0 && dropLine(k)) --k;
    if (k >= 0 && k < n - 1) p.supp[k] = 1;  // trailing statement lines: drop the break before them
    for (int i = 0; i + 1 < n; ++i)
        if (!paras[i].sameRegion(paras[i + 1])) p.supp[i] = 0;
}

// ---------------------------------------------------------------- running
struct Ctx {
    const MergeData* data = nullptr;
    std::map<std::u32string, int> idx;  // normalised name -> column
    int width = 0;                      // widest record
    int rec = 0, last = 0;
    bool exhausted = false;
    std::map<std::u32string, std::u32string> vars;
    std::vector<std::u32string>* unknown = nullptr;

    void init(const MergeData& d) {
        data = &d;
        for (size_t i = 0; i < d.names.size(); ++i) {
            std::u32string n = normName(d.names[i]);
            if (!n.empty() && !idx.count(n)) idx[n] = (int)i;
        }
        width = (int)d.names.size();
        for (auto& r : d.rows) width = std::max(width, (int)r.size());
    }
    bool lookup(const std::u32string& name, std::u32string& v) {
        std::u32string n = normName(name);
        auto vi = vars.find(n);
        if (vi != vars.end()) {
            v = vi->second;
            return true;
        }
        int col = -1;
        auto it = idx.find(n);
        if (it != idx.end()) col = it->second;
        else if (allDigits(n)) {
            int k = atoi(toUtf8(n).c_str());
            if (k >= 1 && k <= width) col = k - 1;
        }
        if (col < 0) {
            if (unknown) {
                std::u32string t = trim(name);
                bool have = false;
                for (auto& u : *unknown)
                    if (normName(u) == n) have = true;
                if (!have) unknown->push_back(t);
            }
            v.clear();
            return false;
        }
        v = exhausted ? U"" : data->value(rec, col);
        return true;
    }
    std::u32string side(const std::u32string& s0, bool lhs) {
        std::u32string s = trim(s0);
        bool quoted = s.size() >= 2 && ((s.front() == U'"' && s.back() == U'"') || (s.front() == 0x201C && s.back() == 0x201D) ||
                                        (s.front() == U'\'' && s.back() == U'\''));
        if (quoted) s = s.substr(1, s.size() - 2);
        // &name& references inside (WordStar)
        std::u32string o;
        bool any = false;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == U'&') {
                size_t j = i + 1;
                while (j < s.size() && nameChar(s[j])) ++j;
                size_t e = j;
                if (j + 1 < s.size() && s[j] == U'/' && (s[j + 1] == U'O' || s[j + 1] == U'o')) e = j + 2;
                if (j > i + 1 && e < s.size() && s[e] == U'&') {
                    std::u32string v;
                    lookup(s.substr(i + 1, j - i - 1), v);
                    o += v;
                    i = e;
                    any = true;
                    continue;
                }
            }
            o += s[i];
        }
        if (any || quoted || !lhs) return o;
        std::u32string v;
        lookup(s, v);
        return v;
    }
    bool eval(const Cond& c) {
        std::u32string l = trim(side(c.lhs, true));
        if (c.op == 0) return l.empty() == c.neg;
        std::u32string r = trim(side(c.rhs, false));
        auto num = [](const std::u32string& s, double& d) {
            if (s.empty()) return false;
            std::string a = toUtf8(s);
            std::string b;
            for (char ch : a)
                if (ch != ',' && ch != '$') b += ch;
            char* end = nullptr;
            d = strtod(b.c_str(), &end);
            return end && *end == 0 && !b.empty();
        };
        double a = 0, b = 0;
        int cmp;
        if (num(l, a) && num(r, b)) cmp = a < b ? -1 : a > b ? 1 : 0;
        else {
            std::u32string x = lowerS(l), y = lowerS(r);
            cmp = x < y ? -1 : x > y ? 1 : 0;
        }
        switch (c.op) {
            case 1: return cmp == 0;
            case 2: return cmp != 0;
            case 3: return cmp < 0;
            case 4: return cmp > 0;
            case 5: return cmp <= 0;
            case 6: return cmp >= 0;
        }
        return false;
    }
};

struct RunFlags {
    bool quit = false, cont = false, pageOff = false;
};

bool blankChar(const Ch& c) { return isSp(c.c); }

// one pass over the parsed paragraphs with the current record(s)
std::vector<Para> runOnce(const std::vector<Para>& paras, const Parsed& P, Ctx& cx, RunFlags& fl) {
    std::vector<Para> out;
    int n = (int)paras.size();
    if (!n) return out;
    bool fresh = true;
    int freshSrc = 0;
    int wordFields = 0, nonEmpty = 0;
    bool omitEmpty = false;
    auto propsFrom = [&](Para& dst, int j) {
        std::vector<Ch> keep = std::move(dst.t);
        dst = paras[j];
        dst.t = std::move(keep);
    };
    auto resetLine = [&]() {
        wordFields = nonEmpty = 0;
        omitEmpty = false;
    };
    auto openPara = [&](int j) {
        out.push_back(paras[j]);
        out.back().t.clear();
        fresh = true;
        freshSrc = j;
        resetLine();
    };
    auto put = [&](Ch c, int j) {
        if (fresh && out.back().t.empty() && j != freshSrc) propsFrom(out.back(), j);
        fresh = false;
        out.back().t.push_back(c);
    };
    auto lineBlank = [&]() {
        for (const Ch& c : out.back().t)
            if (!blankChar(c)) return false;
        return true;
    };
    auto shouldOmit = [&]() {
        if (out.back().table) return false;
        return lineBlank() && (omitEmpty || (wordFields > 0 && nonEmpty == 0));
    };
    openPara(0);
    struct Lvl {
        bool cond, parent, inElse;
    };
    std::vector<Lvl> st;
    auto active = [&]() { return st.empty() || (st.back().parent && (st.back().inElse ? !st.back().cond : st.back().cond)); };
    bool stop = false;
    for (int i = 0; i < n && !stop; ++i) {
        for (const Tok& k : P.src[i].toks) {
            if (k.k == K_IF) {
                bool par = active();
                st.push_back({par ? cx.eval(k.cond) : false, par, false});
                continue;
            }
            if (k.k == K_ELSE) {
                if (!st.empty()) st.back().inElse = true;
                continue;
            }
            if (k.k == K_ENDIF) {
                if (!st.empty()) st.pop_back();
                continue;
            }
            if (!active()) continue;
            switch (k.k) {
                case K_CH: put(k.ch, i); break;
                case K_FIELD: {
                    std::u32string v;
                    if (!cx.lookup(k.name, v)) {
                        for (const Ch& c : k.raw) put(c, i);
                        nonEmpty++;
                        break;
                    }
                    if (k.word) ++wordFields;
                    if (!trim(v).empty()) ++nonEmpty;
                    else if (k.omit) omitEmpty = true;
                    uint8_t a = k.raw.empty() ? 0 : (uint8_t)k.raw[0].a;
                    for (size_t m = 0; m < v.size(); ++m) {
                        char32_t c = v[m];
                        if (c == U'\r' || c == U'\n') {
                            if (c == U'\r' && m + 1 < v.size() && v[m + 1] == U'\n') ++m;
                            if (fresh && out.back().t.empty() && i != freshSrc) propsFrom(out.back(), i);
                            fresh = false;
                            Para np = out.back();
                            np.t.clear();
                            np.pageBefore = false;
                            out.push_back(np);
                            continue;
                        }
                        put(Ch(c, a), i);
                    }
                    break;
                }
                case K_DATE: {
                    uint8_t a = k.raw.empty() ? 0 : (uint8_t)k.raw[0].a;
                    for (char32_t c : dateText()) put(Ch(c, a), i);
                    break;
                }
                case K_SET: cx.vars[normName(k.name)] = cx.side(k.value, false); break;
                case K_NEXT:
                    if (cx.rec + 1 > cx.last) cx.exhausted = true;
                    else ++cx.rec;
                    break;
                case K_QUIT: fl.quit = stop = true; break;
                case K_CONT: fl.cont = stop = true; break;
                case K_PAGEOFF: fl.pageOff = true; break;
                default: break;
            }
            if (stop) break;
        }
        if (stop || i + 1 >= n) break;
        // the paragraph break after i
        if (P.supp[i]) continue;
        if (!active() && paras[i].sameRegion(paras[i + 1])) continue;
        if (shouldOmit()) {
            out.back().t.clear();
            propsFrom(out.back(), i + 1);
            fresh = true;
            freshSrc = i + 1;
            resetLine();
            continue;
        }
        openPara(i + 1);
    }
    if (shouldOmit()) {
        if (out.size() > 1) out.pop_back();
        else out.back().t.clear();
    }
    return out;
}

}  // namespace

// ============================================================ merge
bool mergeDocuments(const Document& main, const MergeData& data, Document& out, std::wstring& err, const MergeOpts& o,
                    MergeResult* res) {
    MergeResult r;
    int nrec = (int)data.rows.size();
    if (nrec == 0) {
        err = L"The data file has no records";
        return false;
    }
    int first = std::max(0, o.first);
    int last = o.last < 0 || o.last >= nrec ? nrec - 1 : o.last;
    if (first > last) {
        err = L"No records in the range " + std::to_wstring(first + 1) + L" to " + std::to_wstring(last + 1);
        return false;
    }
    Parsed P;
    parseAll(main.paras, P);
    out.clear();
    out.set = main.set;
    out.styles = main.styles;
    std::vector<Para> all;
    Ctx base;
    base.init(data);
    base.unknown = &r.unknown;
    base.last = last;
    bool noBreak = false, pageOff = false;
    std::map<int, Parsed> noteParsed;
    int rec = first, maxUsed = first;
    while (rec <= last) {
        Ctx cx = base;
        cx.rec = rec;
        int start = rec;
        RunFlags fl;
        std::vector<Para> cp = runOnce(main.paras, P, cx, fl);
        if (cp.empty()) cp.resize(1);
        base.vars = cx.vars;  // SET / .SV values carry on to later copies
        pageOff = pageOff || fl.pageOff;
        if (r.copies > 0 && o.pageBreaks && !noBreak && !pageOff) cp[0].pageBefore = true;
        out.adopt(main, cp);
        // fields inside footnotes use this copy's (first) record
        for (Para& p : cp)
            for (const Ch& c : p.t) {
                if (!isNoteRef(c.c)) continue;
                int id = (int)(c.c - NOTE_BASE);
                auto it = out.notes.find(id);
                if (it == out.notes.end()) continue;
                Parsed np;
                parseAll(it->second, np);
                Ctx nc = base;
                nc.rec = start;
                RunFlags nf;
                std::vector<Para> t = runOnce(it->second, np, nc, nf);
                if (t.empty()) t.resize(1);
                it->second = t;
            }
        all.insert(all.end(), cp.begin(), cp.end());
        ++r.copies;
        maxUsed = std::max(maxUsed, cx.exhausted ? last : cx.rec);
        noBreak = fl.cont;
        if (fl.quit || cx.exhausted) break;
        rec = fl.cont ? std::max(cx.rec, start + 1) : cx.rec + 1;
    }
    r.records = maxUsed - first + 1;
    if (all.empty()) all.resize(1);
    out.paras = std::move(all);
    out.path.clear();
    out.fmt = FMT_NONE;
    out.touch();
    out.dirty = true;
    if (res) *res = r;
    return true;
}

// ============================================================ main document queries
static void dataStatement(const Document& main, std::vector<std::u32string>& files) {
    files.clear();
    for (const Para& P : main.paras) {
        SrcPara sp;
        parsePara(P.t, sp);
        for (const Tok& k : sp.toks) {
            if (k.k != K_NOP || k.raw.empty()) continue;
            std::u32string raw;
            for (const Ch& c : k.raw) raw += (char32_t)c.c;
            std::u32string up = upperS(raw);
            if (up.size() > 3 && up.compare(0, 3, U".DF") == 0) {
                std::u32string f = trim(raw.substr(3));
                size_t c = f.find(U',');
                if (c != std::u32string::npos) f = trim(f.substr(0, c));
                if (!f.empty()) files = {f};
                return;
            }
            size_t a = 0;
            if (!raw.empty() && raw[0] == 0xAB) a = 1;
            else if (raw.size() > 2 && raw[0] == U'<' && raw[1] == U'<') a = 2;
            else continue;
            std::u32string inner = trim(raw.substr(a, raw.size() - 2 * a));
            if (upperS(inner).compare(0, 4, U"DATA") != 0) continue;
            files = splitList(trim(inner.substr(4)), U',');
            if (!files.empty()) return;
        }
    }
}

std::wstring mergeDataFileOf(const Document& main) {
    std::vector<std::u32string> f;
    dataStatement(main, f);
    return f.empty() ? L"" : resolveAgainst(main, f.back());
}

std::wstring mergeHeaderFileOf(const Document& main) {
    std::vector<std::u32string> f;
    dataStatement(main, f);
    return f.size() >= 2 ? resolveAgainst(main, f.front()) : L"";
}

std::vector<std::u32string> mergeNamesOf(const Document& main) {
    std::vector<std::u32string> v;
    for (const Para& P : main.paras) {
        if (P.t.size() < 4 || P.t[0].c != U'.') continue;
        std::u32string s = paraText(P);
        if (upperS(s.substr(0, 3)) != U".RV" || nameChar(s[3])) continue;
        for (auto& n : splitList(s.substr(3), U',')) v.push_back(n);
    }
    return v;
}

std::vector<std::u32string> mergeFieldsUsed(const Document& main) {
    std::vector<std::u32string> v;
    auto addName = [&](const std::u32string& n0) {
        std::u32string n = trim(n0);
        if (n.size() >= 2 && n.front() == U'&' && n.back() == U'&') n = n.substr(1, n.size() - 2);
        if (n.empty() || n.front() == U'"') return;
        for (auto& x : v)
            if (normName(x) == normName(n)) return;
        v.push_back(n);
    };
    for (const Para& P : main.paras) {
        SrcPara sp;
        parsePara(P.t, sp);
        for (const Tok& k : sp.toks) {
            if (k.k == K_FIELD) addName(k.name);
            else if (k.k == K_IF) addName(k.cond.lhs);
        }
    }
    return v;
}

bool loadMergeDataFor(const Document& main, const std::wstring& path, MergeData& out, std::wstring& err) {
    std::vector<std::u32string> hint = mergeNamesOf(main);
    std::wstring hdr = mergeHeaderFileOf(main);
    if (hint.empty() && !hdr.empty()) {
        MergeData h;
        std::wstring e2;
        if (loadMergeData(hdr, h, e2)) hint = h.names;
    }
    return loadMergeData(path, out, err, hint);
}

Frag mergeFieldFrag(const std::u32string& name, MergeSyntax syn, int number, uint8_t attr) {
    std::u32string n = trim(name);
    std::u32string num = number > 0 ? itou(number) : n;
    std::u32string s;
    switch (syn) {
        case MSYN_WORDSTAR: s = U"&" + n + U"&"; break;
        case MSYN_WP: s = U"^F" + num + U"^"; break;
        case MSYN_WP51: s = U"{FIELD}" + num + U"~"; break;
        default: s = std::u32string(1, (char32_t)0xAB) + n + std::u32string(1, (char32_t)0xBB); break;
    }
    return Document::fragFromText(s, attr);
}
