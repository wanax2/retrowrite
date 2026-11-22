// sidekick.cpp - Borland SideKick (1984), the pop-up desk accessory: Ctrl+Alt (the two keys alone,
// as SideKick was called up from any program) or Ctrl-Shift-K opens it over whatever look is on
// the screen. Its main menu: F1 Help, F2 Notepad, F3 Calculator, F4 Calendar (Enter: the
// appointment book of that day), F5 Dialer, F6 ASCII table, F7 Setup; Esc puts it away.
//
// The calculator and the ASCII table paste into the program underneath (P / Enter), the notepad
// can import the screen under SideKick (F4), and the dialer finds phone numbers on that screen.
// Files: %APPDATA%\RetroWrite\SideKick\NOTES.TXT, APPOINT.TXT, PHONE.DIR.
#include <windows.h>
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include "app.h"
#include "look.h"
#include "session.h"

using namespace look;

namespace {

#include "cp437.inc"

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

std::wstring skDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\SideKick";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
bool readFileW(const std::wstring& p, std::string& out) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return false;
    char buf[65536];
    size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}
bool writeFileW(const std::wstring& p, const std::string& d) {
    FILE* f = _wfopen(p.c_str(), L"wb");
    if (!f) return false;
    bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
    return std::fclose(f) == 0 && ok;
}

int jdOf(int y, int m, int d) {
    int a = (14 - m) / 12, yy = y + 4800 - a, mm = m + 12 * a - 3;
    return d + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
}
void ymdOf(int jd, int& y, int& m, int& d) {
    int a = jd + 32044, b = (4 * a + 3) / 146097, c = a - 146097 * b / 4;
    int dd = (4 * c + 3) / 1461, e = c - 1461 * dd / 4, mm = (5 * e + 2) / 153;
    d = e - (153 * mm + 2) / 5 + 1;
    m = mm + 3 - 12 * (mm / 10);
    y = 100 * b + dd - 4800 + mm / 10;
}
int todayJd() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return jdOf(t.wYear, t.wMonth, t.wDay);
}
int daysIn(int y, int m) {
    static const int dm[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return dm[m - 1];
}
const char* kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};

// ================================================================ state
enum Win { SK_OFF = 0, SK_MENU, SK_HELP, SK_NOTE, SK_CALC, SK_CAL, SK_APPT, SK_DIAL, SK_ASCII, SK_SETUP };

struct Sidekick {
    int win = SK_OFF;
    int menuSel = 0;
    std::vector<std::u32string> under;   // the screen under SideKick, as text (for import / the dialer)
    std::u32string msg;
    bool mono = false;
    // notepad
    std::unique_ptr<Editor> note;
    bool noteLoaded = false;
    int noteTop = 0;
    // calculator
    double acc = 0, entry = 0, mem = 0;
    char op = 0;
    bool fresh = true, hasEntry = false, err = false;
    int base = 10;
    std::string entryText = "0";
    // calendar / appointments
    int calJd = 0;
    std::map<int, std::map<int, std::string>> appts;  // jd -> (minutes -> text)
    bool apptLoaded = false;
    int slot = 0, slotTop = 0;
    bool editing = false;
    std::u32string ebuf;
    int ecur = 0;
    // dialer
    std::vector<std::pair<std::string, std::string>> phones;  // name, number
    int dialSel = 0;
    bool dialing = false;
    // ascii
    int asc = 65;
    // setup
};
Sidekick& SK() {
    static Sidekick s;
    return s;
}

// colours
uint8_t cBox() { return SK().mono ? AT(LIGHTGRAY, BLACK) : AT(WHITE, BLUE); }
uint8_t cFrame() { return SK().mono ? AT(WHITE, BLACK) : AT(YELLOW, BLUE); }
uint8_t cHi() { return SK().mono ? AT(BLACK, LIGHTGRAY) : AT(BLUE, LIGHTGRAY); }
uint8_t cKey() { return SK().mono ? AT(WHITE, BLACK) : AT(LIGHTCYAN, BLUE); }
uint8_t cDim() { return SK().mono ? AT(DARKGRAY, BLACK) : AT(LIGHTGRAY, BLUE); }
uint8_t cLcd() { return SK().mono ? AT(BLACK, LIGHTGRAY) : AT(BLACK, GREEN); }

void boxAt(Screen& s, int x, int y, int w, int h, const std::u32string& title) {
    s.fill(x, y, w, h, U' ', cBox());
    s.box(x, y, w, h, cFrame(), true);
    if (!title.empty()) {
        std::u32string t = U" " + title + U" ";
        s.text(x + (w - (int)t.size()) / 2, y, t, cFrame());
    }
    if (!SK().mono) s.shadow(x, y, w, h);
}

