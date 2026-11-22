// agfile.cpp - the Agenda engine; see agenda.h
#include "agenda.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace ag {

// ================================================================ strings
std::string lowerS(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return s;
}
std::string trimS(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}
int u8count(const std::string& s) {
    int n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}
std::vector<std::pair<size_t, size_t>> wrapText(const std::string& s, int width) {
    std::vector<std::pair<size_t, size_t>> out;
    if (width < 1) width = 1;
    size_t i = 0, n = s.size();
    if (n == 0) {
        out.push_back({0, 0});
        return out;
    }
    while (i < n) {
        // take up to width characters
        size_t j = i, lastSpace = std::string::npos;
        int cnt = 0;
        while (j < n && cnt < width) {
            if (s[j] == '\n') break;
            if (s[j] == ' ') lastSpace = j;
            size_t k = j + 1;
            while (k < n && ((unsigned char)s[k] & 0xC0) == 0x80) ++k;
            j = k;
            ++cnt;
        }
        if (j < n && s[j] == '\n') {
            out.push_back({i, j - i});
            i = j + 1;
            if (i == n) out.push_back({n, 0});
            continue;
        }
        if (j >= n) {
            out.push_back({i, n - i});
            break;
        }
        if (s[j] == ' ') {  // breaks exactly at a space
            out.push_back({i, j - i});
            i = j + 1;
            continue;
        }
        if (lastSpace != std::string::npos && lastSpace > i) {
            out.push_back({i, lastSpace - i});
            i = lastSpace + 1;
        } else {
            out.push_back({i, j - i});
            i = j;
        }
    }
    return out;
}

