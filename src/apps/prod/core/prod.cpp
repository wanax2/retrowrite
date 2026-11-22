// prod.cpp - the Productivity applets' data (see prod.h)
#include "prod.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace prod {

std::string lower(const std::string& s) {
    std::string o = s;
    for (char& c : o)
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return o;
}

static int toInt(const std::string& s, int def = 0) {
    if (s.empty()) return def;
    char* end = nullptr;
    long v = strtol(s.c_str(), &end, 10);
    return end && *end == 0 ? (int)v : def;
}
static long long toLL(const std::string& s) { return s.empty() ? 0 : strtoll(s.c_str(), nullptr, 10); }

// ================================================================ dates and times
int ymd(int y, int m, int d) { return y * 10000 + m * 100 + d; }
void split(int date, int& y, int& m, int& d) {
    y = date / 10000;
    m = date / 100 % 100;
    d = date % 100;
}
static bool leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
int daysInMonth(int y, int m) {
    static const int n[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 30;
    return m == 2 && leap(y) ? 29 : n[m - 1];
}
bool validDate(int date) {
    int y, m, d;
    split(date, y, m, d);
    return y >= 1 && y <= 9999 && m >= 1 && m <= 12 && d >= 1 && d <= daysInMonth(y, m);
}
long dayNumber(int date) {  // days from civil (H. Hinnant), shifted so 1-Jan-1 = 0
    int y, m, d;
    split(date, y, m, d);
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 306;
}
int fromDayNumber(long n) {
    n += 306;
    long era = (n >= 0 ? n : n - 146096) / 146097;
    long doe = n - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long y = yoe + era * 400;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    long d = doy - (153 * mp + 2) / 5 + 1;
    long m = mp + (mp < 10 ? 3 : -9);
    return ymd((int)(y + (m <= 2)), (int)m, (int)d);
}
int addDays(int date, int n) { return fromDayNumber(dayNumber(date) + n); }
int addMonths(int date, int n) {
    int y, m, d;
    split(date, y, m, d);
    int mm = y * 12 + (m - 1) + n;
    y = mm / 12;
    m = mm % 12 + 1;
    return ymd(y, m, std::min(d, daysInMonth(y, m)));
}
int weekday(int date) { return (int)((dayNumber(date) + 1) % 7 + 7) % 7; }  // 1-Jan-1 was a Monday
const char* monthName(int m) {
    static const char* n[] = {"January", "February", "March", "April", "May", "June", "July",
                              "August", "September", "October", "November", "December"};
    return m >= 1 && m <= 12 ? n[m - 1] : "";
}
const char* dayName(int wd) {
    static const char* n[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    return wd >= 0 && wd < 7 ? n[wd] : "";
}
std::string dateText(int date) {
    if (!date) return "";
    int y, m, d;
    split(date, y, m, d);
    char b[16];
    snprintf(b, sizeof b, "%02d-%02d-%02d", m, d, y % 100);
    return b;
}
std::string longDate(int date) {
    int y, m, d;
    split(date, y, m, d);
    char b[64];
    snprintf(b, sizeof b, "%s, %s %d, %d", dayName(weekday(date)), monthName(m), d, y);
    return b;
}
std::string timeText(int t) {
    if (t < 0) return "";
    int h = t / 60, mi = t % 60;
    char b[16];
    snprintf(b, sizeof b, "%d:%02d%c", h % 12 == 0 ? 12 : h % 12, mi, h < 12 ? 'a' : 'p');
    return b;
}
std::string time24(int t) {
    if (t < 0) return "";
    char b[16];
    snprintf(b, sizeof b, "%02d:%02d", t / 60, t % 60);
    return b;
}
static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
bool parseDate(const std::string& s0, int defYear, int& date) {
    std::string s = trim(s0);
    int part[3] = {0, 0, 0}, n = 0, digits[3] = {0, 0, 0};
    bool any = false;
    for (char c : s) {
        if (c >= '0' && c <= '9') {
            if (n > 2) return false;
            part[n] = part[n] * 10 + (c - '0');
            digits[n]++;
            any = true;
        } else if (c == '-' || c == '/' || c == '.') {
            if (!any || ++n > 2) return false;
            any = false;
        } else return false;
    }
    if (!any || n < 1) return false;
    int m = part[0], d = part[1], y = n == 2 ? part[2] : defYear;
    if (n == 2 && digits[2] <= 2) y += y < 80 ? 2000 : 1900;
    date = ymd(y, m, d);
    return validDate(date);
}
bool parseTime(const std::string& s0, int& minutes) {
    std::string s = lower(trim(s0));
    if (s.empty()) {
        minutes = -1;
        return true;
    }
    int ap = 0;  // 1 am, 2 pm
    if (s.size() >= 2 && (s.substr(s.size() - 2) == "am" || s.substr(s.size() - 2) == "pm")) {
        ap = s[s.size() - 2] == 'a' ? 1 : 2;
        s = trim(s.substr(0, s.size() - 2));
    } else if (!s.empty() && (s.back() == 'a' || s.back() == 'p')) {
        ap = s.back() == 'a' ? 1 : 2;
        s = trim(s.substr(0, s.size() - 1));
    }
    int h = 0, m = 0;
    size_t colon = s.find_first_of(":.");
    auto alld = [](const std::string& t) { return !t.empty() && t.size() <= 2 && std::all_of(t.begin(), t.end(), ::isdigit); };
    if (colon != std::string::npos) {
        std::string a = s.substr(0, colon), b = s.substr(colon + 1);
        if (!alld(a) || b.size() != 2 || !alld(b)) return false;
        h = atoi(a.c_str());
        m = atoi(b.c_str());
    } else {
        if (s.empty() || s.size() > 4 || !std::all_of(s.begin(), s.end(), ::isdigit)) return false;
        if (s.size() <= 2) h = atoi(s.c_str());
        else {
            h = atoi(s.substr(0, s.size() - 2).c_str());
            m = atoi(s.substr(s.size() - 2).c_str());
        }
    }
    if (m > 59) return false;
    if (ap) {
        if (h < 1 || h > 12) return false;
        if (ap == 1 && h == 12) h = 0;
        if (ap == 2 && h != 12) h += 12;
    }
    if (h > 23) return false;
    minutes = h * 60 + m;
    return true;
}

// ================================================================ records
std::string escField(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '|') o += "\\|";
        else if (c == '\n') o += "\\n";
        else if (c != '\r') o += c;
    }
    return o;
}
std::vector<std::string> splitRecord(const std::string& line) {
    std::vector<std::string> f(1);
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '\\' && i + 1 < line.size()) {
            char n = line[++i];
            f.back() += n == 'n' ? '\n' : n;
        } else if (c == '|') f.emplace_back();
        else if (c != '\r') f.back() += c;
    }
    return f;
}
std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> v;
    std::string cur;
    for (char c : text) {
        if (c == '\n') {
            v.push_back(cur);
            cur.clear();
        } else if (c != '\r') cur += c;
    }
    if (!cur.empty()) v.push_back(cur);
    return v;
}
static std::string rec(std::initializer_list<std::string> f) {
    std::string o;
    bool first = true;
    for (const std::string& s : f) {
        if (!first) o += '|';
        o += escField(s);
        first = false;
    }
    return o + "\r\n";
}
static std::string I(long long v) { return std::to_string(v); }

