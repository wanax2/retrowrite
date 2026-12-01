// visicalc.cpp - VisiCalc (Software Arts / VisiCorp, 1979; the IBM PC version of 1981): the
// first electronic spreadsheet. Three lines at the top - the status line (the cell, its format
// and contents, the recalculation order), the prompt line and the edit line - then the sheet
// with the column letters and row numbers in inverse.
//
// Type a letter (or ") for a label, a digit or + - . ( @ for a value: +A1*2, @SUM(A1...A5).
// While a value is being typed the arrow keys point at cells and put their coordinates in.
// > goes to a cell, ! recalculates, ; jumps to the other window, and / gives the commands:
//   B Blank  C Clear  D Delete (R/C)  E Edit  F Format (D G I L R $ *)  G Global (C width, O order,
//   R recalc, F format)  I Insert (R/C)  M Move  P Print  R Replicate (asks N or R for each
//   reference)  S Storage (L load, S save, D delete, Q quit)  T Titles (H V B N)  V Version
//   W Window (H V 1 S U)  - repeating label
// The worksheet is the 1-2-3 one (apps/sheet/core); files are VisiCalc's own .VC (a list of
// >A1:... entries), in %APPDATA%\RetroWrite\VisiCalc.
#include <windows.h>
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include <map>
#include "look.h"
#include "sheet.h"

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }
std::string up(std::string s) {
    for (auto& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
std::wstring vcDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\VisiCalc";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

const int VC_COLS = 63, VC_ROWS = 254;   // A..BK, 1..254

// VisiCalc's formula text <-> 1-2-3's: ranges A1...A5 <-> A1..A5, @AVERAGE <-> @AVG
std::string toLotus(const std::string& t0) {
    std::string t = t0, out;
    bool q = false;
    for (size_t i = 0; i < t.size(); ++i) {
        char c = t[i];
        if (c == '"') q = !q;
        if (!q && c == '.' && i + 1 < t.size() && t[i + 1] == '.') {
            // ... or .. -> ..
            size_t j = i;
            while (j < t.size() && t[j] == '.') ++j;
            out += "..";
            i = j - 1;
            continue;
        }
        if (!q && c == '.' && i > 0 && std::isdigit((unsigned char)t[i - 1]) && i + 1 < t.size() && std::isalpha((unsigned char)t[i + 1])) {
            // A1.B5 typed with one period
            out += "..";
            continue;
        }
        out += c;
    }
    std::string u = up(out);
    for (auto rep : {std::pair<const char*, const char*>{"@AVERAGE(", "@AVG("}, {"@LOG10(", "@LOG("}})
        for (size_t p = u.find(rep.first); p != std::string::npos; p = u.find(rep.first)) {
            out.replace(p, std::strlen(rep.first), rep.second);
            u.replace(p, std::strlen(rep.first), rep.second);
        }
    return out;
}
std::string fromLotus(const std::string& t) {
    std::string out;
    bool q = false;
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] == '"') q = !q;
        if (!q && t[i] == '.' && i + 1 < t.size() && t[i + 1] == '.') {
            out += "...";
            ++i;
            continue;
        }
        out += t[i];
    }
    for (auto rep : {std::pair<const char*, const char*>{"@AVG(", "@AVERAGE("}, {"@LOG(", "@LOG10("}})
        for (size_t p = out.find(rep.first); p != std::string::npos; p = out.find(rep.first, p + 1)) out.replace(p, std::strlen(rep.first), rep.second);
    // VisiCalc shows a formula without 1-2-3's leading +  when it starts with a function
    return out;
}

// SuperCalc writes functions without the @ and ranges with a colon: SUM(A1:A5)
std::string scToLotus(const std::string& t) {
    std::string out;
    bool q = false;
    for (size_t i = 0; i < t.size(); ++i) {
        char c = t[i];
        if (c == '"') q = !q;
        if (!q && c == ':') {
            out += "..";
            continue;
        }
        if (!q && std::isalpha((unsigned char)c) && (i == 0 || !std::isalnum((unsigned char)t[i - 1])) && (out.empty() || out.back() != '@')) {
            size_t j = i;
            while (j < t.size() && std::isalpha((unsigned char)t[j])) ++j;
            if (j < t.size() && t[j] == '(') out += '@';
        }
        out += c;
    }
    return toLotus(out);
}
std::string lotusToSc(const std::string& t) {
    std::string out;
    bool q = false;
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] == '"') q = !q;
        if (!q && t[i] == '.' && i + 1 < t.size() && t[i + 1] == '.') {
            out += ':';
            ++i;
            continue;
        }
        if (!q && t[i] == '@') continue;
        out += t[i];
    }
    if (out.size() > 1 && out[0] == '+' && std::isalpha((unsigned char)out[1])) {
        size_t j = 1;
        while (j < out.size() && std::isalpha((unsigned char)out[j])) ++j;
        if (j < out.size() && out[j] == '(') out.erase(0, 1);
    }
    return out;
}
std::wstring scDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\SuperCalc";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring mpDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\Multiplan";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

// Multiplan writes cells as R1C1 (row 1, column 1; R[-1]C is the row above), ranges with a colon
// and functions without the @: SUM(R1C2:R5C2). 1-2-3's formula <-> Multiplan's:
std::string lotusToMp(const std::string& t) {
    std::string out;
    bool q = false;
    auto alnum = [](char ch) { return std::isalnum((unsigned char)ch) != 0; };
    for (size_t i = 0; i < t.size(); ++i) {
        char c = t[i];
        if (c == '"') q = !q;
        if (q) {
            out += c;
            continue;
        }
        if (c == '@') continue;
        if (c == '.' && i + 1 < t.size() && t[i + 1] == '.') {
            out += ':';
            ++i;
            continue;
        }
        if ((c == '$' || std::isalpha((unsigned char)c)) && (i == 0 || !alnum(t[i - 1]))) {
            size_t j = i;
            if (t[j] == '$') ++j;
            size_t a = j;
            while (j < t.size() && std::isalpha((unsigned char)t[j]) && j - a < 2) ++j;
            size_t letters = j - a;
            if (j < t.size() && t[j] == '$') ++j;
            size_t d = j;
            while (j < t.size() && std::isdigit((unsigned char)t[j])) ++j;
            if (letters >= 1 && j > d && (j >= t.size() || (!alnum(t[j]) && t[j] != '('))) {
                int col = 0;
                for (size_t k = a; k < a + letters; ++k) col = col * 26 + (toupper((unsigned char)t[k]) - 'A' + 1);
                out += "R" + t.substr(d, j - d) + "C" + std::to_string(col);
                i = j - 1;
                continue;
            }
        }
        out += c;
    }
    if (out.size() > 1 && out[0] == '+' && std::isalpha((unsigned char)out[1])) out.erase(0, 1);
    for (size_t p = out.find("AVG("); p != std::string::npos; p = out.find("AVG(", p + 8)) out.replace(p, 4, "AVERAGE(");
    return out;
}
std::string mpToLotus(const std::string& t0, int cc, int cr) {
    std::string t = t0, out;
    if (!t.empty() && t[0] == '=') t.erase(0, 1);
    bool q = false;
    auto alnum = [](char ch) { return std::isalnum((unsigned char)ch) != 0; };
    // R / R12 / R[-1], then C / C3 / C[+2]: the row or column number, or relative to the cell's own
    auto part = [&](size_t& j, int here, int& v) {
        if (j < t.size() && t[j] == '[') {
            size_t e = t.find(']', j);
            if (e == std::string::npos) return false;
            v = here + std::atoi(t.substr(j + 1, e - j - 1).c_str());
            j = e + 1;
            return true;
        }
        size_t d = j;
        while (j < t.size() && std::isdigit((unsigned char)t[j])) ++j;
        v = j > d ? std::atoi(t.substr(d, j - d).c_str()) - 1 : here;
        return true;
    };
    for (size_t i = 0; i < t.size(); ++i) {
        char c = t[i];
        if (c == '"') q = !q;
        if (q) {
            out += c;
            continue;
        }
        if (c == ':') {
            out += "..";
            continue;
        }
        if ((c == 'R' || c == 'r') && (i == 0 || !alnum(t[i - 1]))) {
            size_t j = i + 1;
            int row = 0, col = 0;
            if (part(j, cr, row) && j < t.size() && (t[j] == 'C' || t[j] == 'c')) {
                ++j;
                if (part(j, cc, col) && (j >= t.size() || (!alnum(t[j]) && t[j] != '(')) && row >= 0 && col >= 0) {
                    out += sheet::colName(col) + std::to_string(row + 1);
                    i = j - 1;
                    continue;
                }
            }
        }
        if (std::isalpha((unsigned char)c) && (i == 0 || !alnum(t[i - 1]))) {
            size_t j = i;
            while (j < t.size() && std::isalpha((unsigned char)t[j])) ++j;
            if (j < t.size() && t[j] == '(') {
                std::string name = up(t.substr(i, j - i));
                if (name == "AVERAGE") name = "AVG";
                out += "@" + name;
                i = j - 1;
                continue;
            }
        }
        out += c;
    }
    if (!out.empty() && std::isalpha((unsigned char)out[0])) out = "+" + out;
    return out;
}

struct Win {
    int cc = 0, cr = 0, top = 0, left = 0;
    int tRows = 0, tCols = 0;      // titles: rows/columns fixed at the top/left
    int tTop = 0, tLeft = 0;
};

struct State {
    bool init = false;
    sheet::Sheet sh;
    std::map<uint32_t, char> fmt;   // VisiCalc formats per cell: G I L R $ * (absent = default)
    char gfmt = 'G';                // /GF
    bool rowOrder = false;          // /GO: R or C
    std::wstring path;
    bool dirty = false;
    Win win[2];
    int split = 0;                  // 0 one window, 1 horizontal, 2 vertical
    int splitAt = 10;               // the row / column where the second window starts
    int active = 0;
    bool sync = false;
};
State& ST(bool sc = false, bool mp = false) {
    static State s, s2, s3;  // VisiCalc's sheet, SuperCalc's sheet, Multiplan's
    return mp ? s3 : sc ? s2 : s;
}