// ================================================================ dates
int julian(int y, int m, int d) {
    if (m < 1 || m > 12 || d < 1 || y < 1 || y > 9999) return 0;
    if (d > daysInMonth(y, m)) return 0;
    int a = (14 - m) / 12, yy = y + 4800 - a, mm = m + 12 * a - 3;
    return d + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
}
void fromJulian(int jd, int& y, int& m, int& d) {
    int a = jd + 32044, b = (4 * a + 3) / 146097, c = a - 146097 * b / 4;
    int dd = (4 * c + 3) / 1461, e = c - 1461 * dd / 4, mm = (5 * e + 2) / 153;
    d = e - (153 * mm + 2) / 5 + 1;
    m = mm + 3 - 12 * (mm / 10);
    y = 100 * b + dd - 4800 + mm / 10;
}
int weekday(int jd) { return (jd + 1) % 7; }
int daysInMonth(int y, int m) {
    static const int dm[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return (m >= 1 && m <= 12) ? dm[m - 1] : 30;
}
int addMonths(int jd, int n) {
    int y, m, d;
    fromJulian(jd, y, m, d);
    int t = y * 12 + (m - 1) + n;
    y = t / 12;
    m = t % 12 + 1;
    d = std::min(d, daysInMonth(y, m));
    return julian(y, m, d);
}
static const char* kMon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char* kDay[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
std::string fmtTime(int min) {
    if (min < 0) return "";
    int h = min / 60, mm = min % 60;
    char b[16];
    std::snprintf(b, sizeof b, "%d:%02d%s", h % 12 == 0 ? 12 : h % 12, mm, h < 12 ? "am" : "pm");
    return b;
}
std::string fmtWhen(const When& w, int style) {
    if (w.jd == 0) return "";
    int y, m, d;
    fromJulian(w.jd, y, m, d);
    char b[48];
    if (style == 1) std::snprintf(b, sizeof b, "%s %s %d, %d", kDay[weekday(w.jd)], kMon[m - 1], d, y);
    else std::snprintf(b, sizeof b, "%02d/%02d/%02d", m, d, y % 100);
    std::string s = b;
    if (w.min >= 0) s += " " + fmtTime(w.min);
    return s;
}

namespace {
struct Tok {
    std::string t;    // lower case
    size_t at, len;   // bytes in the original text
    bool num = false; // starts with a digit
};
std::vector<Tok> tokenize(const std::string& s) {
    std::vector<Tok> v;
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        if (std::isalpha(c)) {
            size_t j = i;
            while (j < n && (std::isalpha((unsigned char)s[j]) || (s[j] == '.' && j + 1 < n && std::isalpha((unsigned char)s[j + 1]) && j > i && j - i == 1)))
                ++j;
            Tok t{lowerS(s.substr(i, j - i)), i, j - i, false};
            // "a.m." / "p.m."
            if ((t.t == "a.m" || t.t == "p.m") && j < n && s[j] == '.') { ++j; t.len = j - i; }
            if (t.t == "a.m") t.t = "am";
            if (t.t == "p.m") t.t = "pm";
            v.push_back(t);
            i = j;
        } else if (std::isdigit(c)) {
            size_t j = i;
            while (j < n && (std::isdigit((unsigned char)s[j]) ||
                             ((s[j] == '/' || s[j] == ':' || s[j] == '-' || s[j] == '.') && j + 1 < n && std::isdigit((unsigned char)s[j + 1]))))
                ++j;
            while (j < n && std::isalpha((unsigned char)s[j])) ++j;  // 5th, 3pm
            v.push_back({lowerS(s.substr(i, j - i)), i, j - i, true});
            i = j;
        } else {
            ++i;
        }
    }
    return v;
}
int monthOf(const std::string& w) {
    static const char* full[] = {"january", "february", "march", "april", "may", "june", "july", "august", "september", "october", "november", "december"};
    for (int i = 0; i < 12; ++i) {
        if (w == full[i]) return i + 1;
        if (w.size() == 3 && w == std::string(full[i]).substr(0, 3)) return i + 1;
    }
    if (w == "sept") return 9;
    return 0;
}
int dayOfWeek(const std::string& w) {  // 0 = Sunday, -1
    static const char* full[] = {"sunday", "monday", "tuesday", "wednesday", "thursday", "friday", "saturday"};
    for (int i = 0; i < 7; ++i) {
        if (w == full[i]) return i;
        if (w.size() >= 3 && std::string(full[i]).compare(0, w.size(), w) == 0 && w.size() <= std::strlen(full[i])) {
            if (w.size() == 3 || w == "tues" || w == "thur" || w == "thurs" || w == "wednes") return i;
        }
    }
    if (w == "weds") return 3;
    return -1;
}
int smallNumber(const std::string& w) {  // "one".."twelve", "a", digits; -1
    static const char* nm[] = {"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve"};
    for (int i = 0; i < 13; ++i)
        if (w == nm[i]) return i;
    if (w == "a" || w == "an") return 1;
    if (!w.empty() && std::all_of(w.begin(), w.end(), [](char c) { return std::isdigit((unsigned char)c); }) && w.size() <= 3)
        return std::atoi(w.c_str());
    return -1;
}
// a plain number with an optional ordinal suffix: "30", "30th"; -1
int dayNumber(const std::string& w) {
    size_t i = 0;
    while (i < w.size() && std::isdigit((unsigned char)w[i])) ++i;
    if (i == 0 || i > 2) return -1;
    std::string suf = w.substr(i);
    if (!suf.empty() && suf != "st" && suf != "nd" && suf != "rd" && suf != "th") return -1;
    int d = std::atoi(w.substr(0, i).c_str());
    return d >= 1 && d <= 31 ? d : -1;
}
int yearNumber(const std::string& w) {
    if (w.size() == 4 && std::all_of(w.begin(), w.end(), [](char c) { return std::isdigit((unsigned char)c); }))
        return std::atoi(w.c_str());
    return -1;
}
int fullYear(int y) {
    if (y < 100) return y < 50 ? 2000 + y : 1900 + y;
    return y;
}
// a month/day without a year: this year, or next year when that is more than six months past
int nearYear(int today, int m, int d) {
    int y, mm, dd;
    fromJulian(today, y, mm, dd);
    int j = julian(y, m, d);
    if (j && j < today - 30) j = julian(y + 1, m, d);
    return j;
}

// tries a date starting at token i: the Julian day and the tokens used
bool dateAt(const std::vector<Tok>& v, size_t i, int today, int& jd, size_t& used) {
    const std::string& w = v[i].t;
    auto next = [&](size_t k) -> const std::string& {
        static const std::string none;
        return i + k < v.size() ? v[i + k].t : none;
    };
    if (w == "today" || w == "tonight") { jd = today; used = 1; return true; }
    if (w == "tomorrow" || w == "tomorow" || w == "tmrw") { jd = today + 1; used = 1; return true; }
    if (w == "yesterday") { jd = today - 1; used = 1; return true; }
    int wd = dayOfWeek(w);
    if (wd >= 0) {
        int ahead = (wd - weekday(today) + 7) % 7;
        jd = today + ahead;
        used = 1;
        return true;
    }
    if (w == "next" || w == "this" || w == "last" || w == "coming") {
        const std::string& u = next(1);
        int wd2 = dayOfWeek(u);
        if (wd2 >= 0) {
            int ahead = (wd2 - weekday(today) + 7) % 7;
            if (w == "next") {
                if (ahead == 0) ahead = 7;
                else if (weekday(today) + ahead <= 6) ahead += 7;  // still this week: the one after
            } else if (w == "last") {
                ahead = -((weekday(today) - wd2 + 7) % 7);
                if (ahead == 0) ahead = -7;
            }
            jd = today + ahead;
            used = 2;
            return true;
        }
        if (w == "next" || w == "last") {
            int s = w == "next" ? 1 : -1;
            if (u == "week") { jd = today + 7 * s; used = 2; return true; }
            if (u == "month") { jd = addMonths(today, s); used = 2; return true; }
            if (u == "year") { jd = addMonths(today, 12 * s); used = 2; return true; }
        }
        return false;
    }
    if (w == "in" || w == "within") {
        int n = smallNumber(next(1));
        const std::string& u = next(2);
        if (n >= 0 && !u.empty()) {
            if (u == "day" || u == "days") { jd = today + n; used = 3; return true; }
            if (u == "week" || u == "weeks") { jd = today + 7 * n; used = 3; return true; }
            if (u == "month" || u == "months") { jd = addMonths(today, n); used = 3; return true; }
            if (u == "year" || u == "years") { jd = addMonths(today, 12 * n); used = 3; return true; }
        }
        return false;
    }
    if (v[i].num) {
        // m/d[/y], m-d-y, yyyy-mm-dd
        std::string t = w;
        char sep = 0;
        for (char c : t)
            if (c == '/' || c == '-' || c == '.') { sep = c; break; }
        if (sep && t.find(':') == std::string::npos) {
            std::vector<int> parts;
            std::string cur;
            bool bad = false;
            for (char c : t) {
                if (c == sep) { parts.push_back(cur.empty() ? -1 : std::atoi(cur.c_str())); cur.clear(); }
                else if (std::isdigit((unsigned char)c)) cur += c;
                else bad = true;
            }
            parts.push_back(cur.empty() ? -1 : std::atoi(cur.c_str()));
            if (bad || parts.size() < 2 || parts.size() > 3) return false;
            if (sep == '.' && parts.size() == 2) return false;  // 3.5 is a number
            int j = 0;
            if (parts.size() == 3 && parts[0] > 31) j = julian(parts[0], parts[1], parts[2]);
            else if (parts.size() == 3) j = julian(fullYear(parts[2]), parts[0], parts[1]);
            else j = nearYear(today, parts[0], parts[1]);
            if (!j) return false;
            jd = j;
            used = 1;
            return true;
        }
        // 30 May [2027], 30th of May
        int d = dayNumber(w);
        if (d > 0) {
            size_t k = 1;
            if (next(k) == "of") ++k;
            int m = monthOf(next(k));
            if (m) {
                int y = yearNumber(next(k + 1));
                int j = y > 0 ? julian(y, m, d) : nearYear(today, m, d);
                if (!j) return false;
                jd = j;
                used = k + 1 + (y > 0 ? 1 : 0);
                return true;
            }
        }
        return false;
    }
    int m = monthOf(w);
    if (m) {
        int d = dayNumber(next(1));
        if (d > 0) {
            int y = yearNumber(next(2));
            int j = y > 0 ? julian(y, m, d) : nearYear(today, m, d);
            if (!j) return false;
            jd = j;
            used = y > 0 ? 3 : 2;
            return true;
        }
    }
    return false;
}

// tries a time starting at token i
bool timeAt(const std::vector<Tok>& v, size_t i, int& min, size_t& used) {
    const std::string& w = v[i].t;
    if (w == "noon" || w == "midday") { min = 720; used = 1; return true; }
    if (w == "midnight") { min = 0; used = 1; return true; }
    bool at = false;
    size_t k = i;
    if (w == "at" || w == "@") {
        if (i + 1 >= v.size()) return false;
        at = true;
        k = i + 1;
        if (v[k].t == "noon") { min = 720; used = 2; return true; }
        if (v[k].t == "midnight") { min = 0; used = 2; return true; }
    }
    if (!v[k].num) return false;
    std::string t = v[k].t;
    size_t p = 0;
    while (p < t.size() && std::isdigit((unsigned char)t[p])) ++p;
    if (p == 0 || p > 2) return false;
    int h = std::atoi(t.substr(0, p).c_str()), mm = 0;
    bool colon = false;
    if (p < t.size() && t[p] == ':') {
        size_t q = p + 1;
        while (q < t.size() && std::isdigit((unsigned char)t[q])) ++q;
        if (q - p - 1 != 2) return false;
        mm = std::atoi(t.substr(p + 1, 2).c_str());
        p = q;
        colon = true;
    }
    std::string suf = t.substr(p);
    size_t n = k - i + 1;
    if (suf.empty() && k + 1 < v.size() && (v[k + 1].t == "am" || v[k + 1].t == "pm" || v[k + 1].t == "a" || v[k + 1].t == "p")) {
        suf = v[k + 1].t;
        ++n;
    }
    if (suf == "a") suf = "am";
    if (suf == "p") suf = "pm";
    if (!suf.empty() && suf != "am" && suf != "pm") return false;
    if (suf.empty() && !colon && !at) return false;  // a bare number is not a time
    if (h > 23 || mm > 59) return false;
    if (suf == "pm" && h < 12) h += 12;
    if (suf == "am" && h == 12) h = 0;
    if (!suf.empty() && (h > 23 || (std::atoi(t.substr(0, 2).c_str()) > 12))) return false;
    if (suf.empty() && h >= 1 && h <= 6) h += 12;  // "at 3" means the afternoon
    min = h * 60 + mm;
    used = n;
    return true;
}
}  // namespace

bool findDate(const std::string& text, int today, When& out, size_t* at, size_t* len) {
    std::vector<Tok> v = tokenize(text);
    int jd = 0, min = -1;
    size_t dA = 0, dE = 0, tA = 0, tE = 0;
    bool haveD = false, haveT = false;
    for (size_t i = 0; i < v.size(); ++i) {
        size_t used = 0;
        int x = 0;
        if (!haveD && dateAt(v, i, today, x, used)) {
            // "on" just before belongs to the date
            haveD = true;
            jd = x;
            dA = (i > 0 && (v[i - 1].t == "on" || v[i - 1].t == "by" || v[i - 1].t == "due")) ? v[i - 1].at : v[i].at;
            dE = v[i + used - 1].at + v[i + used - 1].len;
            i += used - 1;
            continue;
        }
        if (!haveT && timeAt(v, i, x, used)) {
            haveT = true;
            min = x;
            tA = v[i].at;
            tE = v[i + used - 1].at + v[i + used - 1].len;
            i += used - 1;
            continue;
        }
    }
    if (!haveD && !haveT) return false;
    out.jd = haveD ? jd : today;
    out.min = haveT ? min : -1;
    size_t a = haveD ? dA : tA, e = haveD ? dE : tE;
    if (haveD && haveT) {
        a = std::min(dA, tA);
        e = std::max(dE, tE);
    }
    if (at) *at = a;
    if (len) *len = e - a;
    return true;
}

bool parseDate(const std::string& text0, int today, When& out) {
    std::string text = trimS(text0);
    if (text.empty()) return false;
    std::vector<Tok> v = tokenize(text);
    if (v.empty()) return false;
    When w;
    size_t at = 0, len = 0;
    if (!findDate(text, today, w, &at, &len)) return false;
    // everything except filler words must be part of the date
    std::string rest = text.substr(0, at) + " " + text.substr(at + len);
    for (const Tok& t : tokenize(rest))
        if (t.t != "on" && t.t != "at" && t.t != "by" && t.t != "due") return false;
    out = w;
    return true;
}

// ================================================================ the file
static int sysToday() {
#ifdef _WIN32
    SYSTEMTIME st;
    GetLocalTime(&st);
    return julian(st.wYear, st.wMonth, st.wDay);
#else
    std::time_t t = std::time(nullptr);
    std::tm tm = *std::localtime(&t);
    return julian(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
#endif
}
static int sysNow() {
#ifdef _WIN32
    SYSTEMTIME st;
    GetLocalTime(&st);
    return st.wHour * 60 + st.wMinute;
#else
    std::time_t t = std::time(nullptr);
    std::tm tm = *std::localtime(&t);
    return tm.tm_hour * 60 + tm.tm_min;
#endif
}

File::File() {
    today = sysToday;
    nowMin = sysNow;
    clear();
}

void File::clear() {
    cats.clear();
    items.clear();
    views.clear();
    discardedItems.clear();
    path.clear();
    Category m;
    m.id = 0;
    m.name = "MAIN";
    m.matchName = false;
    cats.push_back(m);
    MAIN = 0;
    ENTRY = addCategory("Entry", MAIN, CT_DATE);
    WHEN = addCategory("When", MAIN, CT_DATE);
    DONE = addCategory("Done", MAIN, CT_DATE);
    int init = addCategory("Initial Section", MAIN);
    cats[init].matchName = false;
    View v;
    v.name = "Initial View";
    v.sections.push_back(init);
    v.cols.push_back({WHEN, 16});
    views.push_back(v);
    curView = 0;
    dirty = false;
}

void File::sample() {
    clear();
    int init = find("Initial Section");
    discardCategory(init);
    views.clear();
    int people = addCategory("People", MAIN);
    cats[people].matchName = false;
    int sarah = addCategory("Sarah", people), bob = addCategory("Bob", people), lisa = addCategory("Lisa", people);
    cats[bob].alsoMatch = "Robert";
    int proj = addCategory("Projects", MAIN);
    cats[proj].matchName = false;
    int budget = addCategory("Budget", proj);
    cats[budget].alsoMatch = "spending;costs";
    int news = addCategory("Newsletter", proj);
    int calls = addCategory("Phone calls", MAIN);
    cats[calls].shortName = "Calls";
    cats[calls].alsoMatch = "call;phone;ring";
    int prio = addCategory("Priority", MAIN);
    cats[prio].matchName = false;
    cats[prio].exclusive = true;
    int high = addCategory("High", prio);
    cats[high].alsoMatch = "urgent;asap";
    addCategory("Medium", prio);
    addCategory("Low", prio);
    (void)sarah;
    (void)lisa;
    int t = today();
    int a = addItem("Call Sarah about the budget tomorrow at 10am");
    int b = addItem("Lunch with Bob next Friday at noon");
    addItem("Send the newsletter draft to Lisa by " + fmtWhen({t + 12, -1}));
    int d = addItem("Review the budget costs - urgent");
    addItem("Ask Lisa and Sarah for newsletter articles");
    int f = addItem("Phone the printer about the newsletter in 2 weeks");
    assign(a, high);
    assign(b, cats[prio].kids[2]);
    items[d].note = "Compare this year's spending with last year's.\nCheck the travel line.";
    setDone(f, false);
    View v1;
    v1.name = "Everything";
    v1.sections = {MAIN};
    v1.cols = {{WHEN, 16}, {people, 12}, {prio, 8}};
    v1.sort = SORT_WHEN;
    View v2;
    v2.name = "People";
    v2.sections = cats[people].kids;
    v2.cols = {{WHEN, 16}, {proj, 12}};
    View v3;
    v3.name = "Projects";
    v3.sections = {budget, news, calls};
    v3.cols = {{WHEN, 16}, {people, 12}, {DONE, 9}};
    v3.hideDone = false;
    views = {v1, v2, v3};
    curView = 0;
    dirty = false;
}

// ---------------------------------------------------------------- categories
int File::addCategory(const std::string& name, int parent, int type, int after) {
    Category c;
    c.id = (int)cats.size();
    c.name = name;
    c.parent = parent;
    c.type = type;
    if (type != CT_STANDARD) c.matchName = false;
    cats.push_back(c);
    if (parent >= 0) {
        auto& k = cats[parent].kids;
        auto pos = std::find(k.begin(), k.end(), after);
        if (pos == k.end()) k.push_back(c.id);
        else k.insert(pos + 1, c.id);
    }
    dirty = true;
    if (c.type == CT_STANDARD && c.matchName)
        for (Item& it : items)
            if (!it.discarded) autoAssign(it.id);
    return c.id;
}

int File::find(const std::string& name) const {
    std::string n = lowerS(trimS(name));
    if (n.empty()) return -1;
    for (const Category& c : cats)
        if (!c.discarded && (lowerS(c.name) == n || (!c.shortName.empty() && lowerS(c.shortName) == n))) return c.id;
    return -1;
}

int File::findUnder(const std::string& name, int head) const {
    std::string n = lowerS(trimS(name));
    if (n.empty()) return -1;
    if (head >= 0 && lowerS(cats[head].name) == n) return head;
    for (int c : descendants(head))
        if (lowerS(cats[c].name) == n || (!cats[c].shortName.empty() && lowerS(cats[c].shortName) == n)) return c;
    return -1;
}

std::vector<int> File::completions(const std::string& prefix, int head) const {
    std::vector<int> r;
    std::string p = lowerS(prefix);
    for (int c : descendants(head)) {
        if (cats[c].type == CT_DATE || cats[c].type == CT_NUMERIC) continue;
        std::string n = lowerS(cats[c].name);
        if (n.compare(0, p.size(), p) == 0) r.push_back(c);
        else if (!cats[c].shortName.empty() && lowerS(cats[c].shortName).compare(0, p.size(), p) == 0) r.push_back(c);
    }
    return r;
}

bool File::isUnder(int c, int ancestor) const {
    for (int x = c; x >= 0; x = cats[x].parent)
        if (x == ancestor) return true;
    return false;
}

std::vector<int> File::descendants(int c) const {
    std::vector<int> r;
    if (c < 0 || c >= (int)cats.size()) return r;
    std::function<void(int)> walk = [&](int x) {
        for (int k : cats[x].kids)
            if (!cats[k].discarded) {
                r.push_back(k);
                walk(k);
            }
    };
    walk(c);
    return r;
}

int File::depth(int c) const {
    int d = 0;
    for (int x = cats[c].parent; x >= 0; x = cats[x].parent) ++d;
    return d;
}

std::string File::pathOf(int c) const {
    std::string s = cats[c].name;
    for (int x = cats[c].parent; x >= 0 && x != MAIN; x = cats[x].parent) s = cats[x].name + ":" + s;
    return s;
}

std::vector<int> File::outline() const {
    std::vector<int> r{MAIN};
    for (int c : descendants(MAIN)) r.push_back(c);
    return r;
}

void File::discardCategory(int c) {
    if (c < 0 || builtIn(c)) return;
    std::vector<int> all = descendants(c);
    all.push_back(c);
    for (int x : all) {
        cats[x].discarded = true;
        for (Item& it : items) {
            it.cats.erase(x);
            it.off.erase(x);
            it.dates.erase(x);
            it.nums.erase(x);
        }
        for (View& v : views) {
            v.sections.erase(std::remove(v.sections.begin(), v.sections.end(), x), v.sections.end());
            v.cols.erase(std::remove_if(v.cols.begin(), v.cols.end(), [x](const Column& k) { return k.head == x; }), v.cols.end());
        }
    }
    for (View& v : views)
        if (v.sections.empty()) v.sections.push_back(MAIN);
    if (cats[c].parent >= 0) {
        auto& k = cats[cats[c].parent].kids;
        k.erase(std::remove(k.begin(), k.end(), c), k.end());
    }
    dirty = true;
}

bool File::moveCategory(int c, int np, int index) {
    if (c < 0 || c == MAIN || np < 0 || isUnder(np, c)) return false;
    auto& old = cats[cats[c].parent].kids;
    old.erase(std::remove(old.begin(), old.end(), c), old.end());
    cats[c].parent = np;
    auto& k = cats[np].kids;
    if (index < 0 || index > (int)k.size()) k.push_back(c);
    else k.insert(k.begin() + index, c);
    dirty = true;
    return true;
}

// ---------------------------------------------------------------- items
std::vector<int> File::liveItems() const {
    std::vector<int> r;
    for (const Item& it : items)
        if (!it.discarded) r.push_back(it.id);
    return r;
}

int File::addItem(const std::string& text, int head) {
    Item it;
    it.id = (int)items.size();
    int mx = 0;
    for (const Item& x : items) mx = std::max(mx, x.order);
    it.order = mx + 1;
    it.text = text;
    it.dates[ENTRY] = {today(), nowMin()};
    items.push_back(it);
    if (head >= 0 && head != MAIN) {
        if (cats[head].type == CT_DATE) items.back().dates[head] = {today(), -1};
        else if (cats[head].type != CT_NUMERIC) assign(it.id, head);
    }
    autoAssign(it.id);
    textDate(it.id, "");
    dirty = true;
    return it.id;
}

void File::setText(int id, const std::string& text) {
    std::string old = items[id].text;
    items[id].text = text;
    autoAssign(id);
    textDate(id, old);
    dirty = true;
}

bool File::assigned(int id, int c) const {
    if (c == MAIN) return true;
    const Item& it = items[id];
    if (cats[c].type == CT_DATE) return it.dates.count(c) && !it.dates.at(c).empty();
    if (cats[c].type == CT_NUMERIC) return it.nums.count(c) > 0;
    for (int x : it.cats)
        if (isUnder(x, c)) return true;
    return false;
}

void File::assign(int id, int c) {
    if (c < 0 || c == MAIN || cats[c].discarded) return;
    if (cats[c].type == CT_DATE || cats[c].type == CT_NUMERIC) return;
    Item& it = items[id];
    it.off.erase(c);
    // exclusive parents: leave the other children
    int child = c;
    for (int p = cats[c].parent; p >= 0; child = p, p = cats[p].parent) {
        if (!cats[p].exclusive) continue;
        for (int k : cats[p].kids) {
            if (k == child) continue;
            for (auto x = it.cats.begin(); x != it.cats.end();) {
                if (isUnder(*x, k)) x = it.cats.erase(x);
                else ++x;
            }
        }
    }
    it.cats.insert(c);
    dirty = true;
}

void File::unassign(int id, int c) {
    Item& it = items[id];
    if (cats[c].type == CT_DATE) {
        it.dates.erase(c);
        dirty = true;
        return;
    }
    if (cats[c].type == CT_NUMERIC) {
        it.nums.erase(c);
        dirty = true;
        return;
    }
    for (auto x = it.cats.begin(); x != it.cats.end();) {
        if (isUnder(*x, c)) {
            it.off.insert(*x);
            x = it.cats.erase(x);
        } else {
            ++x;
        }
    }
    it.off.insert(c);
    dirty = true;
}

static bool wordMatch(const std::string& textLower, const std::string& wordLower) {
    if (wordLower.empty()) return false;
    size_t p = 0;
    while ((p = textLower.find(wordLower, p)) != std::string::npos) {
        bool startOk = p == 0 || !std::isalnum((unsigned char)textLower[p - 1]);
        size_t e = p + wordLower.size();
        bool endOk = e >= textLower.size() || !std::isalnum((unsigned char)textLower[e]);
        if (!endOk && e < textLower.size()) {  // plurals and possessives: "budgets", "Sarah's"
            if (textLower[e] == 's' && (e + 1 >= textLower.size() || !std::isalnum((unsigned char)textLower[e + 1]))) endOk = true;
        }
        if (startOk && endOk) return true;
        ++p;
    }
    return false;
}

void File::autoAssign(int id) {
    Item& it = items[id];
    std::string t = lowerS(it.text);
    for (const Category& c : cats) {
        if (c.discarded || !c.matchName || c.type != CT_STANDARD || builtIn(c.id)) continue;
        if (it.off.count(c.id) || it.cats.count(c.id)) continue;
        bool m = wordMatch(t, lowerS(c.name)) || (!c.shortName.empty() && wordMatch(t, lowerS(c.shortName)));
        if (!m && !c.alsoMatch.empty()) {
            std::string a = c.alsoMatch;
            size_t s = 0;
            while (s <= a.size()) {
                size_t e = a.find_first_of(";,", s);
                if (e == std::string::npos) e = a.size();
                if (wordMatch(t, lowerS(trimS(a.substr(s, e - s))))) {
                    m = true;
                    break;
                }
                s = e + 1;
            }
        }
        if (m) assign(id, c.id);
    }
}

// the When date from the item text; only when the date words changed (a date typed into the When
// column stays until the text says something else)
static std::string datePhrase(const std::string& text, int today) {
    When w;
    size_t at = 0, len = 0;
    if (!findDate(text, today, w, &at, &len)) return "";
    return lowerS(text.substr(at, len));
}
void File::textDate(int id, const std::string& oldText) {
    Item& it = items[id];
    std::string now = datePhrase(it.text, today());
    if (now.empty() || now == datePhrase(oldText, today())) return;
    When w;
    if (findDate(it.text, today(), w)) it.dates[WHEN] = w;
}

void File::setDone(int id, bool d) {
    if (d) items[id].dates[DONE] = {today(), nowMin()};
    else items[id].dates.erase(DONE);
    dirty = true;
}
bool File::done(int id) const {
    auto f = items[id].dates.find(DONE);
    return f != items[id].dates.end() && !f->second.empty();
}

void File::discardItem(int id) {
    items[id].discarded = true;
    items[id].marked = false;
    discardedItems.push_back(id);
    dirty = true;
}
int File::undiscard() {
    while (!discardedItems.empty()) {
        int id = discardedItems.back();
        discardedItems.pop_back();
        if (items[id].discarded) {
            items[id].discarded = false;
            dirty = true;
            return id;
        }
    }
    return -1;
}

std::vector<int> File::assignedUnder(int id, int head) const {
    std::vector<int> r;
    for (int c : descendants(head))
        if (items[id].cats.count(c)) r.push_back(c);
    return r;
}

// ---------------------------------------------------------------- views
std::vector<int> File::sectionItems(const View& v, int sec) const {
    std::vector<int> r;
    if (sec < 0 || sec >= (int)v.sections.size()) return r;
    int head = v.sections[sec];
    for (const Item& it : items) {
        if (it.discarded) continue;
        if (!assigned(it.id, head)) continue;
        if (v.hideDone && done(it.id) && head != DONE) continue;
        r.push_back(it.id);
    }
    auto key = [&](int id) -> std::string {
        const Item& it = items[id];
        switch (v.sort) {
            case SORT_ALPHA: return lowerS(it.text);
            case SORT_WHEN: {
                auto f = it.dates.find(WHEN);
                char b[32];
                if (f == it.dates.end() || f->second.empty()) std::snprintf(b, sizeof b, "~");  // undated last
                else std::snprintf(b, sizeof b, "%08d%05d", f->second.jd, f->second.min + 1);
                return b;
            }
            case SORT_ENTRY: {
                auto f = it.dates.find(ENTRY);
                char b[32];
                std::snprintf(b, sizeof b, "%08d%05d%08d", f == it.dates.end() ? 0 : f->second.jd, f == it.dates.end() ? 0 : f->second.min + 1, it.order);
                return b;
            }
            case SORT_COLUMN: return v.cols.empty() ? std::string() : (cellText(id, v.cols[0]).empty() ? "~" : lowerS(cellText(id, v.cols[0])));
            default: {
                char b[16];
                std::snprintf(b, sizeof b, "%08d", it.order);
                return b;
            }
        }
    };
    std::stable_sort(r.begin(), r.end(), [&](int a, int b) {
        std::string ka = key(a), kb = key(b);
        if (ka == kb) return items[a].order < items[b].order;
        return v.descending ? ka > kb : ka < kb;
    });
    return r;
}

std::string File::cellText(int id, const Column& c) const {
    const Item& it = items[id];
    const Category& h = cats[c.head];
    if (h.type == CT_DATE) {
        auto f = it.dates.find(c.head);
        return f == it.dates.end() ? std::string() : fmtWhen(f->second);
    }
    if (h.type == CT_NUMERIC) {
        auto f = it.nums.find(c.head);
        if (f == it.nums.end()) return "";
        char b[32];
        double v = f->second;
        if (std::fabs(v - std::round(v)) < 1e-9) std::snprintf(b, sizeof b, "%.0f", v);
        else std::snprintf(b, sizeof b, "%.2f", v);
        return b;
    }
    std::string s;
    for (int k : assignedUnder(id, c.head)) {
        // show the most specific: skip a category whose child is also assigned
        bool hasKid = false;
        for (int k2 : it.cats)
            if (k2 != k && isUnder(k2, k)) hasKid = true;
        if (hasKid) continue;
        if (!s.empty()) s += ", ";
        s += cats[k].shortName.empty() ? cats[k].name : cats[k].shortName;
    }
    return s;
}

bool File::setCell(int id, const Column& c, const std::string& text, std::string& err) {
    const Category& h = cats[c.head];
    std::string t = trimS(text);
    if (h.type == CT_DATE) {
        if (t.empty()) {
            items[id].dates.erase(c.head);
            dirty = true;
            return true;
        }
        When w;
        if (!parseDate(t, today(), w)) {
            err = "Invalid date";
            return false;
        }
        items[id].dates[c.head] = w;
        dirty = true;
        return true;
    }
    if (h.type == CT_NUMERIC) {
        if (t.empty()) {
            items[id].nums.erase(c.head);
            dirty = true;
            return true;
        }
        std::string u;
        for (char ch : t)
            if (ch != ',' && ch != '$') u += ch;
        char* e = nullptr;
        double v = std::strtod(u.c_str(), &e);
        if (!e || *e) {
            err = "Invalid number";
            return false;
        }
        items[id].nums[c.head] = v;
        dirty = true;
        return true;
    }
    err = "Not a value column";
    return false;
}

int File::addView(const std::string& name, const std::vector<int>& sections) {
    View v;
    v.name = name;
    v.sections = sections;
    if (v.sections.empty()) v.sections.push_back(MAIN);
    v.cols.push_back({WHEN, 16});
    views.push_back(v);
    dirty = true;
    return (int)views.size() - 1;
}

// ---------------------------------------------------------------- files
namespace {
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '\t') o += "\\t";
        else if (c == '\n') o += "\\n";
        else if (c != '\r') o += c;
    }
    return o;
}
std::string unesc(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[++i];
            o += n == 't' ? '\t' : n == 'n' ? '\n' : n;
        } else {
            o += s[i];
        }
    }
    return o;
}
std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> f;
    size_t s = 0;
    for (;;) {
        size_t e = line.find('\t', s);
        f.push_back(unesc(line.substr(s, e == std::string::npos ? std::string::npos : e - s)));
        if (e == std::string::npos) break;
        s = e + 1;
    }
    return f;
}
FILE* openFile(const std::string& p, const char* mode) {
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, p.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, p.c_str(), -1, &w[0], n);
    std::wstring m(mode, mode + std::strlen(mode));
    return _wfopen(w.c_str(), m.c_str());