// ================================================================ Daily Planner
const char* symbolName(int s) {
    static const char* n[] = {"(none)", "Telephone call", "Meeting", "Lunch", "Travel", "Birthday", "Holiday"};
    return s >= 0 && s < SYM_COUNT ? n[s] : "";
}
bool operator<(const PlanEntry& a, const PlanEntry& b) {
    if (a.date != b.date) return a.date < b.date;
    if (a.start != b.start) return a.start < b.start;
    if (a.end != b.end) return a.end < b.end;
    return a.text < b.text;
}
std::vector<int> Planner::on(int date) const {
    std::vector<int> v;
    for (int i = 0; i < (int)items.size(); ++i)
        if (items[i].date == date) v.push_back(i);
    return v;
}
int Planner::countOn(int date) const {
    int n = 0;
    for (const PlanEntry& e : items) n += e.date == date;
    return n;
}
int Planner::add(const PlanEntry& e) {
    auto it = std::upper_bound(items.begin(), items.end(), e);
    return (int)(items.insert(it, e) - items.begin());
}
void Planner::remove(int i) {
    if (i >= 0 && i < (int)items.size()) items.erase(items.begin() + i);
}
int Planner::archiveBefore(int date) {
    int n = 0;
    for (size_t i = 0; i < items.size();) {
        if (items[i].date < date) {
            auto it = std::upper_bound(archive.begin(), archive.end(), items[i]);
            archive.insert(it, items[i]);
            items.erase(items.begin() + i);
            ++n;
        } else ++i;
    }
    return n;
}
int Planner::restore(int ai) {
    if (ai < 0 || ai >= (int)archive.size()) return -1;
    PlanEntry e = archive[ai];
    archive.erase(archive.begin() + ai);
    return add(e);
}
bool Planner::overlaps(const PlanEntry& e, int except) const {
    if (e.start < 0) return false;
    int e1 = e.end > e.start ? e.end : e.start + 1;
    for (int i = 0; i < (int)items.size(); ++i) {
        const PlanEntry& o = items[i];
        if (i == except || o.date != e.date || o.start < 0) continue;
        int o1 = o.end > o.start ? o.end : o.start + 1;
        if (e.start < o1 && o.start < e1) return true;
    }
    return false;
}
std::vector<int> Planner::search(const std::string& text) const {
    std::vector<int> v;
    std::string t = lower(text);
    for (int i = 0; i < (int)items.size(); ++i)
        if (lower(items[i].text).find(t) != std::string::npos) v.push_back(i);
    return v;
}
std::string Planner::save() const {
    std::string o = "PLANNER 1\r\n";
    for (int pass = 0; pass < 2; ++pass)
        for (const PlanEntry& e : pass ? archive : items)
            o += rec({pass ? "A" : "P", I(e.date), I(e.start), I(e.end), I(e.alarm), I(e.done), I(e.symbol), e.text});
    return o;
}
bool Planner::load(const std::string& text) {
    items.clear();
    archive.clear();
    for (const std::string& l : lines(text)) {
        std::vector<std::string> f = splitRecord(l);
        if (f.size() < 8 || (f[0] != "P" && f[0] != "A")) continue;
        PlanEntry e;
        e.date = toInt(f[1]);
        e.start = toInt(f[2], -1);
        e.end = toInt(f[3], -1);
        e.alarm = f[4] == "1";
        e.done = f[5] == "1";
        e.symbol = std::clamp(toInt(f[6]), 0, SYM_COUNT - 1);
        e.text = f[7];
        if (!validDate(e.date)) continue;
        (f[0] == "P" ? items : archive).push_back(e);
    }
    std::stable_sort(items.begin(), items.end());
    std::stable_sort(archive.begin(), archive.end());
    return true;
}

