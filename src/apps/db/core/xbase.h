// xbase.h - the database app's engine (no UI, no Windows): dBASE III PLUS tables (.DBF with .DBT
// memos and .NDX indexes), the xBase expression language, the dot-prompt commands and .PRG
// programs.
//
// The engine runs commands and programs and talks to the screen through Console (a text grid it
// writes into). Commands that need the user - BROWSE, EDIT, APPEND, CREATE, READ, WAIT, ACCEPT,
// ASSIST ... - stop the engine with a Request; the look does the screen work and calls resume().
// Strings are UTF-8 in memory and code page 437 in the files.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace xb {

// ================================================================ values
struct Val {
    char t = 'U';   // C character, N numeric, D date, L logical, U undefined
    std::string s;  // C
    double n = 0;   // N; D: Julian day number (0 = blank date)
    bool b = false; // L
    int dec = 0;    // N: decimals to show (dBASE carries them through arithmetic)
    int w = 0;      // N/C from a field: its width (? and LIST print fields at their width)
    static Val C(const std::string& v) { Val x; x.t = 'C'; x.s = v; return x; }
    static Val N(double v, int dec = 0) { Val x; x.t = 'N'; x.n = v; x.dec = dec; return x; }
    static Val D(double jd) { Val x; x.t = 'D'; x.n = jd; return x; }
    static Val L(bool v) { Val x; x.t = 'L'; x.b = v; return x; }
};
double julian(int y, int m, int d);               // 0 if invalid
void fromJulian(double jd, int& y, int& m, int& d);
int dow(double jd);                               // 1 = Sunday
std::string upperS(std::string s);
std::string trimR(std::string s);
std::string trimL(std::string s);
int u8len(const std::string& s);
std::string u8sub(const std::string& s, int from, int n);  // characters
std::string padR(const std::string& s, int w);    // pad / cut to w characters
std::string cp437ToUtf8(const std::string& s);
std::string utf8ToCp437(const std::string& s);

// ================================================================ tables
struct Field {
    std::string name;  // upper case, at most 10 characters
    char type = 'C';   // C N D L M
    int len = 10, dec = 0;
    int offset = 0;    // in the record, after the deletion flag
};

struct Index {
    std::string expr;      // key expression as written
    std::string path;      // .NDX file (UTF-8 path)
    bool unique = false;
    char keyType = 'C';    // C, N or D
    int keyLen = 0;
    std::vector<int> order;            // record numbers (1-based) in key order
    std::vector<std::string> ckeys;    // C keys, parallel to order
    std::vector<double> nkeys;         // N/D keys
    bool stale = true;
};

class Table {
public:
    std::string path;              // .DBF (UTF-8)
    std::string alias;
    std::vector<Field> fields;
    int recLen = 1;                // including the deletion flag
    std::vector<std::string> recs; // raw record bytes
    std::map<long long, std::string> memo;  // (record << 8 | field) -> memo text, loaded with the table
    int lastUpdate[3] = {0, 0, 0}; // yy mm dd
    bool dirty = false;
    bool hasMemo() const;
    int count() const { return (int)recs.size(); }
    int fieldIndex(const std::string& name) const;  // -1
    Val get(int rec, int f) const;                  // rec 1-based
    void put(int rec, int f, const Val& v);
    std::string raw(int rec, int f) const;          // the field's text as stored (decoded)
    bool deleted(int rec) const { return rec >= 1 && rec <= count() && recs[rec - 1][0] == '*'; }
    void setDeleted(int rec, bool d);
    int appendBlank();
    void layout();                                  // offsets and recLen from fields
    std::string blankRecord() const;
    bool load(const std::string& path, std::string& err);
    bool save(std::string& err);
    static bool create(const std::string& path, const std::vector<Field>& fields, std::string& err);
};