#else
    return std::fopen(p.c_str(), mode);
#endif
}
}  // namespace

bool File::save(std::string& err) {
    if (path.empty()) {
        err = "The file has no name";
        return false;
    }
    std::ostringstream o;
    o << "RWAGENDA\t1\n";
    for (int c : outline()) {
        const Category& k = cats[c];
        o << "C\t" << k.id << "\t" << k.parent << "\t" << k.type << "\t" << (k.matchName ? 1 : 0) << "\t" << (k.exclusive ? 1 : 0)
          << "\t" << esc(k.name) << "\t" << esc(k.shortName) << "\t" << esc(k.alsoMatch) << "\t" << esc(k.note) << "\n";
    }
    for (const Item& it : items) {
        if (it.discarded) continue;
        o << "I\t" << it.id << "\t" << it.order << "\t" << esc(it.text) << "\t" << esc(it.note) << "\n";
        for (int c : it.cats) o << "A\t" << c << "\n";
        for (int c : it.off) o << "O\t" << c << "\n";
        for (const auto& d : it.dates) o << "D\t" << d.first << "\t" << d.second.jd << "\t" << d.second.min << "\n";
        for (const auto& n : it.nums) {
            char b[64];
            std::snprintf(b, sizeof b, "%.15g", n.second);
            o << "N\t" << n.first << "\t" << b << "\n";
        }
    }
    for (const View& v : views) {
        o << "V\t" << esc(v.name) << "\t" << v.sort << "\t" << v.descending << "\t" << v.hideEmpty << "\t" << v.hideDone << "\t"
          << v.showHeads << "\t" << v.numberItems << "\n";
        for (int s : v.sections) o << "S\t" << s << "\n";
        for (const Column& c : v.cols) o << "K\t" << c.head << "\t" << c.width << "\n";
    }
    o << "CUR\t" << curView << "\n";
    std::string data = o.str();
    std::string tmp = path + ".$$$";
    FILE* f = openFile(tmp, "wb");
    if (!f) {
        err = "Cannot write " + path;
        return false;
    }
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = std::fclose(f) == 0 && ok;
    if (!ok) {
        err = "Disk full?";
        return false;
    }
#ifdef _WIN32
    int n1 = MultiByteToWideChar(CP_UTF8, 0, tmp.c_str(), -1, nullptr, 0), n2 = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring a(n1, 0), b(n2, 0);
    MultiByteToWideChar(CP_UTF8, 0, tmp.c_str(), -1, &a[0], n1);
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &b[0], n2);
    if (!MoveFileExW(a.c_str(), b.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        err = "Cannot write " + path;
        return false;
    }
#else
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        err = "Cannot write " + path;
        return false;
    }