// ================================================================ To-Do List
static bool todoLess(const Todo& a, const Todo& b, int by) {
    auto dueKey = [](const Todo& t) { return t.due ? t.due : 99999999; };
    switch (by) {
        case TS_DATE:
            if (dueKey(a) != dueKey(b)) return dueKey(a) < dueKey(b);
            if (a.prio != b.prio) return a.prio < b.prio;
            break;
        case TS_TEXT:
            if (lower(a.text) != lower(b.text)) return lower(a.text) < lower(b.text);
            break;
        default:
            if (a.prio != b.prio) return a.prio < b.prio;
            if (dueKey(a) != dueKey(b)) return dueKey(a) < dueKey(b);
    }
    return lower(a.text) < lower(b.text);
}
void TodoList::sort() {
    int by = sortBy;
    std::stable_sort(items.begin(), items.end(), [by](const Todo& a, const Todo& b) { return todoLess(a, b, by); });
}
int TodoList::add(const Todo& t) {
    int by = sortBy;
    auto it = std::upper_bound(items.begin(), items.end(), t, [by](const Todo& a, const Todo& b) { return todoLess(a, b, by); });
    return (int)(items.insert(it, t) - items.begin());
}
void TodoList::complete(int i, int today) {
    if (i < 0 || i >= (int)items.size()) return;
    Todo t = items[i];
    t.doneDate = today;
    items.erase(items.begin() + i);
    archive.insert(archive.begin(), t);  // newest first
}
bool TodoList::overdue(int i, int today) const {
    return i >= 0 && i < (int)items.size() && items[i].due && items[i].due < today;
}
std::string TodoList::save() const {
    std::string o = "TODO 1\r\n" + rec({"S", I(sortBy)});
    for (const Todo& t : items) o += rec({"T", I(t.prio), I(t.due), I(t.created), t.text});
    for (const Todo& t : archive) o += rec({"D", I(t.prio), I(t.due), I(t.created), I(t.doneDate), t.text});
    return o;
}
bool TodoList::load(const std::string& text) {
    items.clear();
    archive.clear();
    for (const std::string& l : lines(text)) {
        std::vector<std::string> f = splitRecord(l);
        if (f[0] == "S" && f.size() >= 2) sortBy = std::clamp(toInt(f[1]), 0, 2);
        else if (f[0] == "T" && f.size() >= 5) {
            Todo t;
            t.prio = std::clamp(toInt(f[1], 3), 1, 9);
            t.due = toInt(f[2]);
            t.created = toInt(f[3]);
            t.text = f[4];
            items.push_back(t);
        } else if (f[0] == "D" && f.size() >= 6) {
            Todo t;
            t.prio = std::clamp(toInt(f[1], 3), 1, 9);
            t.due = toInt(f[2]);
            t.created = toInt(f[3]);
            t.doneDate = toInt(f[4]);
            t.text = f[5];
            archive.push_back(t);
        }
    }
    sort();
    return true;
}