// ---------------------------------------------------------------- files
std::wstring notesPath() { return skDir() + L"\\NOTES.TXT"; }
std::wstring apptPath() { return skDir() + L"\\APPOINT.TXT"; }
std::wstring phonePath() { return skDir() + L"\\PHONE.DIR"; }

void loadNote() {
    Sidekick& k = SK();
    if (k.noteLoaded) return;
    k.noteLoaded = true;
    k.note = std::make_unique<Editor>(std::make_shared<Document>());
    std::string t;
    if (readFileW(notesPath(), t)) {
        std::string c;
        for (char ch : t)
            if (ch != '\r' && ch != 0x1A) c += ch;
        if (!c.empty()) k.note->insertText(U8(c));
    } else {
        k.note->insertText(U8("SideKick notepad - this text is NOTES.TXT.\n\nF4 copies the screen under SideKick into the notepad.\n"
                              "Esc saves and returns to the main menu.\n"));
    }
    k.note->docHome(false);
    k.note->doc->dirty = false;
}
void saveNote() {
    Sidekick& k = SK();
    if (!k.note || !k.note->doc->dirty) return;
    std::string t = S8(k.note->doc->text(Pos{}, k.note->doc->end())), o;
    for (char c : t) {
        if (c == '\n') o += '\r';
        o += c;
    }
    if (writeFileW(notesPath(), o)) k.note->doc->dirty = false;
}
void loadAppts() {
    Sidekick& k = SK();
    if (k.apptLoaded) return;
    k.apptLoaded = true;
    std::string t;
    if (!readFileW(apptPath(), t)) return;
    size_t a = 0;
    while (a < t.size()) {
        size_t b = t.find('\n', a);
        std::string l = t.substr(a, b == std::string::npos ? std::string::npos : b - a);
        a = b == std::string::npos ? t.size() : b + 1;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        int y, m, d, hh, mm;
        if (l.size() > 17 && std::sscanf(l.c_str(), "%d-%d-%d %d:%d", &y, &m, &d, &hh, &mm) == 5) k.appts[jdOf(y, m, d)][hh * 60 + mm] = l.substr(17);
    }
}
void saveAppts() {
    std::string o = "; SideKick appointments: YYYY-MM-DD HH:MM text\r\n";
    for (auto& day : SK().appts)
        for (auto& sl : day.second) {
            if (sl.second.empty()) continue;
            int y, m, d;
            ymdOf(day.first, y, m, d);
            char b[40];
            std::snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d ", y, m, d, sl.first / 60, sl.first % 60);
            o += b + sl.second + "\r\n";
        }
    writeFileW(apptPath(), o);
}
void loadPhones() {
    Sidekick& k = SK();
    k.phones.clear();
    std::string t;
    if (!readFileW(phonePath(), t)) {
        t = "; SideKick phone directory: a name, then the number\r\n"
            "Office (example)             (555) 010-1234\r\n"
            "Home (example)               (555) 010-5678\r\n";
        writeFileW(phonePath(), t);
    }
    size_t a = 0;
    while (a < t.size()) {
        size_t b = t.find('\n', a);
        std::string l = t.substr(a, b == std::string::npos ? std::string::npos : b - a);
        a = b == std::string::npos ? t.size() : b + 1;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.empty() || l[0] == ';') continue;
        // the number: from the first digit or ( that begins a run of phone characters to the end
        size_t p = l.find_first_of("(0123456789+");
        while (p != std::string::npos && p > 0 && l[p - 1] != ' ') p = l.find_first_of("(0123456789+", p + 1);
        std::string name = p == std::string::npos ? l : l.substr(0, p), num = p == std::string::npos ? "" : l.substr(p);
        while (!name.empty() && name.back() == ' ') name.pop_back();
        k.phones.push_back({name, num});
    }
}
// phone numbers on the screen under SideKick
std::vector<std::string> screenNumbers() {
    std::vector<std::string> r;
    for (const auto& line : SK().under) {
        std::string l = S8(line);
        for (size_t i = 0; i < l.size(); ++i) {
            if (!(std::isdigit((unsigned char)l[i]) || l[i] == '(')) continue;
            size_t j = i;
            int digits = 0;
            while (j < l.size() && (std::isdigit((unsigned char)l[j]) || l[j] == '-' || l[j] == '(' || l[j] == ')' || l[j] == ' ' || l[j] == '.')) {
                if (std::isdigit((unsigned char)l[j])) ++digits;
                ++j;
            }
            if (digits >= 7 && digits <= 15) {
                std::string n = l.substr(i, j - i);
                while (!n.empty() && (n.back() == ' ' || n.back() == '-' || n.back() == '.')) n.pop_back();
                r.push_back(n);
            }
            i = j;
        }
    }
    return r;
}

