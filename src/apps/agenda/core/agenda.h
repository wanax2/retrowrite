// agenda.h - the personal information manager's engine (no UI, no Windows): Lotus Agenda's model of
// free-form items filed into a hierarchy of categories, shown through views.
//
//   Item      a line or two of text (up to 350 characters) with an optional note, assigned to any
//             number of categories, with date values (Entry, When, Done) and numeric values.
//   Category  a node of the hierarchy under MAIN. Standard categories file items; date and numeric
//             categories hold a value per item; unindexed ones are just headings. Items assigned to a
//             child count as assigned to its parents. "Exclusive children": an item can be under one
//             child only. A category can match item text (its name, short name and "also match"
//             words) and then files matching items by itself.
//   View      sections (one category each: its items, recursively) and columns (a category whose
//             assigned children - or, for a date or numeric category, the value - show per item).
//
// Dates in item text ("call Sarah next Tuesday at 3pm", "report due 5/30") set the item's When date.
// Files are saved in a text format (.AGX) that keeps everything; text and CSV can be exported and
// plain text lines imported as items.
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ag {

// ---------------------------------------------------------------- dates
struct When {
    int jd = 0;     // Julian day number; 0 = no date
    int min = -1;   // minutes after midnight; -1 = no time
    bool empty() const { return jd == 0; }
    bool operator<(const When& o) const { return jd != o.jd ? jd < o.jd : min < o.min; }
    bool operator==(const When& o) const { return jd == o.jd && min == o.min; }
};
int julian(int y, int m, int d);          // 0 if invalid
void fromJulian(int jd, int& y, int& m, int& d);
int weekday(int jd);                      // 0 = Sunday
int daysInMonth(int y, int m);
int addMonths(int jd, int n);
// "10/20/26" (style 0), "10/20/26 2:30pm" when there is a time; style 1: "Tue Oct 20, 2026"
std::string fmtWhen(const When& w, int style = 0);
std::string fmtTime(int min);             // "2:30pm"
// Finds a date and/or time in free text. today/nowMin are the reference point. On success the
// matched text is at [*at, *at + *len) when those are given.
bool findDate(const std::string& text, int today, When& out, size_t* at = nullptr, size_t* len = nullptr);
// A date typed into a date column or box: the whole text must be a date ("" fails).
bool parseDate(const std::string& text, int today, When& out);

// ---------------------------------------------------------------- the model
enum CatType { CT_STANDARD = 0, CT_UNINDEXED, CT_DATE, CT_NUMERIC };

struct Category {
    int id = 0;
    std::string name, shortName, alsoMatch, note;
    int parent = -1;
    std::vector<int> kids;
    int type = CT_STANDARD;
    bool matchName = true;    // assign items whose text mentions it
    bool exclusive = false;   // its children are mutually exclusive
    bool discarded = false;
};

struct Item {
    int id = 0;
    int order = 0;                    // entry order
    std::string text, note;
    std::set<int> cats;               // explicit standard assignments
    std::set<int> off;                // assignments the user broke (text matching must not redo them)
    std::map<int, When> dates;        // date category -> value
    std::map<int, double> nums;       // numeric category -> value
    bool discarded = false;
    bool marked = false;              // F5 MARK (not saved)
};

struct Column {
    int head = 0;
    int width = 14;
};

enum SortBy { SORT_NONE = 0, SORT_ALPHA, SORT_WHEN, SORT_ENTRY, SORT_COLUMN };

struct View {
    std::string name;
    std::vector<int> sections;        // section head categories
    std::vector<Column> cols;
    int sort = SORT_NONE;
    bool descending = false;
    bool hideEmpty = false;           // sections with no items
    bool hideDone = false;            // items with a Done date
    bool showHeads = true;            // column heads on each section head line
    bool numberItems = false;
};

class File {
public:
    std::string path;                 // UTF-8; "" = not saved yet
    std::vector<Category> cats;       // index = id
    std::vector<Item> items;          // index = id
    std::vector<View> views;
    int curView = 0;
    int MAIN = 0, ENTRY = 1, WHEN = 2, DONE = 3;
    bool dirty = false;
    std::vector<int> discardedItems;  // for Item Undisc (most recent last)
    std::function<int()> today;       // Julian day (default: the system clock)
    std::function<int()> nowMin;      // minutes after midnight

    File();
    void clear();                     // a new file: MAIN, Entry, When, Done, Initial Section, Initial View
    void sample();                    // the starter file shown the first time

    // categories
    int addCategory(const std::string& name, int parent, int type = CT_STANDARD, int after = -1);
    int find(const std::string& name) const;          // name or short name, case-insensitive; -1
    int findUnder(const std::string& name, int head) const;  // a descendant of head (or head)
    std::vector<int> completions(const std::string& prefix, int head) const;  // descendants starting with prefix
    bool isUnder(int c, int ancestor) const;          // c == ancestor or a descendant
    std::vector<int> descendants(int c) const;        // depth first, without c
    int depth(int c) const;
    std::string pathOf(int c) const;                  // "People:Sarah"
    void discardCategory(int c);                      // with its children
    bool moveCategory(int c, int newParent, int index);  // index among the new parent's children (-1 = last)
    bool builtIn(int c) const { return c == MAIN || c == ENTRY || c == WHEN || c == DONE; }
    std::vector<int> outline() const;                 // every live category, depth first from MAIN

    // items
    int addItem(const std::string& text, int sectionHead = -1);
    void setText(int it, const std::string& text);    // re-matches categories and the When date
    bool assigned(int it, int c) const;               // explicitly or through a child
    void assign(int it, int c);
    void unassign(int it, int c);                     // c and its descendants
    void autoAssign(int it);                          // files the item under the categories its text names
    void textDate(int it, const std::string& oldText); // the When date from the text
    void setDone(int it, bool done);
    bool done(int it) const;
    void discardItem(int it);
    int undiscard();                                  // the last discarded item, or -1
    std::vector<int> assignedUnder(int it, int head) const;  // the categories under head the item is filed in
    std::vector<int> liveItems() const;

    // views
    View& view() { return views[curView]; }
    std::vector<int> sectionItems(const View& v, int section) const;  // sorted, filtered
    std::string cellText(int it, const Column& c) const;
    bool setCell(int it, const Column& c, const std::string& text, std::string& err);  // date / numeric
    int addView(const std::string& name, const std::vector<int>& sections);

    // files
    bool save(std::string& err);
    bool saveAs(const std::string& p, std::string& err);
    bool load(const std::string& p, std::string& err);
    std::string exportText(bool notes) const;          // the current view as text
    std::string exportCSV() const;                     // every item, one column per top-level category
    int importText(const std::string& text, int sectionHead);  // one item per line; returns the count
};

// utilities
std::string lowerS(std::string s);
std::string trimS(const std::string& s);
int u8count(const std::string& s);
// word-wraps UTF-8 text to width characters: the byte ranges of each line
std::vector<std::pair<size_t, size_t>> wrapText(const std::string& s, int width);

}  // namespace ag