// ================================================================ the screen
struct Console {
    int w = 80, h = 25;
    std::vector<char32_t> ch;
    std::vector<uint8_t> at;
    int row = 0, col = 0;
    int scrollBottom = 21;      // output scrolls in rows 0..scrollBottom
    uint8_t attr = 0x07, attrHi = 0x70;  // SET COLOR TO standard, enhanced
    Console() { resize(80, 25); }
    void resize(int W, int H);
    void clear();
    void clearRegion(int r1, int c1, int r2, int c2);
    void put(int r, int c, const std::string& utf8, uint8_t a);
    void out(const std::string& utf8);      // at the cursor; '\n' starts a new line, scrolling
    void newline();
    void box(int r1, int c1, int r2, int c2, bool dbl, uint8_t a);
    std::vector<std::string> alternate;     // SET ALTERNATE: lines written while on
    bool altOn = false;
    std::string altLine;
};

struct Get {
    int row = 0, col = 0;
    std::string var;          // memory variable or field name
    int area = -1, field = -1; // a field of a work area (else a variable)
    std::string picture;      // PICTURE clause (partly honoured: !, 9, #, A, X, L, Y, @! etc.)
    std::string range;        // RANGE lo,hi (as text, checked by the look)
    char type = 'C';
    int width = 10, dec = 0;
    std::string buf;          // what is being edited (display form)
};

enum ReqType {
    RQ_NONE = 0,
    RQ_WAIT,       // prompt; any key -> resume(key)
    RQ_ACCEPT,     // prompt; text -> var
    RQ_INPUT,      // prompt; expression -> var
    RQ_READ,       // edit the GETs
    RQ_BROWSE, RQ_EDIT, RQ_APPEND,   // full-screen on the current area (rec / fields / scope in req)
    RQ_CREATE,     // structure editor: new file (path) or MODIFY STRUCTURE of the current area
    RQ_MODIFY_STRUCT,
    RQ_MODIFY_FILE,  // MODIFY COMMAND / FILE: text editor on path
    RQ_ASSIST, RQ_HELP,
    RQ_CONFIRM,    // Y/N question (SET SAFETY: "... already exists, overwrite it? (Y/N)")
    RQ_PAGE,       // DISPLAY paging: "Press any key to continue..."
    RQ_QUIT,
};
struct Request {
    ReqType type = RQ_NONE;
    std::string prompt, var, path, topic;
    std::vector<std::string> fields;   // BROWSE FIELDS, EDIT FIELDS
    int rec = 0;
    bool noAppend = false;
};

// ================================================================ the engine
struct Node;
using NodeP = std::shared_ptr<Node>;
struct XbError {   // an error while running a command ("Variable not found.")
    std::string msg;
};

struct Area {
    std::unique_ptr<Table> t;
    int rec = 1;                 // current record (count()+1 = EOF)
    bool eof = true, bof = false, found = false;
    std::vector<Index> idx;      // SET INDEX TO; the master is idx[order-1]
    int order = 0;               // 0 = natural order
    std::string filter;          // SET FILTER TO
    NodeP filterNode;
    std::string locateFor;       // LOCATE condition (for CONTINUE)
    std::string locateWhile;
    int locateNext = -1;
};

struct Frame {                   // a running program
    std::string path;
    std::vector<std::string> lines;
    std::vector<int> lineNo;     // source line of each (joined) line
    int pc = 0;
    std::vector<int> match;      // IF -> ELSE or ENDIF, ELSE -> ENDIF, DO WHILE <-> ENDDO, DO CASE -> ENDCASE,
                                 // CASE / OTHERWISE -> ENDCASE
    std::vector<int> loop;       // the DO WHILE a line is inside (-1)
    std::vector<int> caseOf;     // CASE / OTHERWISE / ENDCASE -> its DO CASE
    std::vector<std::string> params;  // PARAMETERS names wait for these values
    std::vector<Val> args;
    std::vector<std::string> privates;  // variables to release at RETURN
};