// ---------------------------------------------------------------- the calculator
std::string fmtNum(double v, int base) {
    if (std::isnan(v) || std::isinf(v)) return "Error";
    if (base == 10) {
        char b[64];
        std::snprintf(b, sizeof b, "%.12g", v);
        return b;
    }
    long long n = (long long)std::llround(v);
    unsigned long long u = (unsigned long long)n;
    if (n < 0) u = (unsigned long long)n & 0xFFFFFFFFull;
    std::string o;
    if (u == 0) o = "0";
    while (u) {
        int dgt = (int)(u % (unsigned)base);
        o.insert(o.begin(), (char)(dgt < 10 ? '0' + dgt : 'A' + dgt - 10));
        u /= (unsigned)base;
    }
    return o;
}
double parseNum(const std::string& t, int base) {
    if (base == 10) return std::atof(t.c_str());
    return (double)std::strtoll(t.c_str(), nullptr, base);
}
void calcApply() {
    Sidekick& k = SK();
    double e = k.hasEntry ? parseNum(k.entryText, k.base) : k.acc;
    switch (k.op) {
        case '+': k.acc += e; break;
        case '-': k.acc -= e; break;
        case '*': k.acc *= e; break;
        case '/':
            if (e == 0) k.err = true;
            else k.acc /= e;
            break;
        default: k.acc = e; break;
    }
    if (k.base != 10) k.acc = (double)std::llround(k.acc);
    k.hasEntry = false;
    k.entryText = fmtNum(k.acc, k.base);
}
void calcKey(char32_t c) {
    Sidekick& k = SK();
    char u = (char)(c < 128 ? std::toupper((int)c) : 0);
    bool digit = (u >= '0' && u <= '9' && (u - '0') < k.base) || (k.base == 16 && u >= 'A' && u <= 'F');
    if (k.err && u != 'C') return;
    if (digit || (u == '.' && k.base == 10)) {
        if (!k.hasEntry) {
            k.entryText = u == '.' ? "0." : "";
            k.hasEntry = true;
        }
        if (u == '.' && k.entryText.find('.') != std::string::npos) return;
        if (k.entryText == "0" && u != '.') k.entryText.clear();
        if (k.entryText.size() < 16) k.entryText += u;
        return;
    }
    switch (u) {
        case '+':
        case '-':
        case '*':
        case '/':
            if (k.hasEntry || k.op == 0) calcApply();
            k.op = u;
            return;
        case '=':
        case '\r':
            calcApply();
            k.op = 0;
            return;
        case 'C':
            k.acc = 0;
            k.op = 0;
            k.hasEntry = false;
            k.err = false;
            k.entryText = "0";
            return;
        case 'E':
            k.hasEntry = false;
            k.entryText = "0";
            return;
        case '%':
            if (k.hasEntry) {
                k.entryText = fmtNum(k.acc * parseNum(k.entryText, k.base) / 100, k.base);
            }
            return;
        case 'M':
            k.mem += k.hasEntry ? parseNum(k.entryText, k.base) : k.acc;
            k.msg = U("Added to memory");
            return;
        case 'R':
            k.entryText = fmtNum(k.mem, k.base);
            k.hasEntry = true;
            return;
        default: return;
    }
}
void calcBase(int b) {
    Sidekick& k = SK();
    double v = k.hasEntry ? parseNum(k.entryText, k.base) : k.acc;
    k.base = b;
    k.acc = b == 10 ? v : (double)std::llround(v);
    k.hasEntry = false;
    k.entryText = fmtNum(k.acc, b);
}

// ---------------------------------------------------------------- paste into the program underneath
void pasteText(const std::u32string& t) {
    SK().win = SK_OFF;
    for (char32_t c : t) {
        if (c == U'\n') {
            Key k;
            k.vk = VK_RETURN;
            gApp->keyIn(k);
            gApp->charIn(U'\r');
            continue;
        }
        gApp->charIn(c);
    }
}

// ================================================================ hooks
void capture(Screen& s) {
    Sidekick& k = SK();
    k.under.clear();
    for (int y = 0; y < s.h; ++y) {
        std::u32string l;
        for (int x = 0; x < s.w; ++x) l += s.c[(size_t)y * s.w + x].ch;
        while (!l.empty() && l.back() == U' ') l.pop_back();
        k.under.push_back(l);
    }
}

bool active() { return SK().win != SK_OFF; }

void open() {
    Sidekick& k = SK();
    k.win = SK_MENU;
    k.under.clear();  // taken on the next draw, before SideKick paints
    k.mono = gApp->opt("sidekick.mono", 0) != 0;
}

