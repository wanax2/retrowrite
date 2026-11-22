// prod.h - the OS/2 Productivity folder's applets without their windows (no UI, no Windows):
// dates and times, the Daily Planner's entries (and the Planner Archive), the To-Do List (and its
// archive), Alarms, the Notepad's pages and Sticky Pad notes, the Database applet's card file,
// the Calculator with its paper tape, Seek and Scan Files, and the Tune Editor's tunes.
//
// Strings are UTF-8. Dates are yyyymmdd integers (20261021), times minutes after midnight.
// Each kind of data saves as text: one record per line, fields separated by '|' (escaped).
// apps/prod/os2/productivity.cpp draws them as OS/2 2.1 windows; tests/test_prod.cpp tests this.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace prod {

// ---------------------------------------------------------------- dates and times
int ymd(int y, int m, int d);
void split(int date, int& y, int& m, int& d);
bool validDate(int date);
int daysInMonth(int y, int m);
long dayNumber(int date);           // days since 1-Jan-1 (proleptic Gregorian)
int fromDayNumber(long n);
int addDays(int date, int n);
int addMonths(int date, int n);     // the day is clamped to the new month's length
int weekday(int date);              // 0 = Sunday
const char* monthName(int m);       // 1..12: "January"
const char* dayName(int wd);        // 0..6: "Sunday"
std::string dateText(int date);     // "10-21-26" (the OS/2 default mm-dd-yy)
std::string longDate(int date);     // "Wednesday, October 21, 2026"
std::string timeText(int minutes);  // "9:05a" / "12:30p" (the planners' short form); "" for -1
std::string time24(int minutes);    // "09:05"
// "10-21-26", "10/21/2026", "10-21" (this year); false if not a date
bool parseDate(const std::string& s, int defYear, int& date);
// "9", "9:30", "930", "9:30p", "21:30", "9pm"; empty -> -1 (no time). false if not a time
bool parseTime(const std::string& s, int& minutes);

// ---------------------------------------------------------------- records as text
std::string escField(const std::string& s);              // '|' '\' newline escaped
std::vector<std::string> splitRecord(const std::string& line);
std::vector<std::string> lines(const std::string& text);  // CRLF / LF; no trailing empty line

// ---------------------------------------------------------------- Daily Planner
enum Symbol { SYM_NONE = 0, SYM_PHONE, SYM_MEETING, SYM_LUNCH, SYM_TRAVEL, SYM_BIRTHDAY, SYM_HOLIDAY, SYM_COUNT };
const char* symbolName(int s);
struct PlanEntry {
    int date = 0;
    int start = -1, end = -1;       // minutes; -1 = no time (a note for the day)
    bool alarm = false;             // Alarms sounds it at the start time
    bool done = false;              // completed (shown struck through)
    int symbol = SYM_NONE;
    std::string text;
};
bool operator<(const PlanEntry& a, const PlanEntry& b);  // by date, start, end, text
struct Planner {
    std::vector<PlanEntry> items;   // the Daily Planner
    std::vector<PlanEntry> archive; // the Planner Archive
    std::vector<int> on(int date) const;     // indexes into items for that day, in time order
    int countOn(int date) const;
    int add(const PlanEntry& e);              // keeps items sorted; returns its index
    void remove(int i);
    int archiveBefore(int date);              // moves earlier days' entries to the archive
    int restore(int archiveIndex);            // back from the archive; returns its index in items
    bool overlaps(const PlanEntry& e, int except = -1) const;  // with another timed entry that day
    std::vector<int> search(const std::string& text) const;    // case-insensitive, all items
    std::string save() const;
    bool load(const std::string& text);
};

// ---------------------------------------------------------------- To-Do List
struct Todo {
    int prio = 3;                   // 1 (highest) .. 9
    int due = 0;                    // date, 0 = none
    std::string text;
    int created = 0;
    int doneDate = 0;               // set when completed (archive)
};
enum TodoSort { TS_PRIORITY = 0, TS_DATE, TS_TEXT };
struct TodoList {
    std::vector<Todo> items, archive;
    int sortBy = TS_PRIORITY;
    void sort();
    int add(const Todo& t);         // sorted in; returns its index
    void complete(int i, int today);  // -> archive
    bool overdue(int i, int today) const;
    std::string save() const;
    bool load(const std::string& text);
};