// ================================================================ Alarms
const char* repeatName(int r) {
    static const char* n[] = {"Once", "Daily", "Weekdays", "Weekly", "Monthly", "Yearly"};
    return r >= 0 && r < R_COUNT ? n[r] : "";
}
bool alarmOnDay(const Alarm& a, int date) {
    if (a.repeat != R_ONCE && a.date && date < a.date) return false;
    int y, m, d, ay, am, ad;
    split(date, y, m, d);
    split(a.date, ay, am, ad);
    switch (a.repeat) {
        case R_ONCE: return date == a.date;
        case R_DAILY: return true;
        case R_WEEKDAYS: {
            int wd = weekday(date);
            return wd >= 1 && wd <= 5;
        }
        case R_WEEKLY: return a.date && weekday(date) == weekday(a.date);
        case R_MONTHLY: return d == std::min(ad, daysInMonth(y, m));
        case R_YEARLY: return m == am && d == std::min(ad, daysInMonth(y, m));
    }
    return false;
}
long long nextAlarm(const Alarm& a, int date, int minute) {
    if (!a.on) return 0;
    for (int i = 0; i < 400 * 4; ++i) {  // a yearly alarm on 29-Feb can be four years off
        int d = addDays(date, i);
        if (a.repeat == R_ONCE && d > a.date) return 0;
        if (alarmOnDay(a, d) && (i > 0 || a.time >= minute)) return (long long)d * 10000 + a.time / 60 * 100 + a.time % 60;
    }
    return 0;
}
std::vector<int> Alarms::due(int date, int minute) {
    std::vector<int> v;
    long long now = (long long)date * 10000 + minute / 60 * 100 + minute % 60;
    for (int i = 0; i < (int)items.size(); ++i) {
        Alarm& a = items[i];
        if (!a.on || a.time != minute || !alarmOnDay(a, date) || a.fired >= now) continue;
        a.fired = now;
        if (a.repeat == R_ONCE) a.on = false;
        v.push_back(i);
    }
    return v;
}
std::string Alarms::save() const {
    std::string o = "ALARMS 1\r\n";
    for (const Alarm& a : items) o += rec({"L", I(a.time), I(a.date), I(a.repeat), I(a.on), I(a.sound), I(a.fired), a.msg});
    return o;
}
bool Alarms::load(const std::string& text) {
    items.clear();
    for (const std::string& l : lines(text)) {
        std::vector<std::string> f = splitRecord(l);
        if (f[0] != "L" || f.size() < 8) continue;
        Alarm a;
        a.time = std::clamp(toInt(f[1]), 0, 24 * 60 - 1);
        a.date = toInt(f[2]);
        a.repeat = std::clamp(toInt(f[3]), 0, R_COUNT - 1);
        a.on = f[4] == "1";
        a.sound = std::clamp(toInt(f[5], 1), 0, 2);
        a.fired = toLL(f[6]);
        a.msg = f[7];
        items.push_back(a);
    }
    return true;
}