class VisiCalcTheme : public LookBase {
public:
    explicit VisiCalcTheme(App& a, bool superCalc = false, bool multiplan = false)
        : LookBase(a), sc(superCalc), mp(multiplan), S(ST(superCalc, multiplan)) {
        if (!S.init) {
            S.init = true;
            if (sc || mp) {
                S.sh.globalWidth = 9;
                std::wstring p = mp ? mpDir() + L"\\BUDGET.SLK" : scDir() + L"\\BUDGET.WK1";
                if (!fileExists(p)) {  // a first worksheet
                    static const char* const cells[][2] = {
                        {"A1", "'HOME"}, {"B1", "'BUDGET"}, {"A3", "'ITEM"}, {"B3", "^JAN"}, {"C3", "^FEB"}, {"D3", "^MAR"},
                        {"E3", "^TOTAL"}, {"A4", "\\="}, {"B4", "\\="}, {"C4", "\\="}, {"D4", "\\="}, {"E4", "\\="},
                        {"A5", "'RENT"}, {"B5", "850"}, {"C5", "850"}, {"D5", "850"}, {"E5", "@SUM(B5..D5)"},
                        {"A6", "'FOOD"}, {"B6", "320"}, {"C6", "295.5"}, {"D6", "340"}, {"E6", "@SUM(B6..D6)"},
                        {"A7", "'PHONE"}, {"B7", "42.17"}, {"C7", "38.9"}, {"D7", "45"}, {"E7", "@SUM(B7..D7)"},
                        {"A8", "'CAR"}, {"B8", "210"}, {"C8", "190"}, {"D8", "260"}, {"E8", "@SUM(B8..D8)"},
                        {"A10", "'TOTAL"}, {"B10", "@SUM(B5..B8)"}, {"C10", "@SUM(C5..C8)"}, {"D10", "@SUM(D5..D8)"},
                        {"E10", "@SUM(E5..E8)"},
                    };
                    std::string err;
                    for (auto& c : cells) {
                        int cc, rr;
                        if (parseCoord(c[0], cc, rr)) S.sh.enter(cc, rr, c[1], err);
                    }
                    S.sh.recalc();
                    save(p);
                }
                load(p);
                return;
            }
            makeSample();
            S.sh.setWidth(0, 9);
        }
    }
    const wchar_t* name() const override { return mp ? L"Multiplan" : sc ? L"SuperCalc 5" : L"VisiCalc"; }
    bool idle() const override { return mode == M_READY && ask.prompt.empty(); }
    bool requestClose() override {
        quitAsk();
        return false;
    }

private:
    const bool sc;  // SuperCalc 5: the sheet on top, three lines at the bottom, its / letters, .WK1 files
    const bool mp;  // Multiplan: R1C1 cells, the command menu at the bottom, SYLK files
    State& S;
    sheet::Sheet& sh() { return S.sh; }
    Win& w() { return S.win[S.active]; }
    enum Mode { M_READY, M_LABEL, M_VALUE };
    int mode = M_READY;
    std::u32string entry;          // the edit line
    int pointFrom = -1;            // where pointing put a coordinate into the entry (-1: not pointing)
    int pc = 0, pr_ = 0;           // the pointer while pointing
    // a command's question on the prompt line
    struct Ask {
        std::string prompt;
        bool text = false;          // typed text on the edit line (else one key)
        bool point = false;         // arrows put coordinates in
        bool fresh = true;          // the first character typed replaces the suggestion
        std::u32string buf;
        std::function<void(char32_t)> onKey;
        std::function<void(const std::string&)> onText;
    } ask;
    std::string status2;           // a message on the prompt line

    const uint8_t cTxt = AT(LIGHTGRAY, BLACK), cInv = AT(BLACK, LIGHTGRAY), cHi = AT(WHITE, BLACK);