class Engine {
public:
    Engine();
    Console con;
    std::vector<Area> areas;     // 10 work areas
    int cur = 0;
    std::map<std::string, Val> vars;   // memory variables (upper case)
    std::vector<Get> gets;
    // SET options
    bool talk = true, bell = true, safety = true, deleted = false, exact = false, heading = true, status = true,
         confirm = false, century = false, escape = true, menu = true, intensity = true, echo = false;
    int decimals = 2;
    std::string dateFmt = "AMERICAN";
    std::string defaultDir;       // SET DEFAULT TO / the current directory (UTF-8, ends without slash)
    std::string message;          // the look's message line
    std::vector<std::string> history;

    // running
    Request req;                  // set when the engine waits for the look
    bool running() const { return !frames.empty(); }
    void command(const std::string& line);   // a command typed at the dot prompt
    bool step(int budget = 20000);           // run a program; false when it stopped or waits
    void resume(const std::string& answer);  // after a Request
    void cancel();                           // Esc: stop the program
    bool quitRequested = false;
    std::string lastError;
    std::function<std::vector<std::string>(const std::string& dir, const std::string& pattern)> listFiles;
    std::function<std::string()> clock;     // "HH:MM:SS"
    std::function<double()> today;           // Julian day

    // expressions
    NodeP parse(const std::string& src, std::string& err);
    Val eval(const NodeP& n);
    Val evalStr(const std::string& src, std::string& err);
    std::string str(const Val& v, bool forPrint = true);   // as ? prints it
    std::string dateStr(double jd) const;
    double parseDate(const std::string& s) const;

    // work areas
    Area& A() { return areas[cur]; }
    Table* T() { return areas[cur].t.get(); }
    bool use(const std::string& file, const std::vector<std::string>& ndx, const std::string& alias, std::string& err);
    void closeArea(int i);
    void closeAll();
    void flushAll();
    void go(int rec);
    void top();
    void bottom();
    void skip(int n);
    bool visible(int rec);         // filter and SET DELETED
    void rebuildIndex(Area& a, Index& ix);
    void indexesChanged(Area& a);  // after a record changes: indexes need rebuilding
    bool seek(const Val& key);
    std::string fullPath(const std::string& name, const std::string& ext) const;
    void setVar(const std::string& name, const Val& v);
    bool getVar(const std::string& name, Val& v) const;
    int findArea(const std::string& aliasOrNumber) const;
    void writeGets(const std::vector<std::string>& values);  // after READ (display-form text per GET)
    Val fromText(const std::string& text, char type, int dec);  // a GET/field edit buffer -> value
    std::string toEditText(const Val& v, char type, int len, int dec);

    // errors
    void error(const std::string& msg);
    std::string errorLine;        // the command that failed (for the "?" line)
    bool wantHelp = false;        // "Do you want some help? (Y/N)" answered Y: the look shows HELP on helpTopic
    std::string helpTopic;

    // for the structure editor and full-screen commands
    bool createTable(const std::string& path, const std::vector<Field>& fields, std::string& err);
    bool modifyStructure(const std::vector<Field>& fields, std::string& err);
    void afterFullScreen();       // after BROWSE/EDIT/APPEND: save, rebuild indexes
    std::vector<std::string> pendingOut;  // DISPLAY: lines still to show after "Press any key"
    std::string curDrive() const;

private:
    std::vector<Frame> frames;
    bool exec(const std::string& line);   // false = error (already reported) or stop
    std::string macro(const std::string& line);
    bool doList(const std::string& rest, bool display);
    bool scopeLoop(const std::string& rest, const std::function<bool(int)>& each, bool defaultAll,
                   std::string* remaining = nullptr);
    void startProgram(const std::string& path, const std::vector<Val>& args);
    void buildMatch(Frame& f);
    void endProgram();
    bool jump(Frame& f, int line);
    std::string pendingVar;
    int pageLines = 0;
    std::function<void(const std::string&)> afterConfirm;
    bool execFlow(Frame& f, const std::string& line, bool& handled);
    void outLines(const std::vector<std::string>& lines, bool page);
    void say(const std::string& line);   // a line of output (SET TALK messages too)
};

}  // namespace xb