// ================================================================ Notepad and Sticky Pad
std::string Notepad::save() const {
    std::string o = "NOTEPAD 1\r\n";
    for (const std::string& p : pages) o += rec({"N", p});
    return o;
}
bool Notepad::load(const std::string& text) {
    pages.clear();
    for (const std::string& l : lines(text)) {
        std::vector<std::string> f = splitRecord(l);
        if (f[0] == "N" && f.size() >= 2) pages.push_back(f[1]);
    }
    if (pages.empty()) pages.push_back("");
    return true;
}
std::string saveStickies(const std::vector<Sticky>& v) {
    std::string o = "STICKY 1\r\n";
    for (const Sticky& s : v) o += rec({"S", I(s.x), I(s.y), I(s.w), I(s.h), I(s.color), s.text});
    return o;
}
std::vector<Sticky> loadStickies(const std::string& text) {
    std::vector<Sticky> v;
    for (const std::string& l : lines(text)) {
        std::vector<std::string> f = splitRecord(l);
        if (f[0] != "S" || f.size() < 7) continue;
        Sticky s;
        s.x = toInt(f[1], 40);
        s.y = toInt(f[2], 40);
        s.w = std::max(60, toInt(f[3], 160));
        s.h = std::max(40, toInt(f[4], 120));
        s.color = (uint32_t)toLL(f[5]);
        s.text = f[6];
        v.push_back(s);
    }
    return v;
}

// ================================================================ Database
CardFile::CardFile() {
    labels = {"Name", "Company", "Address", "City, State, ZIP", "Phone", "Fax", "Birthday", "Notes"};
}
int CardFile::add(const std::vector<std::string>& r) {
    std::vector<std::string> x = r;
    x.resize(labels.size());
    recs.push_back(x);
    return (int)recs.size() - 1;
}
void CardFile::remove(int i) {
    if (i >= 0 && i < (int)recs.size()) recs.erase(recs.begin() + i);
}
int CardFile::find(const std::string& text, int from, int field) const {
    int n = (int)recs.size();
    if (!n || text.empty()) return -1;
    std::string t = lower(text);
    for (int k = 0; k < n; ++k) {
        int i = ((from + k) % n + n) % n;
        for (int f = 0; f < (int)recs[i].size(); ++f) {
            if (field >= 0 && f != field) continue;
            if (lower(recs[i][f]).find(t) != std::string::npos) return i;
        }
    }
    return -1;
}
void CardFile::sortBy(int field) {
    std::stable_sort(recs.begin(), recs.end(), [field](const std::vector<std::string>& a, const std::vector<std::string>& b) {
        std::string x = field < (int)a.size() ? lower(a[field]) : "", y = field < (int)b.size() ? lower(b[field]) : "";
        if (x.empty() != y.empty()) return y.empty();  // empty fields last
        return x < y;
    });
}
std::string CardFile::phone(int r) const {
    if (r < 0 || r >= (int)recs.size()) return "";
    for (int f = 0; f < (int)labels.size() && f < (int)recs[r].size(); ++f)
        if (lower(labels[f]).find("phone") != std::string::npos && !recs[r][f].empty()) return recs[r][f];
    return "";
}
std::string CardFile::save() const {
    std::string o = "DATABASE 1\r\nF";
    for (const std::string& l : labels) o += "|" + escField(l);
    o += "\r\n";
    for (const auto& r : recs) {
        o += "R";
        for (const std::string& f : r) o += "|" + escField(f);
        o += "\r\n";
    }
    return o;
}
bool CardFile::load(const std::string& text) {
    std::vector<std::string> L = lines(text);
    if (L.empty() || L[0].compare(0, 8, "DATABASE") != 0) return false;
    recs.clear();
    for (size_t i = 1; i < L.size(); ++i) {
        std::vector<std::string> f = splitRecord(L[i]);
        if (f[0] == "F" && f.size() >= 2) {
            labels.assign(f.begin() + 1, f.end());
            if (labels.size() > 8) labels.resize(8);
        } else if (f[0] == "R") {
            std::vector<std::string> r(f.begin() + 1, f.end());
            r.resize(labels.size());
            recs.push_back(r);
        }
    }
    return true;
}
std::string CardFile::toCSV() const {
    auto q = [](const std::string& s) {
        std::string o = "\"";
        for (char c : s) o += c == '"' ? std::string("\"\"") : std::string(1, c);
        return o + "\"";
    };
    std::string o;
    for (size_t i = 0; i < labels.size(); ++i) o += (i ? "," : "") + q(labels[i]);
    o += "\r\n";
    for (const auto& r : recs) {
        for (size_t i = 0; i < r.size(); ++i) o += (i ? "," : "") + q(r[i]);
        o += "\r\n";
    }
    return o;
}