void drawMenu(Screen& s) {
    Sidekick& k = SK();
    static const char* items[][2] = {{"F1", "Help"}, {"F2", "Notepad"}, {"F3", "Calculator"}, {"F4", "Calendar"},
                                     {"F5", "Dialer"}, {"F6", "ASCII table"}, {"F7", "Setup"}};
    int w = 26, h = 12, x = 2, y = 1;
    boxAt(s, x, y, w, h, U("SideKick"));
    for (int i = 0; i < 7; ++i) {
        bool on = i == k.menuSel && k.win == SK_MENU;
        uint8_t at = on ? cHi() : cBox();
        s.fill(x + 1, y + 2 + i, w - 2, 1, U' ', at);
        s.text(x + 3, y + 2 + i, items[i][0], on ? at : cKey());
        s.text(x + 8, y + 2 + i, items[i][1], at);
    }
    s.text(x + 3, y + h - 2, "Esc puts SideKick away", cDim());
    if (!k.msg.empty()) {
        s.fill(0, s.h - 1, s.w, 1, U' ', cHi());
        s.text(1, s.h - 1, k.msg, cHi(), s.w - 2);
    }
}

void drawHelp(Screen& s) {
    const char* lines[] = {
        "SideKick - the desk accessory",
        "",
        "Ctrl+Alt (the two keys alone) or Ctrl-Shift-K calls SideKick up",
        "over any look; Esc puts it away (or goes back to the main menu).",
        "",
        "F2 Notepad     a text editor on NOTES.TXT. F4 copies the screen",
        "               under SideKick into it. Esc saves.",
        "F3 Calculator  + - * / = (Enter), C clear, E clear entry, % , M adds",
        "               to memory, R recalls; Alt-D decimal, Alt-H hex,",
        "               Alt-B binary. P pastes the result into the program.",
        "F4 Calendar    arrows move, PgUp/PgDn months; Enter opens that",
        "               day's appointments (type next to a time, Enter keeps",
        "               it, Del clears it).",
        "F5 Dialer      numbers from PHONE.DIR and from the screen under",
        "               SideKick; Enter dials it with the modem set up in",
        "               the communications looks (Alt-S there).",
        "F6 ASCII table arrows choose; Enter pastes the character.",
        "F7 Setup       colour or monochrome windows.",
        "",
        "Press any key to return.",
        nullptr};
    int w = 74, h = 22, x = (s.w - w) / 2, y = 1;
    boxAt(s, x, y, w, h, U("Help"));
    for (int i = 0; lines[i]; ++i) s.text(x + 3, y + 1 + i, lines[i], i == 0 ? cFrame() : cBox(), w - 5);
}

void drawNote(Screen& s) {
    Sidekick& k = SK();
    loadNote();
    int w = std::min(s.w - 6, 72), h = std::min(s.h - 4, 18), x = (s.w - w) / 2 + 3, y = 3;
    boxAt(s, x, y, w, h, U("Notepad: NOTES.TXT"));
    Editor& e = *k.note;
    e.lp.wrap = true;
    e.lp.width = std::max(10, w - 3);
    e.lp.tab = 8;
    e.lp.linesPerPage = 0;
    e.lp.showPageLines = false;
    // a minimal drawText: wrap lines of the document into the box
    e.ensureLayout();
    int rows = h - 3;
    int curLine = e.lay.lineOf(e.cur);
    if (curLine < k.noteTop) k.noteTop = curLine;
    if (curLine >= k.noteTop + rows) k.noteTop = curLine - rows + 1;
    std::vector<RowCell> cells;
    for (int r = 0; r < rows; ++r) {
        int li = k.noteTop + r;
        if (li >= (int)e.lay.lines.size()) break;
        e.lay.rowCells(*e.doc, li, cells);
        for (int c = 0; c < (int)cells.size() && c < w - 3; ++c) {
            char32_t ch = cells[c].ch;
            if (ch == U'\t' || ch == U'\n' || ch < 32) ch = U' ';
            s.put(x + 2 + c, y + 1 + r, ch, cBox());
        }
    }
    int cy = curLine, cx = e.lay.colOf(*e.doc, e.cur);
    s.curX = x + 2 + std::min(cx, w - 4);
    s.curY = y + 1 + (cy - k.noteTop);
    s.curOn = true;
    s.curBlock = e.overwrite;
    std::u32string st2 = U("Line ") + itou(e.cur.p + 1) + U("  Col ") + itou(e.curCol() + 1) + U("   F4 import screen   Esc save + exit");
    s.text(x + 2, y + h - 1, st2, cFrame(), w - 4);
}

void drawCalc(Screen& s) {
    Sidekick& k = SK();
    int w = 30, h = 15, x = s.w - w - 4, y = 2;
    boxAt(s, x, y, w, h, U("Calculator"));
    std::string base = k.base == 10 ? "Dec" : k.base == 16 ? "Hex" : "Bin";
    std::string disp = k.err ? "Error" : k.entryText;
    s.fill(x + 2, y + 2, w - 4, 1, U' ', cLcd());
    int dx = x + w - 3 - (int)disp.size();
    s.text(std::max(x + 2, dx), y + 2, disp.c_str(), cLcd(), w - 4);
    s.text(x + 2, y + 3, (base + (k.op ? std::string("   ") + k.op : std::string()) + (k.mem != 0 ? "   M" : "")).c_str(), cDim());
    const char* pad[] = {"  7   8   9   /", "  4   5   6   *", "  1   2   3   -", "  0   .   =   +"};
    for (int i = 0; i < 4; ++i) s.text(x + 4, y + 5 + i, pad[i], cKey());
    s.text(x + 2, y + 10, "C clear  E entry  % M R", cBox());
    s.text(x + 2, y + 11, "Alt-D/H/B  dec hex bin", cBox());
    s.text(x + 2, y + 12, "P paste   Esc return", cBox());
}