// ---------------------------------------------------------------- Alarms
enum Repeat { R_ONCE = 0, R_DAILY, R_WEEKDAYS, R_WEEKLY, R_MONTHLY, R_YEARLY, R_COUNT };
const char* repeatName(int r);
struct Alarm {
    int time = 0;                   // minutes
    int date = 0;                   // R_ONCE: the day; otherwise the first day (and the weekday / day of month)
    int repeat = R_ONCE;
    bool on = true;
    int sound = 1;                  // 0 none, 1 beeps, 2 tune
    std::string msg;
    long long fired = 0;            // yyyymmddhhmm it last went off
};
bool alarmOnDay(const Alarm& a, int date);
// the next date/time it goes off at or after (date, minute): yyyymmddhhmm, 0 = never
long long nextAlarm(const Alarm& a, int date, int minute);
struct Alarms {
    std::vector<Alarm> items;
    // alarms due at (date, minute) that have not gone off yet; marks them fired (a once alarm turns off)
    std::vector<int> due(int date, int minute);
    std::string save() const;
    bool load(const std::string& text);
};

// ---------------------------------------------------------------- Notepad and Sticky Pad
struct Notepad {
    std::vector<std::string> pages{""};    // each page's text, lines separated by '\n'
    std::string save() const;
    bool load(const std::string& text);
};
struct Sticky {
    std::string text;
    int x = 40, y = 40, w = 160, h = 120;  // where the note sits on the desktop (scale 1)
    uint32_t color = 0xFFFF80;
};
std::string saveStickies(const std::vector<Sticky>& v);
std::vector<Sticky> loadStickies(const std::string& text);

// ---------------------------------------------------------------- Database (a card file)
struct CardFile {
    std::vector<std::string> labels;       // up to 8 field names
    std::vector<std::vector<std::string>> recs;
    CardFile();                             // Name, Company, Address, City/State/ZIP, Phone, Fax, Birthday, Notes
    int fields() const { return (int)labels.size(); }
    int add(const std::vector<std::string>& r);
    void remove(int i);
    // the next record from `from` (wrapping) with `text` in any field (or in field `field` if >= 0)
    int find(const std::string& text, int from, int field = -1) const;
    void sortBy(int field);
    std::string phone(int rec) const;      // the first field whose label mentions "phone"
    std::string save() const;
    bool load(const std::string& text);
    std::string toCSV() const;
};

// ---------------------------------------------------------------- Calculator
class Calc {
public:
    // keys: 0-9 . + - * / = (or Enter), % (percent), N (+/-), S (square root), C (clear all),
    // E (clear entry), B (backspace), M (M+), m (M-), R (memory recall), Z (memory clear), T (total: tape subtotal)
    void key(char k);
    std::string display() const;
    bool memory() const { return mem != 0; }
    bool error() const { return err; }
    double value() const;
    std::vector<std::string> tape;          // "      12.50 +" lines, as the paper tape prints them
    int digits = 12;
private:
    std::string entry;                      // digits being typed ("" = showing acc / result)
    double acc = 0, mem = 0, shown = 0;
    char op = 0;
    bool err = false, fresh = true;
    double cur() const;
    void apply(char nextOp);
    void print(double v, char mark);
};
std::string calcFormat(double v, int digits);

// ---------------------------------------------------------------- Seek and Scan Files
bool wildMatch(const std::string& pattern, const std::string& name);  // * ? ; case-insensitive; "a;b" either
struct SeekHit {
    std::string path;
    int line = 0;                   // 0: the name matched (no text search)
    std::string text;               // the line where the text was found
};
class Seek {
public:
    void start(const std::vector<std::string>& roots, const std::string& pattern, const std::string& text, bool subdirs = true);
    // works through up to `budget` directory entries / file lines; false when finished
    bool step(int budget = 400);
    void stop();
    bool running() const { return busy; }
    std::vector<SeekHit> hits;
    int files = 0, dirs = 0, matched = 0;
    std::string current;            // the directory being searched
    size_t maxFileSize = 4u << 20;
private:
    struct Dir { std::string path; std::vector<std::string> names; size_t at = 0; bool listed = false; };
    std::vector<Dir> stack;
    std::vector<std::string> roots;
    size_t rootAt = 0;
    std::string pat, txt, txtLower;
    bool sub = true, busy = false;
    void scanFile(const std::string& path);
};

// ---------------------------------------------------------------- Tune Editor
struct Note {
    int pitch = 0;                  // semitones from middle C (0 = C4); -100 = rest
    int len = 4;                    // 1 whole, 2 half, 4 quarter, 8 eighth, 16 sixteenth
};
struct Tune {
    std::string title = "Untitled";
    int tempo = 120;                // quarter notes a minute
    std::vector<Note> notes;
    static double freq(int pitch);  // Hz (A4 = 440)
    int ms(const Note& n) const;
    static std::string pitchName(int pitch);   // "C4", "F#5", "Rest"
    std::string save() const;
    bool load(const std::string& text);
};

std::string lower(const std::string& s);

}  // namespace prod