// ================================================================ Calculator
std::string calcFormat(double v, int digits) {
    if (std::isnan(v) || std::isinf(v)) return "E";
    if (v == 0) return "0.";
    double a = std::fabs(v);
    if (a >= std::pow(10.0, digits)) return "E";
    int intDigits = a < 1 ? 1 : (int)std::floor(std::log10(a)) + 1;
    int dec = std::max(0, digits - intDigits);
    char b[64];
    snprintf(b, sizeof b, "%.*f", dec, v);
    std::string s = b;
    if (s.find('.') != std::string::npos) {
        while (s.back() == '0') s.pop_back();
    } else s += '.';
    if (s == "-0.") s = "0.";
    return s;
}
double Calc::cur() const { return entry.empty() ? shown : atof(entry.c_str()); }
double Calc::value() const { return cur(); }
std::string Calc::display() const {
    if (err) return "E";
    if (!entry.empty()) {
        std::string s = entry;
        if (s.find('.') == std::string::npos) s += '.';
        return s;
    }
    return calcFormat(shown, digits);
}
void Calc::print(double v, char mark) {
    std::string n = calcFormat(v, digits);
    if (n.size() < 16) n = std::string(16 - n.size(), ' ') + n;
    tape.push_back(n + " " + std::string(1, mark));
    if (tape.size() > 500) tape.erase(tape.begin());
}
void Calc::apply(char nextOp) {
    double v = cur();
    if (op == 0) acc = v;
    else if (op == '+') acc += v;
    else if (op == '-') acc -= v;
    else if (op == '*') acc *= v;
    else if (op == '/') {
        if (v == 0) {
            err = true;
            return;
        }
        acc /= v;
    }
    op = nextOp;
    shown = acc;
    entry.clear();
    if (std::fabs(acc) >= std::pow(10.0, digits)) err = true;
}
void Calc::key(char k) {
    if (err && k != 'C' && k != 'E') return;
    if ((k >= '0' && k <= '9') || k == '.') {
        if (fresh && entry.empty() && op == 0) acc = 0;
        if (k == '.' && entry.find('.') != std::string::npos) return;
        int nd = 0;
        for (char c : entry) nd += c >= '0' && c <= '9';
        if (nd >= digits) return;
        if (entry == "0" && k != '.') entry.clear();
        if (entry.empty() && k == '.') entry = "0";
        entry += k;
        fresh = false;
        return;
    }
    switch (k) {
        case '+': case '-': case '*': case '/': {
            if (entry.empty() && op != 0 && !fresh) {  // changing the operator
                op = k;
                if (!tape.empty()) tape.back().back() = k == '*' ? 'x' : k;
                return;
            }
            print(cur(), k == '*' ? 'x' : k);  // the tape writes x for times: * marks a total
            apply(k);
            fresh = false;
            return;
        }
        case '=': case '\r': {
            if (op == 0 && entry.empty()) return;
            print(cur(), '=');
            apply(0);
            if (err) return;
            tape.push_back("      ----------");
            print(acc, '*');
            fresh = true;
            return;
        }
        case '%': {
            double v = cur();
            double p = (op == '+' || op == '-') ? acc * v / 100 : v / 100;
            entry.clear();
            shown = p;
            print(p, '%');
            entry = calcFormat(p, digits);
            if (entry.back() == '.') entry.pop_back();
            return;
        }
        case 'N': {
            if (!entry.empty()) {
                if (entry[0] == '-') entry.erase(0, 1);
                else entry = "-" + entry;
            } else shown = -shown;
            return;
        }
        case 'S': {
            double v = cur();
            if (v < 0) {
                err = true;
                return;
            }
            shown = std::sqrt(v);
            entry = calcFormat(shown, digits);
            if (entry.back() == '.') entry.pop_back();
            return;
        }
        case 'B':
            if (!entry.empty()) entry.pop_back();
            if (entry == "-") entry.clear();
            return;
        case 'C':
            entry.clear();
            acc = shown = 0;
            op = 0;
            err = false;
            fresh = true;
            tape.push_back("               0 C");
            return;
        case 'E':
            entry.clear();
            if (err) {
                err = false;
                shown = acc = 0;
                op = 0;
            }
            return;
        case 'M': case 'm': {
            double v = cur();
            mem += k == 'M' ? v : -v;
            print(v, k);
            entry.clear();
            shown = v;
            return;
        }
        case 'R':
            entry = calcFormat(mem, digits);
            if (entry.back() == '.') entry.pop_back();
            if (entry == "E") entry = "0";
            return;
        case 'Z': mem = 0; return;
        case 'T':
            tape.push_back("      ----------");
            print(op ? acc : cur(), 'T');
            return;
    }
}