void drawCal(Screen& s) {
    Sidekick& k = SK();
    loadAppts();
    if (!k.calJd) k.calJd = todayJd();
    int y0, m0, d0;
    ymdOf(k.calJd, y0, m0, d0);
    int w = 32, h = 13, x = s.w - w - 4, y = 2;
    boxAt(s, x, y, w, h, U8(std::string(kMonths[m0 - 1]) + " " + std::to_string(y0)));
    s.text(x + 3, y + 1, "Su  Mo  Tu  We  Th  Fr  Sa", cFrame());
    int first = jdOf(y0, m0, 1), wd = (first + 1) % 7, nd = daysIn(y0, m0), today = todayJd();
    for (int d = 1; d <= nd; ++d) {
        int cell = wd + d - 1, jd = first + d - 1;
        int cx = x + 3 + (cell % 7) * 4, cy = y + 3 + cell / 7;
        char b[4];
        std::snprintf(b, sizeof b, "%2d", d);
        bool has = k.appts.count(jd) && !k.appts[jd].empty();
        uint8_t at = jd == k.calJd ? cHi() : jd == today ? cFrame() : has ? cKey() : cBox();
        s.text(cx, cy, b, at);
        if (has && jd != k.calJd) s.put(cx + 2, cy, U'•', cKey());
    }
    s.text(x + 2, y + h - 2, "Enter: appointments", cDim());
}