    // ============================================================ files
    void makeSample() {
        std::wstring p = vcDir() + L"\\BUDGET.VC";
        if (!fileExists(p)) {
            const char* text =
                ">A1:\"HOUSEHOLD\n>B1:\"BUDGET\n>A3:\"ITEM\n>B3:\"^JAN\n>C3:\"^FEB\n>D3:\"^MAR\n>E3:\"^TOTAL\n"
                ">A4:/-=\n>B4:/-=\n>C4:/-=\n>D4:/-=\n>E4:/-=\n"
                ">A5:\"RENT\n>B5:/F$850\n>C5:/F$850\n>D5:/F$850\n>E5:/F$@SUM(B5...D5)\n"
                ">A6:\"FOOD\n>B6:/F$320\n>C6:/F$295.5\n>D6:/F$340\n>E6:/F$@SUM(B6...D6)\n"
                ">A7:\"PHONE\n>B7:/F$42.17\n>C7:/F$38.9\n>D7:/F$45\n>E7:/F$@SUM(B7...D7)\n"
                ">A8:\"CAR\n>B8:/F$210\n>C8:/F$190\n>D8:/F$260\n>E8:/F$@SUM(B8...D8)\n"
                ">A9:/--\n>B9:/--\n>C9:/--\n>D9:/--\n>E9:/--\n"
                ">A10:\"TOTAL\n>B10:/F$@SUM(B5...B8)\n>C10:/F$@SUM(C5...C8)\n>D10:/F$@SUM(D5...D8)\n>E10:/F$@SUM(E5...E8)\n"
                ">A12:\"FOOD %\n>B12:/FI+B6/B10*100\n>C12:/FI+C6/C10*100\n>D12:/FI+D6/D10*100\n"
                ">A14:\"CHART\n>B14:/F*+B8/30\n>C14:/F*+C8/30\n>D14:/F*+D8/30\n"
                "/W1\n/GOC\n/GRA\n/GC9\n/X>A1:>A1:\n";
            FILE* f = _wfopen(p.c_str(), L"wb");
            if (f) {
                for (const char* c = text; *c; ++c) {
                    if (*c == '\n') std::fputc('\r', f);
                    std::fputc(*c, f);
                }
                std::fclose(f);
            }
        }
    }
    static std::string coord(int c, int r) { return sheet::colName(c) + std::to_string(r + 1); }
    std::string ref(int c, int r) const { return mp ? "R" + std::to_string(r + 1) + "C" + std::to_string(c + 1) : coord(c, r); }
    static bool parseCoord(const std::string& s0, int& c, int& r) {
        std::string s = up(s0);
        if (s.size() >= 4 && s[0] == 'R' && std::isdigit((unsigned char)s[1])) {  // R1C1
            size_t k = s.find('C');
            if (k != std::string::npos && k + 1 < s.size() && s.find_first_not_of("0123456789", 1) == k &&
                s.find_first_not_of("0123456789", k + 1) == std::string::npos) {
                int row = std::atoi(s.c_str() + 1), col = std::atoi(s.c_str() + k + 1);
                if (col < 1 || col > VC_COLS || row < 1 || row > VC_ROWS) return false;
                c = col - 1;
                r = row - 1;
                return true;
            }
        }
        size_t i = 0;
        while (i < s.size() && std::isalpha((unsigned char)s[i])) ++i;
        if (i == 0 || i > 2 || i == s.size()) return false;
        int col = 0;
        for (size_t k = 0; k < i; ++k) col = col * 26 + (s[k] - 'A' + 1);
        for (size_t k = i; k < s.size(); ++k)
            if (!std::isdigit((unsigned char)s[k])) return false;
        int row = std::atoi(s.c_str() + i);
        if (col < 1 || col > VC_COLS || row < 1 || row > VC_ROWS) return false;
        c = col - 1;
        r = row - 1;
        return true;
    }
    // "A1...C5", "A1.C5", "A1"
    static bool parseRange(const std::string& s0, sheet::Range& r) {
        std::string s = s0;
        for (auto& ch : s)
            if (ch == ':') ch = '.';
        size_t d = s.find('.');
        int c1, r1, c2, r2;
        if (d == std::string::npos) {
            if (!parseCoord(s, c1, r1)) return false;
            r = sheet::Range(c1, r1, c1, r1);
            return true;
        }
        size_t e = s.find_first_not_of('.', d);
        if (e == std::string::npos || !parseCoord(s.substr(0, d), c1, r1) || !parseCoord(s.substr(e), c2, r2)) return false;
        r = sheet::Range(c1, r1, c2, r2);
        return true;
    }
    bool enterCell(int c, int r, const std::string& text, std::string& err) {
        if (text.empty()) {
            sh().erase(c, r);
            return true;
        }
        std::string t = text;
        if (t[0] == '"') return sh().enter(c, r, "'" + t.substr(1), err);
        if (mp) return sh().enter(c, r, mpToLotus(t, c, r), err);
        if (sc) {  // SuperCalc: a function name starts a formula, other letters a label
            std::string u = up(t);
            bool fn = std::isalpha((unsigned char)t[0]) && u.find('(') != std::string::npos &&
                      u.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") == u.find('(');
            if (std::isalpha((unsigned char)t[0]) && !fn) return sh().enter(c, r, "'" + t, err);
            return sh().enter(c, r, scToLotus(t), err);
        }
        if (std::isalpha((unsigned char)t[0])) return sh().enter(c, r, "'" + t, err);
        return sh().enter(c, r, toLotus(t), err);
    }
    bool load(const std::wstring& p) {
        FILE* f = _wfopen(p.c_str(), L"rb");
        if (!f) {
            error("File not found");
            return false;
        }
        std::string d;
        char buf[8192];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) d.append(buf, n);
        std::fclose(f);
        if (mp) return loadSylk(d, p);
        if (sc) {  // SuperCalc 5 reads and writes 1-2-3 worksheets
            std::string err;
            sheet::Sheet t;
            if (!t.loadWK1(d, err)) {
                error(("Not a worksheet: " + err).c_str());
                return false;
            }
            sh() = std::move(t);
            S.fmt.clear();
            S.gfmt = 'G';
            S.path = p;
            S.dirty = false;
            return true;
        }
        sh().clear();
        S.fmt.clear();
        S.gfmt = 'G';
        std::string line;
        std::string err;
        for (size_t i = 0; i <= d.size(); ++i) {
            if (i < d.size() && d[i] != '\n' && d[i] != '\r') {
                line += d[i];
                continue;
            }
            if (line.empty()) continue;
            if (line[0] == '>') {
                size_t colon = line.find(':');
                int c, r;
                if (colon != std::string::npos && parseCoord(line.substr(1, colon - 1), c, r)) {
                    std::string rest = line.substr(colon + 1);
                    // formats /FL /F$ ... and repeating labels /-x
                    while (rest.size() >= 3 && rest[0] == '/' && rest[1] == 'F') {
                        S.fmt[sheet::Sheet::key(c, r)] = rest[2];
                        rest = rest.substr(3);
                    }
                    if (rest.size() >= 2 && rest[0] == '/' && rest[1] == '-') sh().enter(c, r, "\\" + rest.substr(2), err);
                    else if (!rest.empty() && rest[0] == '"') {
                        // VisiCalc labels: "TEXT; a ^ after the quote centred them in some versions
                        std::string lab = rest.substr(1);
                        if (!lab.empty() && lab[0] == '^') sh().enter(c, r, "^" + lab.substr(1), err);
                        else sh().enter(c, r, "'" + lab, err);
                    } else enterCell(c, r, rest, err);
                }
            } else if (line.compare(0, 3, "/GC") == 0) {
                sh().globalWidth = std::clamp(std::atoi(line.c_str() + 3), 3, 77);
            } else if (line.compare(0, 3, "/GO") == 0) {
                S.rowOrder = line.size() > 3 && line[3] == 'R';
            } else if (line.compare(0, 3, "/GF") == 0 && line.size() > 3) {
                S.gfmt = line[3];
            } else if (line.compare(0, 3, "/GR") == 0) {
                sh().autoCalc = !(line.size() > 3 && line[3] == 'M');
            }
            line.clear();
        }
        sh().recalc();
        S.path = p;
        S.dirty = false;
        for (auto& wv : S.win) wv = Win{};
        S.split = 0;
        S.active = 0;
        return true;
    }
    // SYLK, the symbolic link format Multiplan wrote: C;Y<row>;X<col>;K<value>;E<formula>
    bool loadSylk(const std::string& d, const std::wstring& p) {
        if (d.compare(0, 2, "ID") != 0) {
            error("Not a SYLK file");
            return false;
        }
        sheet::Sheet t;
        t.globalWidth = 10;
        int y = 1, x = 1;
        std::string line, err;
        for (size_t i = 0; i <= d.size(); ++i) {
            if (i < d.size() && d[i] != '\n' && d[i] != '\r') {
                line += d[i];
                continue;
            }
            if (line.size() > 2 && line[0] == 'C' && line[1] == ';') {
                std::string k, e;
                bool haveK = false, haveE = false;
                size_t a = 2;
                while (a <= line.size()) {
                    size_t b = line.find(';', a);
                    // a quoted K value may hold semicolons
                    if (a < line.size() && line[a] == 'K' && a + 1 < line.size() && line[a + 1] == '"') {
                        size_t qe = line.find('"', a + 2);
                        b = qe == std::string::npos ? std::string::npos : line.find(';', qe);
                    }
                    std::string f = line.substr(a, b == std::string::npos ? std::string::npos : b - a);
                    if (!f.empty()) {
                        if (f[0] == 'Y') y = std::atoi(f.c_str() + 1);
                        else if (f[0] == 'X') x = std::atoi(f.c_str() + 1);
                        else if (f[0] == 'K') { k = f.substr(1); haveK = true; }
                        else if (f[0] == 'E') { e = f.substr(1); haveE = true; }
                    }
                    if (b == std::string::npos) break;
                    a = b + 1;
                }
                int c = x - 1, r = y - 1;
                if (c >= 0 && r >= 0 && c < VC_COLS && r < VC_ROWS) {
                    if (haveE) t.enter(c, r, mpToLotus(e, c, r), err);
                    else if (haveK && !k.empty() && k[0] == '"') {
                        std::string lab = k.substr(1);
                        if (!lab.empty() && lab.back() == '"') lab.pop_back();
                        t.enter(c, r, "'" + lab, err);
                    } else if (haveK) t.enter(c, r, k, err);
                }
            } else if (line.compare(0, 3, "F;W") == 0) {
                int c1 = 0, c2 = 0, wdt = 0;
                if (std::sscanf(line.c_str() + 3, "%d %d %d", &c1, &c2, &wdt) == 3)
                    for (int c = c1; c <= c2 && c <= VC_COLS; ++c) t.setWidth(c - 1, std::clamp(wdt, 1, 77));
            }
            line.clear();
        }
        t.recalc();
        sh() = std::move(t);
        S.fmt.clear();
        S.gfmt = 'G';
        S.path = p;
        S.dirty = false;
        return true;
    }
    std::string saveSylk() {
        std::string o = "ID;PMP;N;E\r\n";
        sheet::Range ext = sh().extent();
        for (int c = 0; c <= std::max(0, ext.c2); ++c)
            if (sh().colWidth(c)) o += "F;W" + std::to_string(c + 1) + " " + std::to_string(c + 1) + " " + std::to_string(sh().colWidth(c)) + "\r\n";
        for (int r = ext.r1; r <= ext.r2; ++r)
            for (int c = ext.c1; c <= ext.c2; ++c) {
                const sheet::Cell* cl = sh().get(c, r);
                if (!cl || cl->kind == sheet::C_EMPTY) continue;
                std::string line = "C;Y" + std::to_string(r + 1) + ";X" + std::to_string(c + 1) + ";K";
                if (cl->kind == sheet::C_LABEL) {
                    std::string t = cl->text;
                    if (cl->prefix == '\\' && !t.empty()) {  // a repeating label: SYLK has none, so it is written out
                        std::string rep;
                        while ((int)rep.size() < colW(c)) rep += t;
                        t = rep.substr(0, colW(c));
                    }
                    line += "\"" + t + "\"";
                }
                else {
                    sheet::Value v = sh().value(c, r);
                    char b[64];
                    if (v.t == sheet::V_STR) line += "\"" + v.s + "\"";
                    else if (v.t == sheet::V_NUM) {
                        std::snprintf(b, sizeof b, "%.15g", v.n);
                        line += b;
                    } else line += "#VALUE!";
                    std::string f = sh().contents(c, r);
                    bool formula = !f.empty() && !(std::isdigit((unsigned char)f[0]) || ((f[0] == '-' || f[0] == '.') && f.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ@(") == std::string::npos));
                    if (formula) line += ";E" + lotusToMp(f);
                }
                o += line + "\r\n";
            }
        o += "E\r\n";
        return o;
    }
    bool save(const std::wstring& p) {
        if (mp) {
            std::string bytes = saveSylk();
            FILE* f = _wfopen(p.c_str(), L"wb");
            if (!f) {
                error("Can't write the file");
                return false;
            }
            std::fwrite(bytes.data(), 1, bytes.size(), f);
            std::fclose(f);
            S.path = p;
            S.dirty = false;
            return true;
        }
        if (sc) {
            std::string bytes = sh().saveWK1();
            FILE* f = _wfopen(p.c_str(), L"wb");
            if (!f) {
                error("Can't write the file");
                return false;
            }
            std::fwrite(bytes.data(), 1, bytes.size(), f);
            std::fclose(f);
            S.path = p;
            S.dirty = false;
            return true;
        }
        std::string o;
        sheet::Range ext = sh().extent();
        // bottom right to top left, as VisiCalc writes them
        for (int r = ext.r2; r >= ext.r1; --r)
            for (int c = ext.c2; c >= ext.c1; --c) {
                const sheet::Cell* cl = sh().get(c, r);
                if (!cl || cl->kind == sheet::C_EMPTY) continue;
                std::string line = ">" + coord(c, r) + ":";
                auto it = S.fmt.find(sheet::Sheet::key(c, r));
                if (it != S.fmt.end()) line += std::string("/F") + it->second;
                if (cl->kind == sheet::C_LABEL) {
                    if (cl->prefix == '\\') line += "/-" + cl->text;
                    else line += "\"" + std::string(cl->prefix == '^' ? "^" : "") + cl->text;
                } else line += fromLotus(sh().contents(c, r));
                o += line + "\r\n";
            }
        o += "/W1\r\n/GO" + std::string(S.rowOrder ? "R" : "C") + "\r\n/GR" + (sh().autoCalc ? "A" : "M") + "\r\n/GC" +
             std::to_string(sh().globalWidth) + "\r\n";
        if (S.gfmt != 'G') o += std::string("/GF") + S.gfmt + "\r\n";
        o += "/X>A1:>A1:\r\n";
        FILE* f = _wfopen(p.c_str(), L"wb");
        if (!f) {
            error("Disk error");
            return false;
        }
        std::fwrite(o.data(), 1, o.size(), f);
        std::fclose(f);
        S.path = p;
        S.dirty = false;
        return true;
    }

    // ============================================================ display
    char fmtOf(int c, int r) {
        auto it = S.fmt.find(sheet::Sheet::key(c, r));
        return it == S.fmt.end() ? S.gfmt : it->second;
    }
    // the cell as VisiCalc shows it, exactly w characters
    std::string cellText(int c, int r, int w) {
        const sheet::Cell* cl = sh().get(c, r);
        if (!cl || cl->kind == sheet::C_EMPTY) return std::string(w, ' ');
        char f = fmtOf(c, r);
        auto fit = [&](std::string s, bool right) {
            if ((int)s.size() > w) s.resize(w);
            return right ? std::string(w - s.size(), ' ') + s : s + std::string(w - s.size(), ' ');
        };
        if (cl->kind == sheet::C_LABEL) {
            if (cl->prefix == '\\') {
                std::string s;
                while ((int)s.size() < w && !cl->text.empty()) s += cl->text;
                return fit(s, false);
            }
            if (cl->prefix == '^') {
                std::string t = cl->text.substr(0, w);
                int pad = (w - (int)t.size()) / 2;
                return fit(std::string(pad, ' ') + t, false);
            }
            return fit(cl->text, f == 'R' || cl->prefix == '"');
        }
        sheet::Value v = sh().value(c, r);
        if (v.t == sheet::V_ERR) return fit("ERROR", true);
        if (v.t == sheet::V_NA) return fit("NA", true);
        if (v.t == sheet::V_STR) return fit(v.s, false);
        double x = v.n;
        std::string s;
        if (f == '*') {
            int n = (int)std::floor(std::fabs(x));
            s = std::string(std::min(n, w), '*');
            if (n > w) s = std::string(w, '>');
            return fit(s, false);
        }
        char b[64];
        if (f == 'I') std::snprintf(b, sizeof b, "%.0f", std::round(x));
        else if (f == '$') std::snprintf(b, sizeof b, "%.2f", x);
        else {
            // general: as many decimals as fit (one column for the sign's room)
            std::snprintf(b, sizeof b, "%.10g", x);
            s = b;
            if ((int)s.size() > w - 1 && s.find('e') == std::string::npos) {
                size_t dot = s.find('.');
                if (dot != std::string::npos && (int)dot < w - 1) s.resize(std::max<size_t>(dot, w - 1));
                if (!s.empty() && s.back() == '.') s.pop_back();
            }
            if ((int)s.size() > w - 1) {
                std::snprintf(b, sizeof b, "%.*e", std::max(0, w - 7), x);
                s = b;
            }
            if ((int)s.size() > w) return std::string(w, '>');
            return fit(s, f != 'L');
        }
        s = b;
        if ((int)s.size() > w) return std::string(w, '>');
        return fit(s, f != 'L');
    }
    std::u32string statusContents(int c, int r) {
        const sheet::Cell* cl = sh().get(c, r);
        std::string t;
        char f = 0;
        auto it = S.fmt.find(sheet::Sheet::key(c, r));
        if (it != S.fmt.end()) f = it->second;
        std::string fpart = f ? std::string("/F") + f + " " : "";
        if (!cl || cl->kind == sheet::C_EMPTY) t = "";
        else if (cl->kind == sheet::C_LABEL) {
            if (cl->prefix == '\\') t = "(L) /-" + cl->text;
            else t = "(L) " + fpart + cl->text;
        } else t = "(V) " + fpart + fromLotus(sh().contents(c, r));
        if (sc) {
            if (!cl || cl->kind == sheet::C_EMPTY) return U8(">" + coord(c, r));
            if (cl->kind == sheet::C_LABEL) return U8(">" + coord(c, r) + "   Text=\"" + cl->text);
            return U8(">" + coord(c, r) + "   Form=" + lotusToSc(sh().contents(c, r)));
        }
        return U8(ref(c, r) + " " + t);
    }
    int colW(int c) { return std::max(1, sh().colWidth(c) ? sh().colWidth(c) : sh().globalWidth); }

public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.clear(cTxt);
        s.curOn = false;
        Win& a = w();
        if (mp) {
            drawMp(s);
            return;
        }
        if (sc) {
            drawSc(s);
            return;
        }
        // status line: the cell and its contents; the order and memory on the right
        s.text(0, 0, statusContents(a.cc, a.cr), cTxt, W - 8);
        int used = (int)sh().cells.size();
        std::string right = std::string(S.rowOrder ? "R" : "C") + " " + (S.split ? std::string(1, S.active ? '2' : '1') : std::string(" ")) + " " +
                            std::to_string(std::max(1, 384 - used / 8));
        s.text(W - (int)right.size() - 1, 0, U8(right), cTxt);
        // the prompt line and the edit line
        std::u32string p;
        if (!ask.prompt.empty()) p = U8(ask.prompt);
        else if (mode == M_LABEL) p = U"Label";
        else if (mode == M_VALUE) p = U"Value";
        else if (!status2.empty()) p = U8(status2);
        else if (!msg.empty()) p = msg;
        s.text(0, 1, p, cTxt, W);
        std::u32string edit = !ask.prompt.empty() && ask.text ? ask.buf : mode != M_READY ? entry : U"";
        s.text(0, 2, edit, cTxt, W - 1);
        if ((!ask.prompt.empty() && ask.text) || mode != M_READY) {
            s.curX = std::min((int)edit.size(), W - 1);
            s.curY = 2;
            s.curOn = true;
            s.curBlock = true;
        }
        // the windows
        int y0 = 3, h = H - y0;
        if (S.split == 1) {
            int h1 = std::clamp(S.splitAt, 3, h - 3);
            drawWin(s, 0, 0, y0, W, h1);
            drawWin(s, 1, 0, y0 + h1, W, h - h1);
        } else if (S.split == 2) {
            int w1 = std::clamp(S.splitAt, 12, W - 12);
            drawWin(s, 0, 0, y0, w1, h);
            drawWin(s, 1, w1, y0, W - w1, h);
        } else drawWin(s, 0, 0, y0, W, h);
    }

private:
    // SuperCalc: the windows on top, then the status line, the prompt line and the entry line
    void drawSc(Screen& s) {
        Win& a = w();
        int h = H - 3;
        if (S.split == 1) {
            int h1 = std::clamp(S.splitAt, 3, h - 3);
            drawWin(s, 0, 0, 0, W, h1);
            drawWin(s, 1, 0, h1, W, h - h1);
        } else if (S.split == 2) {
            int w1 = std::clamp(S.splitAt, 12, W - 12);
            drawWin(s, 0, 0, 0, w1, h);
            drawWin(s, 1, w1, 0, W - w1, h);
        } else drawWin(s, 0, 0, 0, W, h);
        int y = H - 3;
        s.fill(0, y, W, 3, U' ', cTxt);
        s.text(0, y, statusContents(a.cc, a.cr), cHi, W - 1);
        std::u32string p;
        if (!ask.prompt.empty()) p = U8(ask.prompt);
        else if (!status2.empty()) p = U8(status2);
        else if (!msg.empty()) p = msg;
        else {
            sheet::Range ext = sh().extent();
            int used = (int)sh().cells.size();
            p = U8("Width:" + std::to_string(colW(a.cc)) + "  Memory:" + std::to_string(std::max(1, 384 - used / 8)) +
                   "  Last Col/Row:" + coord(std::max(0, ext.c2), std::max(0, ext.r2)) + "   ? for HELP");
        }
        s.text(0, y + 1, p, cTxt, W);
        std::u32string edit = !ask.prompt.empty() && ask.text ? ask.buf : mode != M_READY ? entry : U"";
        std::u32string lead = U" 1>";
        s.text(0, y + 2, lead, cHi);
        s.text(3, y + 2, edit, cTxt, W - 4);
        s.curX = std::min(3 + (int)edit.size(), W - 1);
        s.curY = y + 2;
        s.curOn = true;
        s.curBlock = false;
    }

    // Multiplan: the windows on top; the command menu (two lines), the message line and the status line
    void drawMp(Screen& s) {
        Win& a = w();
        int h = H - 4;
        if (S.split == 1) {
            int h1 = std::clamp(S.splitAt, 3, h - 3);
            drawWin(s, 0, 0, 0, W, h1);
            drawWin(s, 1, 0, h1, W, h - h1);
        } else if (S.split == 2) {
            int w1 = std::clamp(S.splitAt, 12, W - 12);
            drawWin(s, 0, 0, 0, w1, h);
            drawWin(s, 1, w1, 0, W - w1, h);
        } else drawWin(s, 0, 0, 0, W, h);
        int y = H - 4;
        s.fill(0, y, W, 4, U' ', cTxt);
        bool editing = mode != M_READY || (!ask.prompt.empty() && ask.text);
        std::u32string msgLine;
        if (editing) {
            std::u32string lead = !ask.prompt.empty() ? U8(ask.prompt) + U": " : mode == M_LABEL ? U"ALPHA/VALUE: " : U"VALUE: ";
            std::u32string edit = !ask.prompt.empty() ? ask.buf : entry;
            s.text(0, y, lead, cHi);
            s.text((int)lead.size(), y, edit, cTxt, W - (int)lead.size() - 1);
            s.curX = std::min((int)(lead.size() + edit.size()), W - 1);
            s.curY = y;
            s.curOn = true;
            s.curBlock = false;
            msgLine = mode == M_VALUE ? U"Enter a formula: arrows point at cells, : makes a range" : U"Enter text";
        } else if (!ask.prompt.empty()) {
            s.text(0, y, U8(ask.prompt), cTxt, W);
            msgLine = U"Select option or type command letter";
        } else {
            static const char* l1[] = {"Alpha", "Blank", "Copy", "Delete", "Edit", "Format", "Goto", "Help", "Insert", "Lock", "Move"};
            static const char* l2[] = {"Name", "Options", "Print", "Quit", "Sort", "Transfer", "Value", "Window", "Xternal"};
            s.text(0, y, U"COMMAND: ", cTxt);
            int x = 9;
            for (const char* w8 : l1) {
                s.text(x, y, U8(w8), x == 9 ? cInv : cTxt);
                x += (int)std::strlen(w8) + 1;
            }
            x = 9;
            for (const char* w8 : l2) {
                s.text(x, y + 1, U8(w8), cTxt);
                x += (int)std::strlen(w8) + 1;
            }
            msgLine = U"Select option or type command letter";
        }
        if (!status2.empty()) msgLine = U8(status2);
        else if (!msg.empty()) msgLine = msg;
        s.text(0, y + 2, msgLine, cTxt, W);
        // the status line: the cell and its contents, the free memory, the file
        const sheet::Cell* cl = sh().get(a.cc, a.cr);
        std::string cont;
        if (cl && cl->kind == sheet::C_LABEL) cont = "\"" + cl->text;
        else if (cl && cl->kind != sheet::C_EMPTY) cont = lotusToMp(sh().contents(a.cc, a.cr));
        std::u32string left = U8(ref(a.cc, a.cr) + "    " + cont);
        int used = (int)sh().cells.size();
        std::string nm = S.path.empty() ? std::string("TEMP") : up(wToUtf8(fileNameOf(S.path)));
        std::u32string right = U8(std::to_string(std::clamp(100 - used / 40, 1, 100)) + "% Free    Multiplan: " + nm);
        s.text(0, y + 3, left, cHi, W - (int)right.size() - 2);
        s.text(W - (int)right.size() - 1, y + 3, right, cTxt);
        if (!editing) {
            s.curX = 9;
            s.curY = y;
            s.curOn = ask.prompt.empty();
            s.curBlock = false;
        }
    }

    // Multiplan: a letter is a command; " or a digit, = + - . ( starts a cell
    void mpChar(char32_t c) {
        if (c == U'"') {
            mode = M_LABEL;
            entry.clear();
            pointFrom = -1;
            return;
        }
        if (std::u32string(U"0123456789=+-.(").find(c) != std::u32string::npos) {
            mode = M_VALUE;
            entry = c == U'=' ? U"" : std::u32string(1, c);
            pointFrom = -1;
            return;
        }
        if (c == U'!') {
            sh().recalc();
            return;
        }
        if (c == U';') {
            if (S.split) S.active = 1 - S.active;
            return;
        }
        mpCommand(upc(c));
    }
    void mpCommand(char32_t c) {
        Win& v = w();
        switch (c) {
            case U'A': mode = M_LABEL; entry.clear(); pointFrom = -1; return;
            case U'V': mode = M_VALUE; entry.clear(); pointFrom = -1; return;
            case U'B': vcCommand(U'B'); return;
            case U'C': replicateCmd(); return;
            case U'D': setAsk("DELETE: Row Column", [this](char32_t k) { insDel(false, k); }); return;
            case U'I': setAsk("INSERT: Row Column", [this](char32_t k) { insDel(true, k); }); return;
            case U'E': vcCommand(U'E'); return;
            case U'F':
                setAsk("FORMAT: Cells Width", [this](char32_t k) {
                    if (k == U'C')
                        setAsk("FORMAT cells: Def Gen Int $ * Left Right", [this](char32_t f) {
                            Win& vv = w();
                            uint32_t key = sheet::Sheet::key(vv.cc, vv.cr);
                            if (f == U'D') S.fmt.erase(key);
                            else if (std::u32string(U"GI$*LR").find(f) != std::u32string::npos) S.fmt[key] = (char)f;
                            else return;
                            S.dirty = true;
                        });
                    else if (k == U'W')
                        askText("FORMAT WIDTH in chars", U8(std::to_string(colW(w().cc))), [this](const std::string& t) {
                            int n = std::atoi(t.c_str());
                            if (n < 1 || n > 77) {
                                error("Width 1 to 77");
                                return;
                            }
                            sh().setWidth(w().cc, n);
                            S.dirty = true;
                        });
                });
                return;
            case U'G':
                askText("GOTO row/column (R3C2)", U"", [this](const std::string& t) {
                    int cc, rr;
                    if (!parseCoord(t, cc, rr)) {
                        error("Not a reference");
                        return;
                    }
                    w().cc = cc;
                    w().cr = rr;
                });
                return;
            case U'H':
                status2 = "A Alpha  V or = Value  B Blank  C Copy  D Delete  E Edit  F Format  G Goto  M Move  T Transfer  Q Quit";
                return;
            case U'L': status2 = "LOCK: every cell can be changed here"; return;
            case U'M': moveCmd(); return;
            case U'N': status2 = "NAME: names are not kept in this look"; return;
            case U'O':
                setAsk("OPTIONS recalc: Yes No", [this](char32_t k) {
                    if (k == U'Y') {
                        sh().autoCalc = true;
                        sh().recalc();
                    } else if (k == U'N')
                        sh().autoCalc = false;
                });
                return;
            case U'P': printCmd(); return;
            case U'Q': quitAsk(); return;
            case U'S': status2 = "SORT: use Data Sort in the Lotus 1-2-3 look"; return;
            case U'T':
                setAsk("TRANSFER: Load Save Clear Delete", [this](char32_t k) {
                    if (k == U'L')
                        askText("TRANSFER LOAD filename", U"", [this](const std::string& t) {
                            if (!t.empty()) load(filePath(t));
                        });
                    else if (k == U'S')
                        askText("TRANSFER SAVE filename", S.path.empty() ? U"" : fromW(fileNameOf(S.path)), [this](const std::string& t) {
                            if (t.empty()) return;
                            if (save(filePath(t))) status2 = "Saved " + up(wToUtf8(fileNameOf(S.path)));
                        });
                    else if (k == U'C')
                        setAsk("TRANSFER CLEAR: Yes No", [this](char32_t y) {
                            if (y != U'Y') return;
                            sh().clear();
                            S.fmt.clear();
                            for (auto& wv : S.win) wv = Win{};
                            S.split = 0;
                            S.active = 0;
                            S.path.clear();
                            S.dirty = false;
                        });
                    else if (k == U'D')
                        askText("TRANSFER DELETE filename", U"", [this](const std::string& t) {
                            std::wstring p = filePath(t);
                            if (!DeleteFileW(p.c_str())) error("File not found");
                        });
                });
                return;
            case U'W': vcCommand(U'W'); return;
            case U'X': status2 = "XTERNAL: links to other sheets are not available"; return;
            default: (void)v; return;
        }
    }

    // one window: the column letters, row numbers and cells
    void drawWin(Screen& s, int wi, int x0, int y0, int ww, int hh) {
        Win& v = S.win[wi];
        const int rn = 3;   // row number column
        int rows = hh - 1;
        bool pointing = wi == S.active && (pointFrom >= 0 || (ask.point && !ask.prompt.empty()));
        int curC = pointing ? pc : v.cc, curR = pointing ? pr_ : v.cr;
        // titles
        int fr = v.tRows, fc = v.tCols;
        // scroll the movable part
        int bodyRows = rows - fr;
        int firstR = std::max(v.top, v.tTop + fr);
        if (curR >= v.tTop + fr) {
            if (curR < firstR) firstR = curR;
            if (curR >= firstR + bodyRows) firstR = curR - bodyRows + 1;
        }
        v.top = firstR;
        // columns that fit
        auto colsFrom = [&](int start, int room, std::vector<std::pair<int, int>>& out, int x) {
            for (int c = start; c < VC_COLS && room > 0; ++c) {
                int cw = colW(c);
                if (cw > room && !out.empty()) break;
                out.push_back({c, x});
                x += cw;
                room -= cw;
            }
            return x;
        };
        std::vector<std::pair<int, int>> cols;
        int x = x0 + rn;
        int room = ww - rn;
        for (int c = v.tLeft; c < v.tLeft + fc && c < VC_COLS; ++c) {
            cols.push_back({c, x});
            x += colW(c);
            room -= colW(c);
        }
        int firstC = std::max(v.left, v.tLeft + fc);
        if (curC >= v.tLeft + fc) {
            if (curC < firstC) firstC = curC;
            for (;;) {
                std::vector<std::pair<int, int>> t;
                colsFrom(firstC, room, t, x);
                bool vis = false;
                for (auto& p : t) vis = vis || p.first == curC;
                if (vis || firstC >= curC) break;
                ++firstC;
            }
        }
        v.left = firstC;
        colsFrom(firstC, room, cols, x);
        // the border in inverse
        s.fill(x0, y0, ww, 1, U' ', cInv);
        for (auto& p : cols) {
            std::string l = mp ? std::to_string(p.first + 1) : sheet::colName(p.first);
            int cw = std::min(colW(p.first), x0 + ww - p.second);
            s.text(p.second + (cw - (int)l.size()) / 2, y0, U8(l), cInv, cw);
        }
        std::vector<int> rowList;
        for (int r = v.tTop; r < v.tTop + fr && r < VC_ROWS; ++r) rowList.push_back(r);
        for (int r = firstR; (int)rowList.size() < rows && r < VC_ROWS; ++r) rowList.push_back(r);
        for (int i = 0; i < rows; ++i) {
            int y = y0 + 1 + i;
            s.fill(x0, y, rn, 1, U' ', cInv);
            if (i >= (int)rowList.size()) continue;
            int r = rowList[i];
            std::string num = std::to_string(r + 1);
            s.text(x0 + rn - (int)num.size(), y, U8(num), cInv);
            for (auto& p : cols) {
                int cw = std::min(colW(p.first), x0 + ww - p.second);
                if (cw <= 0) continue;
                std::string t = cellText(p.first, r, colW(p.first));
                bool cur = p.first == curC && r == curR && wi == S.active;
                s.text(p.second, y, U8(t), cur ? cInv : cTxt, cw);
            }
        }
        if (S.split && wi == S.active) s.put(x0, y0, U'►', cInv);
    }

    // ============================================================ entry
    void startEntry(char32_t c) {
        mode = (std::isalpha((int)(c < 128 ? c : 'a')) || c == U'"') && c != U'@' ? M_LABEL : M_VALUE;
        entry.clear();
        if (c != U'"') entry += c;
        else mode = M_LABEL;
        pointFrom = -1;
    }
    bool pointable() {
        if (mp && mode == M_VALUE && entry.empty()) return true;
        if (mode != M_VALUE || entry.empty()) return false;
        char32_t l = entry.back();
        return l == U'+' || l == U'-' || l == U'*' || l == U'/' || l == U'^' || l == U'(' || l == U',' || l == U'.' || l == U'=' ||
               l == U'<' || l == U'>';
    }
    void commitEntry() {
        Win& v = w();
        std::string t = S8(entry);
        std::string err;
        if (mode == M_LABEL && sc && !t.empty() && t[0] != '"') {
            // SuperCalc: a function name typed first still makes a formula (SUM(A1:A5))
            if (!enterCell(v.cc, v.cr, t, err)) {
                error("Error in formula");
                return;
            }
        } else if (mode == M_LABEL) {
            sh().enter(v.cc, v.cr, "'" + t, err);
        } else if (!enterCell(v.cc, v.cr, t, err)) {
            error("Error in value");
            pointFrom = -1;
            return;   // stays on the edit line
        }
        if (sh().autoCalc) sh().recalc();
        S.dirty = true;
        mode = M_READY;
        entry.clear();
        pointFrom = -1;
    }
    void move(int dc, int dr) {
        Win& v = w();
        v.cc = std::clamp(v.cc + dc, 0, VC_COLS - 1);
        v.cr = std::clamp(v.cr + dr, 0, VC_ROWS - 1);
        if (S.sync && S.split) {
            Win& o = S.win[1 - S.active];
            if (S.split == 1) o.cc = v.cc;
            else o.cr = v.cr;
        }
    }
    // pointing: the arrow keys write a coordinate into the entry (or the asked range)
    void pointMove(int dc, int dr) {
        if (pointFrom < 0) {
            pointFrom = (int)entry.size();
            pc = w().cc;
            pr_ = w().cr;
        }
        pc = std::clamp(pc + dc, 0, VC_COLS - 1);
        pr_ = std::clamp(pr_ + dr, 0, VC_ROWS - 1);
        entry.resize(pointFrom);
        entry += U8(ref(pc, pr_));
    }

    // ============================================================ commands
    void setAsk(const std::string& prompt, std::function<void(char32_t)> onKey) {
        ask = Ask{};
        ask.prompt = prompt;
        ask.onKey = std::move(onKey);
    }
    void askText(const std::string& prompt, const std::u32string& def, std::function<void(const std::string&)> onText, bool point = false) {
        ask = Ask{};
        ask.prompt = prompt;
        ask.text = true;
        ask.buf = def;
        ask.point = point;
        ask.onText = std::move(onText);
        pc = w().cc;
        pr_ = w().cr;
        askPointFrom = -1;
    }
    int askPointFrom = -1;
    void endAsk() { ask = Ask{}; }
    void scCommand() {
        setAsk("Enter A,B,C,D,E,F,G,I,L,M,O,P,Q,R,S,T,U,W,X,Z,/", [this](char32_t c) {
            switch (c) {
                case U'A': status2 = "Arrange (sort): use 1-2-3's /Data Sort (Ctrl+Shift+L, Lotus 1-2-3) on this .WK1"; break;
                case U'C': replicateCmd(); return;   // Copy: references adjusted (asks N or R for each, as Replicate)
                case U'R': replicateCmd(); return;
                case U'L':
                    askText("Load file", U"", [this](const std::string& t) { if (!t.empty()) load(filePath(t)); });
                    return;
                case U'S':
                    askText("Save file", S.path.empty() ? U"" : fromW(fileNameOf(S.path)), [this](const std::string& t) {
                        if (t.empty()) return;
                        std::wstring p = filePath(t);
                        if (fileExists(p) && p != S.path) {
                            setAsk("File exists: C(ancel), O(verwrite)", [this, p](char32_t k) {
                                if (k == U'O' && save(p)) status2 = "Saved " + up(wToUtf8(fileNameOf(p)));
                            });
                            return;
                        }
                        if (save(p)) status2 = "Saved " + up(wToUtf8(fileNameOf(S.path)));
                    });
                    return;
                case U'O': printCmd(); return;
                case U'Q': quitAsk(); return;
                case U'Z':
                    setAsk("Zap: Y(es) to clear the worksheet", [this](char32_t k) {
                        if (k != U'Y') return;
                        sh().clear();
                        S.fmt.clear();
                        for (auto& wv : S.win) wv = Win{};
                        S.split = 0;
                        S.active = 0;
                        S.path.clear();
                        S.dirty = false;
                    });
                    return;
                case U'P': case U'U': status2 = "Protect / Unprotect: every cell can be changed here"; break;
                case U'X': status2 = "eXecute: .XQT command files are not available"; break;
                case U'/': status2 = "Data management (//): not available"; break;
                case U'B': case U'D': case U'E': case U'F': case U'G': case U'I': case U'M': case U'T': case U'W':
                    endAsk();
                    vcCommand(c);
                    return;
                default: break;
            }
            endAsk();
        });
    }
    void command() {
        if (mp) {
            status2 = "Type a command letter: A B C D E F G H I L M N O P Q S T V W X";
            return;
        }
        if (sc) {
            scCommand();
            return;
        }
        setAsk("Command: BCDEFGIMPRSTVW-", [this](char32_t c) { vcCommand(c); });
    }
    void vcCommand(char32_t c) {
        {
            switch (c) {
                case U'B': {
                    Win& v = w();
                    sh().erase(v.cc, v.cr);
                    S.fmt.erase(sheet::Sheet::key(v.cc, v.cr));
                    if (sh().autoCalc) sh().recalc();
                    S.dirty = true;
                    break;
                }
                case U'C':
                    setAsk("Clear: Type Y to confirm", [this](char32_t k) {
                        if (k != U'Y') return;
                        sh().clear();
                        S.fmt.clear();
                        S.gfmt = 'G';
                        for (auto& wv : S.win) wv = Win{};
                        S.split = 0;
                        S.active = 0;
                        S.path.clear();
                        S.dirty = false;
                    });
                    return;
                case U'D': setAsk("Delete: R C", [this](char32_t k) { insDel(false, k); }); return;
                case U'I': setAsk("Insert: R C", [this](char32_t k) { insDel(true, k); }); return;
                case U'E': {
                    Win& v = w();
                    const sheet::Cell* cl = sh().get(v.cc, v.cr);
                    endAsk();
                    if (!cl || cl->kind == sheet::C_EMPTY) return;
                    if (cl->kind == sheet::C_LABEL) {
                        mode = M_LABEL;
                        entry = U8(cl->text);
                    } else {
                        mode = M_VALUE;
                        entry = U8(mp ? lotusToMp(sh().contents(v.cc, v.cr)) : sc ? lotusToSc(sh().contents(v.cc, v.cr)) : fromLotus(sh().contents(v.cc, v.cr)));
                    }
                    pointFrom = -1;
                    return;
                }
                case U'F':
                    setAsk("Format: D G I L R $ *", [this](char32_t k) {
                        if (std::u32string(U"DGILR$*").find(k) == std::u32string::npos) return;
                        Win& v = w();
                        if (k == U'D') S.fmt.erase(sheet::Sheet::key(v.cc, v.cr));
                        else S.fmt[sheet::Sheet::key(v.cc, v.cr)] = (char)k;
                        S.dirty = true;
                    });
                    return;
                case U'G':
                    setAsk("Global: C O R F", [this](char32_t k) {
                        if (k == U'C')
                            askText("Column width", U"", [this](const std::string& t) {
                                int n = std::atoi(t.c_str());
                                if (n < 3 || n > 77) {
                                    error("Width 3 to 77");
                                    return;
                                }
                                sh().globalWidth = n;
                                for (int c = 0; c < VC_COLS; ++c) sh().setWidth(c, 0);
                            });
                        else if (k == U'O') setAsk("Recalc Order: R C", [this](char32_t o) {
                            if (o == U'R' || o == U'C') S.rowOrder = o == U'R';
                        });
                        else if (k == U'R') setAsk("Recalc: A M", [this](char32_t o) {
                            if (o == U'A') {
                                sh().autoCalc = true;
                                sh().recalc();
                            } else if (o == U'M') sh().autoCalc = false;
                        });
                        else if (k == U'F') setAsk("Global Format: D G I L R $ *", [this](char32_t o) {
                            if (std::u32string(U"DGILR$*").find(o) != std::u32string::npos) S.gfmt = o == U'D' ? 'G' : (char)o;
                        });
                    });
                    return;
                case U'M': moveCmd(); return;
                case U'P': printCmd(); return;
                case U'R': replicateCmd(); return;
                case U'S':
                    setAsk("Storage: L S D I Q #", [this](char32_t k) {
                        if (k == U'L')
                            askText("File for Loading", U"", [this](const std::string& t) {
                                std::wstring p = filePath(t);
                                load(p);
                            });
                        else if (k == U'S')
                            askText("File for Saving", S.path.empty() ? U"" : fromW(fileNameOf(S.path)), [this](const std::string& t) {
                                if (t.empty()) return;
                                if (save(filePath(t))) status2 = "Saved " + up(wToUtf8(fileNameOf(S.path)));
                            });
                        else if (k == U'D')
                            askText("File to Delete", U"", [this](const std::string& t) {
                                std::wstring p = filePath(t);
                                setAsk("Type Y to confirm", [this, p](char32_t y) {
                                    if (y == U'Y' && !DeleteFileW(p.c_str())) error("File not found");
                                });
                            });
                        else if (k == U'Q') quitAsk();
                        else if (k == U'I') status2 = "Disk initialized (nothing to do - files are in " + wToUtf8(vcDir()) + ")";
                        else if (k == U'#') status2 = "DIF files are not supported here";
                    });
                    return;
                case U'T':
                    setAsk("Titles: H V B N", [this](char32_t k) {
                        Win& v = w();
                        if (k == U'H' || k == U'B') {
                            v.tTop = v.top;
                            v.tRows = std::max(0, v.cr - v.top + 1);
                        }
                        if (k == U'V' || k == U'B') {
                            v.tLeft = v.left;
                            v.tCols = std::max(0, v.cc - v.left + 1);
                        }
                        if (k == U'N') v.tRows = v.tCols = 0;
                        if (k == U'H' || k == U'B') move(0, 1);
                        if (k == U'V' || k == U'B') move(1, 0);
                    });
                    return;
                case U'V':
                    status2 = "VisiCalc - Software Arts / VisiCorp (a RetroWrite look)";
                    break;
                case U'W':
                    setAsk("Window: H V 1 S U", [this](char32_t k) {
                        Win& v = w();
                        if (k == U'H') {
                            S.split = 1;
                            S.splitAt = std::max(3, v.cr - v.top + 2);
                            S.win[1] = v;
                            S.active = 0;
                        } else if (k == U'V') {
                            S.split = 2;
                            int x = 3;
                            for (int c = v.left; c <= v.cc; ++c) x += colW(c);
                            S.splitAt = x;
                            S.win[1] = v;
                            S.active = 0;
                        } else if (k == U'1') {
                            S.win[0] = S.win[S.active];
                            S.split = 0;
                            S.active = 0;
                        } else if (k == U'S') S.sync = true;
                        else if (k == U'U') S.sync = false;
                    });
                    return;
                case U'-':
                    endAsk();
                    ask.prompt = "Label: Repeating";
                    ask.text = true;
                    ask.onText = [this](const std::string& t) {
                        if (t.empty()) return;
                        Win& v = w();
                        std::string err;
                        sh().enter(v.cc, v.cr, "\\" + t, err);
                        S.dirty = true;
                    };
                    return;
                default: return;
            }
            endAsk();
        }
    }
    std::wstring filePath(const std::string& t) {
        std::wstring p = utf8ToW(t);
        if (p.find_first_of(L"\\/:") == std::wstring::npos) p = (mp ? mpDir() : sc ? scDir() : vcDir()) + L"\\" + p;
        if (extOf(p).empty()) p += mp ? L".SLK" : sc ? L".WK1" : L".VC";
        return p;
    }
    void insDel(bool ins, char32_t k) {
        Win& v = w();
        if (k == U'R') {
            if (ins) sh().insertRows(v.cr, 1);
            else sh().deleteRows(v.cr, 1);
            shiftFmt(true, v.cr, ins ? 1 : -1);
        } else if (k == U'C') {
            if (ins) sh().insertCols(v.cc, 1);
            else sh().deleteCols(v.cc, 1);
            shiftFmt(false, v.cc, ins ? 1 : -1);
        } else return;
        if (sh().autoCalc) sh().recalc();
        S.dirty = true;
    }
    void shiftFmt(bool rows, int at, int d) {
        std::map<uint32_t, char> n;
        for (auto& kv : S.fmt) {
            int c = (int)(kv.first >> 16), r = (int)(kv.first & 0xFFFF);
            int& p = rows ? r : c;
            if (d < 0 && p == at) continue;
            if (p >= at + (d < 0 ? 1 : 0)) p += d;
            n[sheet::Sheet::key(c, r)] = kv.second;
        }
        S.fmt = n;
    }
    // ranges typed or pointed at, "A1...B5"
    void rangeAsk(const std::string& prompt, std::function<void(const sheet::Range&)> done) {
        Win& v = w();
        askText(prompt, U8(ref(v.cc, v.cr)), [this, done](const std::string& t) {
            sheet::Range r;
            if (!parseRange(t, r)) {
                error("Not a range");
                return;
            }
            done(r);
        }, true);
        askPointFrom = 0;
    }
    void moveCmd() {
        Win& v = w();
        int fc = v.cc, fr = v.cr;
        askText("Move: From...To", U8(ref(fc, fr) + "..."), [this, fc, fr](const std::string& t) {
            size_t d = t.find("...");
            int tc, tr;
            if (d == std::string::npos || !parseCoord(t.substr(d + 3), tc, tr)) {
                error("Move: type the target coordinate");
                return;
            }
            // a row (same column) or a column (same row) moves to the target's place
            if (tc == fc && tr != fr) {
                sheet::Range all(0, fr, VC_COLS - 1, fr);
                sh().insertRows(tr > fr ? tr + 1 : tr, 1);
                int src = tr < fr ? fr + 1 : fr;
                sh().move(sheet::Range(0, src, VC_COLS - 1, src), 0, tr > fr ? tr + 1 : tr);
                sh().deleteRows(src, 1);
                (void)all;
            } else if (tr == fr && tc != fc) {
                sh().insertCols(tc > fc ? tc + 1 : tc, 1);
                int src = tc < fc ? fc + 1 : fc;
                sh().move(sheet::Range(src, 0, src, VC_ROWS - 1), tc > fc ? tc + 1 : tc, 0);
                sh().deleteCols(src, 1);
            } else {
                error("Move a row (same column) or a column (same row)");
                return;
            }
            if (sh().autoCalc) sh().recalc();
            S.dirty = true;
        }, true);
        askPointFrom = (int)ask.buf.size();
    }
    // Replicate: source range, target range, then N or R for each reference
    void replicateCmd() {
        rangeAsk("Replicate: Source Range or ENTER", [this](const sheet::Range& src) {
            Win& v = w();
            askText("Replicate: Target Range", U8(ref(v.cc, v.cr)), [this, src](const std::string& t) {
                sheet::Range dst;
                if (!parseRange(t, dst)) {
                    error("Not a range");
                    return;
                }
                startReplicate(src, dst);
            }, true);
            askPointFrom = 0;
        });
    }
    struct RefTok {
        size_t pos, len;
        int c, r;
    };
    std::vector<RefTok> refsIn(const std::string& f) {
        std::vector<RefTok> v;
        bool q = false;
        for (size_t i = 0; i < f.size();) {
            if (f[i] == '"') {
                q = !q;
                ++i;
                continue;
            }
            if (!q && std::isalpha((unsigned char)f[i]) && (i == 0 || !std::isalnum((unsigned char)f[i - 1])) && (i == 0 || f[i - 1] != '@')) {
                size_t j = i;
                while (j < f.size() && std::isalpha((unsigned char)f[j])) ++j;
                size_t k = j;
                while (k < f.size() && std::isdigit((unsigned char)f[k])) ++k;
                int c, r;
                if (k > j && j - i <= 2 && parseCoord(f.substr(i, k - i), c, r)) v.push_back({i, k - i, c, r});
                i = k > i ? k : i + 1;
                continue;
            }
            ++i;
        }
        return v;
    }
    void startReplicate(const sheet::Range& src, const sheet::Range& dst) {
        // the formulas of the source and their references
        struct Item {
            int c, r;
            std::string f;
            std::vector<RefTok> refs;
            std::vector<bool> rel;
        };
        auto items = std::make_shared<std::vector<Item>>();
        for (int r = src.r1; r <= src.r2; ++r)
            for (int c = src.c1; c <= src.c2; ++c) {
                const sheet::Cell* cl = sh().get(c, r);
                Item it{c, r, "", {}, {}};
                if (cl && cl->kind == sheet::C_FORMULA) {
                    it.f = fromLotus(sh().contents(c, r));
                    if (!it.f.empty() && it.f[0] == '+' && it.f.size() > 1 && it.f[1] == '@') it.f = it.f.substr(1);
                    it.refs = refsIn(it.f);
                    it.rel.assign(it.refs.size(), true);
                }
                items->push_back(it);
            }
        auto i = std::make_shared<size_t>(0), k = std::make_shared<size_t>(0);
        auto step = std::make_shared<std::function<void()>>();
        *step = [this, items, i, k, step, src, dst]() {
            while (*i < items->size() && *k >= (*items)[*i].refs.size()) {
                ++*i;
                *k = 0;
            }
            if (*i >= items->size()) {
                doReplicate(src, dst, *items);
                return;
            }
            Item& it = (*items)[*i];
            const RefTok& rt = it.refs[*k];
            pc = it.c;
            pr_ = it.r;
            entry = U8(it.f);
            status2.clear();
            setAsk("N=No Change, R=Relative: " + it.f.substr(0, rt.pos) + "[" + it.f.substr(rt.pos, rt.len) + "]" + it.f.substr(rt.pos + rt.len),
                   [this, items, i, k, step](char32_t c) {
                       if (c != U'N' && c != U'R') {
                           (*step)();
                           return;
                       }
                       (*items)[*i].rel[*k] = c == U'R';
                       ++*k;
                       (*step)();
                   });
        };
        (*step)();
    }
    template <class ItemT>
    void doReplicate(const sheet::Range& src, const sheet::Range& dst, const std::vector<ItemT>& items) {
        endAsk();
        int sc = src.cols(), sr = src.rows();
        // a single source cell fills the target; a row fills downward, a column rightward
        std::string err;
        for (int tr = dst.r1; tr <= dst.r2; tr += (sr == 1 ? 1 : sr))
            for (int tc = dst.c1; tc <= dst.c2; tc += (sc == 1 ? 1 : sc))
                for (auto& it : items) {
                    int c = tc + (it.c - src.c1), r = tr + (it.r - src.r1);
                    if (c == it.c && r == it.r) continue;
                    if (c >= VC_COLS || r >= VC_ROWS) continue;
                    int dc = c - it.c, dr = r - it.r;
                    if (it.f.empty()) {
                        const sheet::Cell* cl = sh().get(it.c, it.r);
                        if (!cl) {
                            sh().erase(c, r);
                            continue;
                        }
                        sh().enter(c, r, sh().contents(it.c, it.r), err);
                    } else {
                        std::string f = it.f;
                        for (int q = (int)it.refs.size() - 1; q >= 0; --q) {
                            if (!it.rel[q]) continue;
                            const auto& rt = it.refs[q];
                            int nc = std::clamp(rt.c + dc, 0, VC_COLS - 1), nr = std::clamp(rt.r + dr, 0, VC_ROWS - 1);
                            f.replace(rt.pos, rt.len, coord(nc, nr));
                        }
                        enterCell(c, r, f, err);
                    }
                    auto fi = S.fmt.find(sheet::Sheet::key(it.c, it.r));
                    if (fi != S.fmt.end()) S.fmt[sheet::Sheet::key(c, r)] = fi->second;
                }
        entry.clear();
        if (sh().autoCalc) sh().recalc();
        S.dirty = true;
    }
    void printCmd() {
        setAsk("Print: File, Printer", [this](char32_t k) {
            if (k != U'F' && k != U'P') return;
            Win& v = w();
            int c0 = v.cc, r0 = v.cr;
            sheet::Range e = sh().extent();
            askText("Print: Lower Right", U8(ref(std::max(e.c2, c0), std::max(e.r2, r0))), [this, k, c0, r0](const std::string& t) {
                int c1, r1;
                if (!parseCoord(t, c1, r1)) {
                    error("Not a coordinate");
                    return;
                }
                std::string out;
                for (int r = r0; r <= r1; ++r) {
                    std::string line;
                    for (int c = c0; c <= c1; ++c) line += cellText(c, r, colW(c));
                    while (!line.empty() && line.back() == ' ') line.pop_back();
                    out += line + "\n";
                }
                if (k == U'P') {
                    Editor* e = A.newDoc();
                    e->insertText(U8(out));
                    e->doc->dirty = false;
                    std::wstring err;
                    if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(err);
                    A.closeDoc(A.curEd);
                } else {
                    askText("File for Printing", U"", [this, out](const std::string& fn) {
                        std::wstring p = utf8ToW(fn);
                        if (p.find_first_of(L"\\/:") == std::wstring::npos) p = vcDir() + L"\\" + p;
                        if (extOf(p).empty()) p += L".PRF";
                        FILE* f = _wfopen(p.c_str(), L"wb");
                        if (!f) {
                            error("Disk error");
                            return;
                        }
                        for (char ch : out) {
                            if (ch == '\n') std::fputc('\r', f);
                            std::fputc(ch, f);
                        }
                        std::fclose(f);
                        status2 = "Printed to " + up(wToUtf8(fileNameOf(p)));
                    });
                }
            }, true);
            askPointFrom = 0;
        });
    }
    void quitAsk() {
        setAsk("Quit: Type Y to confirm", [this](char32_t k) {
            if (k == U'Y') exitCheck();
        });
    }

    // ============================================================ keys
public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU || k.vk == VK_CAPITAL) return;
        eatChar = false;
        msg.clear();
        int dc = 0, dr = 0;
        switch (k.vk) {
            case VK_LEFT: dc = -1; break;
            case VK_RIGHT: dc = 1; break;
            case VK_UP: dr = -1; break;
            case VK_DOWN: dr = 1; break;
            case VK_HOME: break;
        }
        // a question on the prompt line
        if (!ask.prompt.empty()) {
            if (k.vk == VK_ESCAPE || (k.ctrl && k.vk == 'C')) {
                eatChar = true;
                endAsk();
                entry.clear();
                return;
            }
            if (ask.text) {
                if (k.vk == VK_RETURN) {
                    eatChar = true;
                    auto f = ask.onText;
                    std::string t = S8(ask.buf);
                    endAsk();
                    if (f) f(t);
                    return;
                }
                if (k.vk == VK_BACK) {
                    eatChar = true;
                    if (!ask.buf.empty()) ask.buf.pop_back();
                    if (askPointFrom > (int)ask.buf.size()) askPointFrom = (int)ask.buf.size();
                    return;
                }
                if ((dc || dr) && ask.point) {
                    // point at the cell: the coordinate at the end of the text follows
                    if (ask.fresh) {
                        ask.buf.clear();
                        askPointFrom = 0;
                    }
                    ask.fresh = false;
                    if (askPointFrom < 0) askPointFrom = (int)ask.buf.size();
                    pc = std::clamp(pc + dc, 0, VC_COLS - 1);
                    pr_ = std::clamp(pr_ + dr, 0, VC_ROWS - 1);
                    ask.buf.resize(std::min((size_t)askPointFrom, ask.buf.size()));
                    ask.buf += U8(ref(pc, pr_));
                    return;
                }
            }
            return;
        }
        if (mode != M_READY) {
            switch (k.vk) {
                case VK_ESCAPE: eatChar = true; mode = M_READY; entry.clear(); pointFrom = -1; return;
                case VK_RETURN: eatChar = true; commitEntry(); return;
                case VK_BACK:
                    eatChar = true;
                    if (!entry.empty()) entry.pop_back();
                    if (pointFrom > (int)entry.size()) pointFrom = -1;
                    if (entry.empty()) mode = M_READY;
                    return;
            }
            if (dc || dr) {
                if (pointFrom >= 0 || pointable()) {
                    pointMove(dc, dr);
                    return;
                }
                commitEntry();
                if (mode == M_READY) move(dc, dr);
                return;
            }
            return;
        }
        if (dc || dr) {
            move(dc, dr);
            return;
        }
        if (k.vk == VK_HOME) {
            w().cc = w().cr = 0;
            return;
        }
        if (k.vk == VK_PRIOR) {
            move(0, -(H - 5));
            return;
        }
        if (k.vk == VK_NEXT) {
            move(0, H - 5);
            return;
        }
        if (k.vk == FK(1)) {
            status2 = mp ? "A Alpha (text)  V or = Value  B Blank  C Copy  D Delete  E Edit  F Format  G Goto  I Insert  T Transfer  Q Quit"
                    : sc ? "/ commands  = go to  ! recalculate  ; other window  \" text  SUM(A1:A5) formulas"
                         : "/ commands  > go to  ! recalculate  ; other window  \" label  + @ value";
            return;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (c < 32) return;
        if (!ask.prompt.empty()) {
            if (ask.text) {
                if (ask.fresh && c != U'.') {
                    ask.buf.clear();
                    askPointFrom = -1;
                }
                ask.fresh = false;
                ask.buf += c;
                if (c == U'.' && ask.point) askPointFrom = (int)ask.buf.size() + 2;   // after the ...
                if (c == U'.' && ask.point) {
                    ask.buf += U"..";
                    pc = w().cc;
                    pr_ = w().cr;
                }
                return;
            }
            auto f = ask.onKey;
            endAsk();
            if (f) f(upc(c));
            return;
        }
        status2.clear();
        if (mode != M_READY) {
            if (mode == M_VALUE && (c == U'.' || (mp && c == U':')) && pointFrom >= 0) {
                // a range: A1 then . then point at the other end (Multiplan: R1C1:)
                entry += mp ? U":" : U"...";
                pointFrom = (int)entry.size();
                return;
            }
            pointFrom = -1;
            entry += c;
            return;
        }
        if (mp) {
            mpChar(c);
            return;
        }
        switch (c) {
            case U'/': command(); return;
            case U'?':
                if (sc) {
                    status2 = "/ commands  = go to  ! recalculate  ; other window  \" text  SUM(A1:A5) formulas";
                    return;
                }
                break;
            case U'=':
                if (!sc) break;
                [[fallthrough]];
            case U'>':
                askText("Go to: Coordinate", U"", [this](const std::string& t) {
                    int cc, rr;
                    if (!parseCoord(t, cc, rr)) {
                        error("Not a coordinate");
                        return;
                    }
                    w().cc = cc;
                    w().cr = rr;
                });
                return;
            case U'!': sh().recalc(); return;
            case U';':
                if (S.split) S.active = 1 - S.active;
                return;
        }
        if (c == U'"' || std::isalpha((int)(c < 128 ? c : 'a')) || c >= 128) {
            mode = M_LABEL;
            entry.clear();
            if (c != U'"') entry += c;
            pointFrom = -1;
            return;
        }
        if (std::u32string(U"0123456789+-.(@#").find(c) != std::u32string::npos) {
            mode = M_VALUE;
            entry = std::u32string(1, c);
            pointFrom = -1;
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN || mode != M_READY || !ask.prompt.empty() || S.split) return;
        Win& v = w();
        int firstRow = (sc || mp) ? 1 : 4;
        if (y < firstRow || (sc && y >= H - 3) || (mp && y >= H - 4)) return;
        int r = v.top + (y - firstRow);
        if (v.tRows) return;
        int cx = 3;
        for (int c = v.left; c < VC_COLS; ++c) {
            if (x >= cx && x < cx + colW(c)) {
                v.cc = c;
                v.cr = std::clamp(r, 0, VC_ROWS - 1);
                return;
            }
            cx += colW(c);
            if (cx > W) return;
        }
    }
    void onWheel(int lines) override {
        if (mode == M_READY && ask.prompt.empty()) move(0, -lines * 3);
    }
};

}  // namespace

Theme* makeVisiCalcTheme(App& a) { return new VisiCalcTheme(a); }
Theme* makeSuperCalcTheme(App& a) { return new VisiCalcTheme(a, true); }
Theme* makeMultiplanTheme(App& a) { return new VisiCalcTheme(a, false, true); }