#endif
    dirty = false;
    return true;
}

bool File::saveAs(const std::string& p, std::string& err) {
    std::string old = path;
    path = p;
    if (!save(err)) {
        path = old;
        return false;
    }
    return true;
}

bool File::load(const std::string& p, std::string& err) {
    FILE* f = openFile(p, "rb");
    if (!f) {
        err = "Cannot open " + p;
        return false;
    }
    std::string data;
    char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) data.append(buf, n);
    std::fclose(f);
    if (data.compare(0, 9, "RWAGENDA\t") != 0) {
        err = "Not an Agenda file";
        return false;
    }
    File nf;
    nf.today = today;
    nf.nowMin = nowMin;
    nf.cats.clear();
    nf.views.clear();
    std::map<int, int> cmap, imap;
    int cur = 0;
    View* v = nullptr;
    Item* it = nullptr;
    std::istringstream in(data);
    std::string line;
    std::vector<std::pair<int, int>> pendingParents;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> fl = fields(line);
        const std::string& t = fl[0];
        auto num = [&](size_t i) { return i < fl.size() ? std::atoi(fl[i].c_str()) : 0; };
        auto str = [&](size_t i) { return i < fl.size() ? fl[i] : std::string(); };
        if (t == "C") {
            Category c;
            c.id = (int)nf.cats.size();
            cmap[num(1)] = c.id;
            int op = num(2);
            c.parent = op < 0 ? -1 : (cmap.count(op) ? cmap[op] : 0);
            c.type = num(3);
            c.matchName = num(4) != 0;
            c.exclusive = num(5) != 0;
            c.name = str(6);
            c.shortName = str(7);
            c.alsoMatch = str(8);
            c.note = str(9);
            nf.cats.push_back(c);
            if (c.parent >= 0) nf.cats[c.parent].kids.push_back(c.id);
        } else if (t == "I") {
            Item x;
            x.id = (int)nf.items.size();
            imap[num(1)] = x.id;
            x.order = num(2);
            x.text = str(3);
            x.note = str(4);
            nf.items.push_back(x);
            it = &nf.items.back();
        } else if ((t == "A" || t == "O" || t == "D" || t == "N") && it) {
            auto c = cmap.find(num(1));
            if (c == cmap.end()) continue;
            if (t == "A") it->cats.insert(c->second);
            else if (t == "O") it->off.insert(c->second);
            else if (t == "D") it->dates[c->second] = {num(2), num(3)};
            else it->nums[c->second] = std::atof(str(2).c_str());
        } else if (t == "V") {
            View x;
            x.name = str(1);
            x.sort = num(2);
            x.descending = num(3) != 0;
            x.hideEmpty = num(4) != 0;
            x.hideDone = num(5) != 0;
            x.showHeads = fl.size() > 6 ? num(6) != 0 : true;
            x.numberItems = num(7) != 0;
            nf.views.push_back(x);
            v = &nf.views.back();
        } else if (t == "S" && v) {
            auto c = cmap.find(num(1));
            if (c != cmap.end()) v->sections.push_back(c->second);
        } else if (t == "K" && v) {
            auto c = cmap.find(num(1));
            if (c != cmap.end()) v->cols.push_back({c->second, std::max(3, num(2))});
        } else if (t == "CUR") {
            cur = num(1);
        }
    }
    if (nf.cats.empty()) {
        err = "The file has no categories";
        return false;
    }
    nf.MAIN = 0;
    nf.ENTRY = nf.find("Entry");
    nf.WHEN = nf.find("When");
    nf.DONE = nf.find("Done");
    if (nf.ENTRY < 0) nf.ENTRY = nf.addCategory("Entry", 0, CT_DATE);
    if (nf.WHEN < 0) nf.WHEN = nf.addCategory("When", 0, CT_DATE);
    if (nf.DONE < 0) nf.DONE = nf.addCategory("Done", 0, CT_DATE);
    if (nf.views.empty()) nf.addView("Initial View", {nf.MAIN});
    for (View& x : nf.views)
        if (x.sections.empty()) x.sections.push_back(nf.MAIN);
    nf.curView = std::clamp(cur, 0, (int)nf.views.size() - 1);
    nf.path = p;
    nf.dirty = false;
    *this = nf;
    return true;
}