void drawAppt(Screen& s) {
    Sidekick& k = SK();
    int y0, m0, d0;
    ymdOf(k.calJd, y0, m0, d0);
    static const char* dn[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    int w = std::min(s.w - 8, 60), h = std::min(s.h - 3, 20), x = (s.w - w) / 2, y = 1;
    std::string title = std::string("Appointments  ") + dn[(k.calJd + 1) % 7] + ", " + kMonths[m0 - 1] + " " + std::to_string(d0) + ", " +
                        std::to_string(y0);
    boxAt(s, x, y, w, h, U8(title));
    int rows = h - 3;
    const int nSlots = 28;  // 8:00 AM .. 9:30 PM, half hours
    if (k.slot < k.slotTop) k.slotTop = k.slot;
    if (k.slot >= k.slotTop + rows) k.slotTop = k.slot - rows + 1;
    auto& day = k.appts[k.calJd];
    for (int i = 0; i < rows && k.slotTop + i < nSlots; ++i) {
        int sl = k.slotTop + i, min = 8 * 60 + sl * 30;
        int hh = min / 60;
        char t[16];
        std::snprintf(t, sizeof t, "%2d:%02d %s", hh % 12 == 0 ? 12 : hh % 12, min % 60, hh < 12 ? "am" : "pm");
        bool on = sl == k.slot;
        int yy = y + 1 + i;
        s.text(x + 2, yy, t, cKey());
        std::u32string v = U8(day.count(min) ? day[min] : std::string());
        if (on && k.editing) v = k.ebuf;
        uint8_t at = on ? cHi() : cBox();
        s.fill(x + 11, yy, w - 13, 1, U' ', at);
        s.text(x + 11, yy, v, at, w - 13);
        if (on && k.editing) {
            s.curX = x + 11 + std::min(k.ecur, w - 14);
            s.curY = yy;
            s.curOn = true;
            s.curBlock = false;
        }
    }
    s.text(x + 2, y + h - 1, " type, Enter keeps, Del clears, Esc: calendar ", cFrame(), w - 4);
}

void drawDial(Screen& s) {
    Sidekick& k = SK();
    std::vector<std::string> scr = screenNumbers();
    int n = (int)k.phones.size() + (int)scr.size();
    int w = 56, h = std::min(s.h - 4, std::max(8, n + 5)), x = (s.w - w) / 2, y = 3;
    boxAt(s, x, y, w, h, U("Phone Dialer"));
    k.dialSel = std::clamp(k.dialSel, 0, std::max(0, n - 1));
    int rows = h - 4;
    int top = std::max(0, k.dialSel - rows + 1);
    for (int i = 0; i < rows && top + i < n; ++i) {
        int idx = top + i;
        std::string name, num;
        if (idx < (int)k.phones.size()) {
            name = k.phones[idx].first;
            num = k.phones[idx].second;
        } else {
            name = "(on the screen)";
            num = scr[idx - k.phones.size()];
        }
        bool on = idx == k.dialSel;
        uint8_t at = on ? cHi() : cBox();
        s.fill(x + 1, y + 1 + i, w - 2, 1, U' ', at);
        s.text(x + 2, y + 1 + i, U8(name), at, 30);
        s.text(x + 34, y + 1 + i, U8(num), at, w - 36);
    }
    if (n == 0) s.text(x + 2, y + 1, "(no numbers: edit PHONE.DIR in the SideKick folder)", cDim(), w - 4);
    s.text(x + 2, y + h - 2, k.dialing ? "Dialing... pick up the phone, then press a key" : "Enter dials   Esc returns", k.dialing ? cFrame() : cDim(), w - 4);
}

void drawAscii(Screen& s) {
    Sidekick& k = SK();
    int w = 54, h = 21, x = (s.w - w) / 2, y = 1;
    boxAt(s, x, y, w, h, U("ASCII Table"));
    for (int r = 0; r < 16; ++r)
        for (int c = 0; c < 16; ++c) {
            int code = r * 16 + c;
            char32_t ch = kCp437[code];
            if (code == 0) ch = U' ';
            bool on = code == k.asc;
            s.put(x + 3 + c * 3, y + 2 + r, ch, on ? cHi() : cBox());
            if (on) {
                s.put(x + 2 + c * 3, y + 2 + r, U' ', cHi());
                s.put(x + 4 + c * 3, y + 2 + r, U' ', cHi());
            }
        }
    char b[64];
    std::snprintf(b, sizeof b, " %3d  %02Xh  %s ", k.asc, k.asc, k.asc < 32 ? "control" : "");
    s.text(x + 2, y + h - 2, b, cFrame());
    s.text(x + 24, y + h - 2, "Enter pastes  Esc returns", cDim());
}

void drawSetup(Screen& s) {
    Sidekick& k = SK();
    int w = 40, h = 7, x = (s.w - w) / 2, y = 6;
    boxAt(s, x, y, w, h, U("Setup"));
    s.text(x + 3, y + 2, U("Windows: ") + (k.mono ? U("monochrome") : U("colour")), cBox());
    s.text(x + 3, y + 4, "Space switches   Esc returns", cDim());
}

void draw(Screen& s) {
    Sidekick& k = SK();
    if (k.under.empty()) capture(s);
    s.curOn = false;
    if (k.win == SK_MENU || k.win == SK_CALC || k.win == SK_CAL) drawMenu(s);
    switch (k.win) {
        case SK_HELP: drawHelp(s); break;
        case SK_NOTE: drawNote(s); break;
        case SK_CALC: drawCalc(s); break;
        case SK_CAL: drawCal(s); break;
        case SK_APPT: drawAppt(s); break;
        case SK_DIAL: drawDial(s); break;
        case SK_ASCII: drawAscii(s); break;
        case SK_SETUP: drawSetup(s); break;
        default: break;
    }
}

void openWin(int w) {
    Sidekick& k = SK();
    k.msg.clear();
    if (w == SK_DIAL) {
        loadPhones();
        k.dialSel = 0;
    }
    if (w == SK_CAL && !k.calJd) k.calJd = todayJd();
    k.win = w;
}

void stopDial() {
    Sidekick& k = SK();
    if (!k.dialing) return;
    k.dialing = false;
    Session::get().hangup();
}

int key(const Key& kk) {
    Sidekick& k = SK();
    if (k.win == SK_OFF) {
        if (kk.ctrl && kk.shift && !kk.alt && kk.vk == 'K') {
            open();
            return 1;
        }
        return 0;
    }
    // F-keys switch windows from anywhere
    if (!kk.ctrl && !kk.alt && kk.vk >= FK(1) && kk.vk <= FK(7) && !(k.win == SK_APPT && k.editing)) {
        if (k.win == SK_NOTE) saveNote();
        if (kk.vk == FK(4) && k.win == SK_NOTE) {  // F4 in the notepad imports the screen
            std::u32string t;
            for (const auto& l : k.under) t += l + U"\n";
            k.note->insertText(t);
            return 1;
        }
        static const int map[] = {SK_HELP, SK_NOTE, SK_CALC, SK_CAL, SK_DIAL, SK_ASCII, SK_SETUP};
        openWin(map[kk.vk - FK(1)]);
        k.menuSel = kk.vk - FK(1);
        return 1;
    }
    switch (k.win) {
        case SK_MENU:
            switch (kk.vk) {
                case VK_ESCAPE: k.win = SK_OFF; return 1;
                case VK_UP: k.menuSel = (k.menuSel + 6) % 7; return 1;
                case VK_DOWN: k.menuSel = (k.menuSel + 1) % 7; return 1;
                case VK_RETURN: {
                    static const int map[] = {SK_HELP, SK_NOTE, SK_CALC, SK_CAL, SK_DIAL, SK_ASCII, SK_SETUP};
                    openWin(map[k.menuSel]);
                    return 1;
                }
                default: return 1;
            }
        case SK_HELP: k.win = SK_MENU; return 1;
        case SK_SETUP:
            if (kk.vk == VK_SPACE || kk.vk == VK_RETURN) {
                k.mono = !k.mono;
                gApp->setOpt("sidekick.mono", k.mono ? 1 : 0);
                return 1;
            }
            if (kk.vk == VK_ESCAPE) k.win = SK_MENU;
            return 1;
        case SK_NOTE: {
            Editor& e = *k.note;
            if (kk.vk == VK_ESCAPE) {
                saveNote();
                k.win = SK_MENU;
                return 1;
            }
            if (kk.vk == FK(4)) {  // (handled above: never reached)
                return 1;
            }
            if (kk.ctrl) {
                switch (kk.vk) {
                    case 'Y': e.delLine(); return 1;
                    case VK_LEFT: e.wordLeft(false); return 1;
                    case VK_RIGHT: e.wordRight(false); return 1;
                    case VK_HOME: e.docHome(false); return 1;
                    case VK_END: e.docEnd(false); return 1;
                    case 'S': e.left(false); return 1;   // the WordStar diamond
                    case 'D': e.right(false); return 1;
                    case 'E': e.up(false); return 1;
                    case 'X': e.down(false); return 1;
                    case 'A': e.wordLeft(false); return 1;
                    case 'F': e.wordRight(false); return 1;
                    case 'G': e.del(); return 1;
                    case 'T': e.delWordRight(); return 1;
                    default: return 1;
                }
            }
            switch (kk.vk) {
                case VK_LEFT: e.left(false); break;
                case VK_RIGHT: e.right(false); break;
                case VK_UP: e.up(false); break;
                case VK_DOWN: e.down(false); break;
                case VK_HOME: e.lineHome(false); break;
                case VK_END: e.lineEnd(false); break;
                case VK_PRIOR: e.pageUp(12, false); break;
                case VK_NEXT: e.pageDown(12, false); break;
                case VK_RETURN: e.newline(); return 1;
                case VK_BACK: e.backspace(); return 1;
                case VK_DELETE: e.del(); break;
                case VK_INSERT: e.overwrite = !e.overwrite; break;
                case VK_TAB: e.typeChar(U'\t'); return 1;
                default: return 2;  // a character: let WM_CHAR come
            }
            return 1;
        }
        case SK_CALC:
            if (kk.vk == VK_ESCAPE) {
                k.win = SK_MENU;
                return 1;
            }
            if (kk.alt && (kk.vk == 'D' || kk.vk == 'H' || kk.vk == 'B')) {
                calcBase(kk.vk == 'D' ? 10 : kk.vk == 'H' ? 16 : 2);
                return 1;
            }
            if (kk.vk == VK_RETURN) {
                calcKey(U'=');
                return 1;
            }
            if (kk.vk == VK_BACK) {
                if (k.hasEntry && !k.entryText.empty()) {
                    k.entryText.pop_back();
                    if (k.entryText.empty()) k.entryText = "0";
                }
                return 1;
            }
            if (kk.vk == VK_DELETE) {
                calcKey(U'E');
                return 1;
            }
            return 2;
        case SK_CAL: {
            int y, m, d;
            ymdOf(k.calJd, y, m, d);
            auto months = [&](int n) {
                int t = y * 12 + (m - 1) + n;
                int ny = t / 12, nm = t % 12 + 1;
                k.calJd = jdOf(ny, nm, std::min(d, daysIn(ny, nm)));
            };
            switch (kk.vk) {
                case VK_ESCAPE: k.win = SK_MENU; return 1;
                case VK_LEFT: --k.calJd; return 1;
                case VK_RIGHT: ++k.calJd; return 1;
                case VK_UP: k.calJd -= 7; return 1;
                case VK_DOWN: k.calJd += 7; return 1;
                case VK_PRIOR: months(-1); return 1;
                case VK_NEXT: months(1); return 1;
                case VK_HOME: k.calJd = todayJd(); return 1;
                case VK_RETURN:
                    k.win = SK_APPT;
                    k.slot = 2;  // 9:00
                    k.editing = false;
                    return 1;
                default: return 1;
            }
        }
        case SK_APPT: {
            auto& day = k.appts[k.calJd];
            int min = 8 * 60 + k.slot * 30;
            if (k.editing) {
                switch (kk.vk) {
                    case VK_ESCAPE: k.editing = false; return 1;
                    case VK_RETURN:
                    case VK_UP:
                    case VK_DOWN: {
                        std::string t = S8(k.ebuf);
                        while (!t.empty() && t.back() == ' ') t.pop_back();
                        if (t.empty()) day.erase(min);
                        else day[min] = t;
                        saveAppts();
                        k.editing = false;
                        if (kk.vk == VK_UP && k.slot > 0) --k.slot;
                        if (kk.vk == VK_DOWN && k.slot < 27) ++k.slot;
                        return 1;
                    }
                    case VK_LEFT: if (k.ecur > 0) --k.ecur; return 1;
                    case VK_RIGHT: if (k.ecur < (int)k.ebuf.size()) ++k.ecur; return 1;
                    case VK_HOME: k.ecur = 0; return 1;
                    case VK_END: k.ecur = (int)k.ebuf.size(); return 1;
                    case VK_BACK: if (k.ecur > 0) k.ebuf.erase(--k.ecur, 1); return 1;
                    case VK_DELETE: if (k.ecur < (int)k.ebuf.size()) k.ebuf.erase(k.ecur, 1); return 1;
                    default: return 2;
                }
            }
            switch (kk.vk) {
                case VK_ESCAPE: k.win = SK_CAL; return 1;
                case VK_UP: if (k.slot > 0) --k.slot; return 1;
                case VK_DOWN: if (k.slot < 27) ++k.slot; return 1;
                case VK_PRIOR: --k.calJd; return 1;  // the day before / after
                case VK_NEXT: ++k.calJd; return 1;
                case VK_DELETE:
                    day.erase(min);
                    saveAppts();
                    return 1;
                case VK_RETURN:
                case FK(2):
                    k.editing = true;
                    k.ebuf = U8(day.count(min) ? day[min] : std::string());
                    k.ecur = (int)k.ebuf.size();
                    return 1;
                default: return 2;
            }
        }
        case SK_DIAL: {
            if (k.dialing) {
                stopDial();
                return 1;
            }
            int n = (int)k.phones.size() + (int)screenNumbers().size();
            switch (kk.vk) {
                case VK_ESCAPE: k.win = SK_MENU; return 1;
                case VK_UP: if (k.dialSel > 0) --k.dialSel; return 1;
                case VK_DOWN: if (k.dialSel < n - 1) ++k.dialSel; return 1;
                case VK_RETURN: {
                    if (n == 0) return 1;
                    std::string num;
                    if (k.dialSel < (int)k.phones.size()) num = k.phones[k.dialSel].second;
                    else num = screenNumbers()[k.dialSel - k.phones.size()];
                    std::string digits;
                    for (char c : num)
                        if (std::isdigit((unsigned char)c) || c == ',' || c == '*' || c == '#') digits += c;
                    Session& S = Session::get();
                    S.init(gApp->hwnd);
                    if (S.online() || S.dialing()) {
                        k.msg = U("The modem is in use by the communications looks");
                        return 1;
                    }
                    // a voice call: dial, and the caller picks up the handset
                    S.dialAddress(digits + ";", "Modem");
                    k.dialing = true;
                    return 1;
                }
                default: return 1;
            }
        }
        case SK_ASCII:
            switch (kk.vk) {
                case VK_ESCAPE: k.win = SK_MENU; return 1;
                case VK_LEFT: k.asc = (k.asc + 255) % 256; return 1;
                case VK_RIGHT: k.asc = (k.asc + 1) % 256; return 1;
                case VK_UP: k.asc = (k.asc + 240) % 256; return 1;
                case VK_DOWN: k.asc = (k.asc + 16) % 256; return 1;
                case VK_RETURN: {
                    char32_t c = kCp437[k.asc];
                    if (k.asc >= 32 || k.asc == 0) pasteText(std::u32string(1, c ? c : U' '));
                    return 1;
                }
                default: return 1;
            }
        default: return 1;
    }
}

bool ch(char32_t c) {
    Sidekick& k = SK();
    switch (k.win) {
        case SK_NOTE:
            if (c >= 32) k.note->typeChar(c);
            return true;
        case SK_CALC:
            if (c == U'p' || c == U'P') {
                pasteText(U8(k.err ? std::string("0") : k.entryText));
                return true;
            }
            calcKey(c);
            return true;
        case SK_APPT:
            if (c < 32) return true;
            if (!k.editing) {
                k.editing = true;
                int min = 8 * 60 + k.slot * 30;
                auto& day = k.appts[k.calJd];
                k.ebuf = U8(day.count(min) ? day[min] : std::string());
                k.ecur = (int)k.ebuf.size();
            }
            k.ebuf.insert(k.ebuf.begin() + k.ecur++, c);
            return true;
        default: return true;
    }
}

OverlayReg gReg({active, key, ch, draw});

}  // namespace

// Ctrl+Alt tapped alone (main.cpp): SideKick comes up, or goes away
void sidekickToggle() {
    Sidekick& k = SK();
    if (k.win == SK_OFF) open();
    else {
        if (k.win == SK_NOTE) saveNote();
        k.win = SK_OFF;
    }
}