// ================================================================ Seek and Scan
bool wildMatch(const std::string& pat0, const std::string& name0) {
    if (pat0.find(';') != std::string::npos) {
        std::stringstream ss(pat0);
        std::string p;
        while (std::getline(ss, p, ';'))
            if (!trim(p).empty() && wildMatch(trim(p), name0)) return true;
        return false;
    }
    std::string pat = lower(pat0), name = lower(name0);
    if (pat == "*.*") pat = "*";
    size_t p = 0, n = 0, star = std::string::npos, mark = 0;
    while (n < name.size()) {
        if (p < pat.size() && (pat[p] == '?' || pat[p] == name[n])) {
            ++p;
            ++n;
        } else if (p < pat.size() && pat[p] == '*') {
            star = p++;
            mark = n;
        } else if (star != std::string::npos) {
            p = star + 1;
            n = ++mark;
        } else return false;
    }
    while (p < pat.size() && pat[p] == '*') ++p;
    // "NAME." matches a name without an extension, as on DOS / OS/2
    if (p + 1 == pat.size() && pat[p] == '.' && name.find('.') == std::string::npos) return true;
    return p == pat.size();
}
void Seek::start(const std::vector<std::string>& r, const std::string& pattern, const std::string& text, bool subdirs) {
    roots = r;
    rootAt = 0;
    stack.clear();
    hits.clear();
    files = dirs = matched = 0;
    pat = trim(pattern).empty() ? "*" : trim(pattern);
    txt = text;
    txtLower = lower(text);
    sub = subdirs;
    busy = true;
    current.clear();
}
void Seek::stop() {
    busy = false;
    stack.clear();
}
void Seek::scanFile(const std::string& path) {
    std::error_code ec;
    fs::path p = fs::u8path(path);
    auto sz = fs::file_size(p, ec);
    if (ec || sz > maxFileSize) return;
    std::ifstream f(p, std::ios::binary);
    if (!f) return;
    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.find('\0') != std::string::npos && data.find('\0') < 4096) return;  // a binary file
    int ln = 0, found = 0;
    size_t a = 0;
    while (a <= data.size() && found < 50) {
        size_t b = data.find('\n', a);
        if (b == std::string::npos) b = data.size();
        ++ln;
        std::string line = data.substr(a, b - a);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (lower(line).find(txtLower) != std::string::npos) {
            hits.push_back({path, ln, line.size() > 200 ? line.substr(0, 200) : line});
            ++found;
        }
        a = b + 1;
        if (b == data.size()) break;
    }
    if (found) ++matched;
}
bool Seek::step(int budget) {
    if (!busy) return false;
    while (budget > 0) {
        if (stack.empty()) {
            if (rootAt >= roots.size()) {
                busy = false;
                current.clear();
                return false;
            }
            Dir d;
            d.path = roots[rootAt++];
            stack.push_back(d);
        }
        Dir& d = stack.back();
        if (!d.listed) {
            d.listed = true;
            ++dirs;
            current = d.path;
            std::error_code ec;
            fs::directory_iterator it(fs::u8path(d.path), fs::directory_options::skip_permission_denied, ec), end;
            for (; !ec && it != end; it.increment(ec)) {
                std::error_code e2;
                bool isd = it->is_directory(e2) && !it->is_symlink(e2);
                d.names.push_back(it->path().filename().u8string() + (isd ? "/" : ""));
            }
            std::sort(d.names.begin(), d.names.end(), [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
            budget -= 5;
            continue;
        }
        if (d.at >= d.names.size()) {
            stack.pop_back();
            continue;
        }
        std::string nm = d.names[d.at++];
        std::string base = d.path;
        if (!base.empty() && base.back() != '/' && base.back() != '\\') base += '\\';
#ifndef _WIN32
        if (!base.empty() && base.back() == '\\') base.back() = '/';
#endif
        --budget;
        if (nm.back() == '/') {
            nm.pop_back();
            if (sub) {
                Dir nd;
                nd.path = base + nm;
                stack.push_back(nd);
            }
            continue;
        }
        ++files;
        if (!wildMatch(pat, nm)) continue;
        if (txt.empty()) {
            hits.push_back({base + nm, 0, ""});
            ++matched;
        } else {
            scanFile(base + nm);
            budget -= 20;
        }
        if (hits.size() >= 5000) {
            busy = false;
            return false;
        }
    }
    return true;
}

// ================================================================ Tune Editor
double Tune::freq(int pitch) { return 440.0 * std::pow(2.0, (pitch - 9) / 12.0); }
int Tune::ms(const Note& n) const { return (int)(60000.0 / std::max(20, tempo) * 4 / std::max(1, n.len)); }
std::string Tune::pitchName(int pitch) {
    if (pitch <= -100) return "Rest";
    static const char* n[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    int o = 4 + (int)std::floor(pitch / 12.0);
    int k = ((pitch % 12) + 12) % 12;
    return std::string(n[k]) + std::to_string(o);
}
std::string Tune::save() const {
    std::string o = rec({"TUNE", title, I(tempo)});
    for (const Note& n : notes) o += rec({"N", I(n.pitch), I(n.len)});
    return o;
}
bool Tune::load(const std::string& text) {
    std::vector<std::string> L = lines(text);
    if (L.empty()) return false;
    std::vector<std::string> h = splitRecord(L[0]);
    if (h[0] != "TUNE") return false;
    title = h.size() > 1 ? h[1] : "Untitled";
    tempo = h.size() > 2 ? std::clamp(toInt(h[2], 120), 20, 400) : 120;
    notes.clear();
    for (size_t i = 1; i < L.size(); ++i) {
        std::vector<std::string> f = splitRecord(L[i]);
        if (f[0] == "N" && f.size() >= 3) {
            Note n;
            n.pitch = toInt(f[1]);
            n.len = toInt(f[2], 4);
            if (n.len != 1 && n.len != 2 && n.len != 4 && n.len != 8 && n.len != 16) n.len = 4;
            notes.push_back(n);
        }
    }
    return true;
}

}  // namespace prod