std::string File::exportText(bool notes) const {
    const View& v = views[curView];
    std::string o = "View: " + v.name + "\n\n";
    for (int s = 0; s < (int)v.sections.size(); ++s) {
        std::vector<int> its = sectionItems(v, s);
        if (v.hideEmpty && its.empty()) continue;
        o += cats[v.sections[s]].name;
        for (const Column& c : v.cols) o += "   [" + cats[c.head].name + "]";
        o += "\n";
        int n = 0;
        for (int id : its) {
            const Item& it = items[id];
            ++n;
            o += v.numberItems ? "  " + std::to_string(n) + ". " : std::string("  - ");
            if (done(id)) o += "(done) ";
            o += it.text;
            for (const Column& c : v.cols) {
                std::string t = cellText(id, c);
                if (!t.empty()) o += "   [" + cats[c.head].name + ": " + t + "]";
            }
            o += "\n";
            if (notes && !it.note.empty()) {
                std::istringstream in(it.note);
                std::string l;
                while (std::getline(in, l)) o += "      " + l + "\n";
            }
        }
        o += "\n";
    }
    return o;
}

std::string File::exportCSV() const {
    auto q = [](const std::string& s) {
        std::string o = "\"";
        for (char c : s) {
            if (c == '"') o += "\"\"";
            else if (c != '\r') o += c;
        }
        return o + "\"";
    };
    std::vector<int> tops;
    for (int k : cats[MAIN].kids)
        if (!cats[k].discarded && !builtIn(k)) tops.push_back(k);
    std::string o = "Text,Note,Entry,When,Done";
    for (int k : tops) o += "," + q(cats[k].name);
    o += "\r\n";
    for (const Item& it : items) {
        if (it.discarded) continue;
        auto d = [&](int c) {
            auto f = it.dates.find(c);
            return f == it.dates.end() ? std::string() : fmtWhen(f->second);
        };
        o += q(it.text) + "," + q(it.note) + "," + q(d(ENTRY)) + "," + q(d(WHEN)) + "," + q(d(DONE));
        for (int k : tops) {
            std::string s;
            if (cats[k].type == CT_DATE) s = d(k);
            else if (cats[k].type == CT_NUMERIC) s = cellText(it.id, {k, 10});
            else
                for (int c : assignedUnder(it.id, k)) s += (s.empty() ? "" : "; ") + cats[c].name;
            if (s.empty() && it.cats.count(k)) s = cats[k].name;
            o += "," + q(s);
        }
        o += "\r\n";
    }
    return o;
}

int File::importText(const std::string& text, int head) {
    std::istringstream in(text);
    std::string l;
    int n = 0;
    while (std::getline(in, l)) {
        l = trimS(l);
        while (!l.empty() && (l[0] == '-' || l[0] == '*')) l = trimS(l.substr(1));
        if (l.empty()) continue;
        if (u8count(l) > 350) l = l.substr(0, 350);
        addItem(l, head);
        ++n;
    }
    return n;
}

}  // namespace ag
