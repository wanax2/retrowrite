// dbase.cpp - dBASE III PLUS (Ashton-Tate, 1986), the DOS database: the dot prompt with the
// status bar and message line, the Assistant (ASSIST) menus, CREATE / MODIFY STRUCTURE, BROWSE,
// EDIT and APPEND screens, @ SAY ... GET with READ, the program editor (MODIFY COMMAND), HELP,
// and the function keys F1-F10.
//
// The engine (apps/db/core) holds the work areas and runs commands and programs; it stays alive
// for the whole session, so switching to another look and back keeps the files open.
#include <windows.h>
#include <cmath>
#include <cstdio>
#include "look.h"
#include "xbase.h"

using namespace look;

void dbaseInitEngine(App& a);

namespace {

xb::Engine& engine() {
    static xb::Engine e;
    return e;
}

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

// ---------------------------------------------------------------- help text
struct HelpEntry {
    const char* name;
    const char* syntax;
    const char* text;
};
const HelpEntry kHelp[] = {
    {"?", "? [<expression list>]", "Displays the expressions on a new line. ?? displays them on the current line."},
    {"@", "@ <row>,<col> [SAY <exp> [PICTURE <clause>]] [GET <variable> [PICTURE <clause>] [RANGE <lo>,<hi>]]",
     "Displays at a screen position; GET makes an entry field that READ lets the user fill in. @ r,c CLEAR clears from r,c;\n@ r1,c1 TO r2,c2 [DOUBLE] draws a box."},
    {"ACCEPT", "ACCEPT [<prompt>] TO <memvar>", "Waits for a line of text and stores it in a character memory variable."},
    {"APPEND", "APPEND [BLANK]  /  APPEND FROM <file> [FOR <condition>] [SDF / DELIMITED [WITH <delimiter>]]",
     "Adds records at the end of the database file: full-screen, one blank record, or from another file\n(a .DBF, a fixed-width SDF text file, or a delimited text file)."},
    {"ASSIST", "ASSIST", "The Assistant: pull-down menus that build and run commands for you. F2 also starts it."},
    {"AVERAGE", "AVERAGE [<numeric exp list>] [<scope>] [FOR <condition>] [WHILE <condition>] [TO <memvar list>]",
     "Computes the average of numeric expressions over the records in scope."},
    {"BROWSE", "BROWSE [FIELDS <field list>] [NOAPPEND]",
     "Full-screen view of many records at once. Arrows move, Ctrl-U marks a record for deletion, F10 shows the\nBROWSE menu (Top, Bottom, Record No.), Ctrl-End saves and leaves, Esc leaves."},
    {"CANCEL", "CANCEL", "Stops the running program and returns to the dot prompt."},
    {"CLEAR", "CLEAR [ALL / GETS / MEMORY]", "Clears the screen (and the GETs); ALL also closes the files and releases variables."},
    {"CLOSE", "CLOSE DATABASES / INDEX / ALTERNATE / ALL", "Closes files."},
    {"CONTINUE", "CONTINUE", "Finds the next record that matches the last LOCATE."},
    {"COPY", "COPY TO <file> [FIELDS <list>] [<scope>] [FOR ...] [SDF / DELIMITED]  /  COPY STRUCTURE TO <file>  /  COPY FILE <a> TO <b>",
     "Copies records (or just the structure, or a whole file) to another file."},
    {"COUNT", "COUNT [<scope>] [FOR <condition>] [WHILE <condition>] [TO <memvar>]", "Counts records."},
    {"CREATE", "CREATE <file>", "Creates a new database file: you describe its fields on the structure screen."},
    {"DELETE", "DELETE [<scope>] [FOR <condition>]  /  DELETE FILE <file>",
     "Marks records for deletion (PACK removes them, RECALL brings them back)."},
    {"DIR", "DIR [<drive:>][<path>][<skeleton>]", "Lists the database files, or the files that match a skeleton such as *.PRG."},
    {"DISPLAY", "DISPLAY [<scope>] [<expression list>] [FOR ...] [WHILE ...] [OFF]  /  DISPLAY STRUCTURE / STATUS / MEMORY / HISTORY",
     "Shows records (the current one unless a scope is given), pausing at each screenful."},
    {"DO", "DO <program> [WITH <parameter list>]", "Runs a program (.PRG). In a program: DO WHILE ... ENDDO and DO CASE ... ENDCASE."},
    {"EDIT", "EDIT [<record number>] [FIELDS <list>]",
     "Edits records one at a time. PgUp/PgDn move between records, Ctrl-U deletes, Ctrl-End saves, Esc leaves."},
    {"ERASE", "ERASE <file>", "Deletes a file from the disk."},
    {"FIND", "FIND <literal>", "Finds the first record whose index key starts with the text (the file must be indexed)."},
    {"GO", "GO / GOTO <record number> / TOP / BOTTOM", "Moves to a record."},
    {"HELP", "HELP [<keyword>]", "Shows this help. F1 also starts it."},
    {"IF", "IF <condition> ... [ELSE ...] ENDIF", "Runs commands depending on a condition (in programs)."},
    {"INDEX", "INDEX ON <key expression> TO <index file> [UNIQUE]",
     "Builds an index (.NDX) so the records appear in key order and SEEK / FIND can find them fast."},
    {"INPUT", "INPUT [<prompt>] TO <memvar>", "Waits for an expression and stores its value."},
    {"LIST", "LIST [<scope>] [<expression list>] [FOR ...] [WHILE ...] [OFF]  /  LIST STRUCTURE / STATUS / MEMORY / HISTORY",
     "Shows records (all of them unless a scope is given) without pausing."},
    {"LOCATE", "LOCATE [<scope>] FOR <condition>", "Finds the first record that matches; CONTINUE finds the next."},
    {"MODIFY", "MODIFY STRUCTURE  /  MODIFY COMMAND <file>",
     "Changes the fields of the database in use, or edits a program file with the dBASE editor."},
    {"PACK", "PACK", "Removes the records marked for deletion."},
    {"PARAMETERS", "PARAMETERS <memvar list>", "In a program: receives the values passed by DO ... WITH."},
    {"QUIT", "QUIT", "Closes all files and leaves dBASE III PLUS."},
    {"READ", "READ", "Lets the user fill in the @ ... GET fields."},
    {"RECALL", "RECALL [<scope>] [FOR <condition>]", "Removes the deletion mark."},
    {"REINDEX", "REINDEX", "Rebuilds the open indexes."},
    {"RELEASE", "RELEASE <memvar list> / ALL [LIKE / EXCEPT <skeleton>]", "Deletes memory variables."},
    {"RENAME", "RENAME <old file> TO <new file>", "Renames a file."},
    {"REPLACE", "REPLACE [<scope>] <field> WITH <exp> [, <field> WITH <exp> ...] [FOR ...] [WHILE ...]",
     "Changes field contents (the current record unless a scope is given)."},
    {"RETURN", "RETURN", "Ends a program and goes back to the one that called it."},
    {"SEEK", "SEEK <expression>", "Finds the first record whose index key matches the expression."},
    {"SELECT", "SELECT <work area / alias>", "Chooses one of the ten work areas (1-10 or A-J)."},
    {"SET", "SET <option> ON / OFF  /  SET <option> TO <value>",
     "TALK BELL SAFETY DELETED EXACT HEADING STATUS CONFIRM CENTURY ESCAPE MENU  ON/OFF\nDATE AMERICAN/ANSI/BRITISH/FRENCH/GERMAN/ITALIAN   DECIMALS TO n   DEFAULT TO drive/dir\nCOLOR TO standard,enhanced   INDEX TO list   ORDER TO n   FILTER TO condition   ALTERNATE TO file / ON / OFF"},
    {"SKIP", "SKIP [<number>]", "Moves forward (or back, with a negative number) through the records."},
    {"SORT", "SORT TO <file> ON <field> [/A][/D][/C] [, <field> ...] [<scope>] [FOR ...]",
     "Writes the records in a new order to another file."},
    {"STORE", "STORE <expression> TO <memvar list>   or   <memvar> = <expression>", "Stores a value in memory variables."},
    {"SUM", "SUM [<numeric exp list>] [<scope>] [FOR ...] [WHILE ...] [TO <memvar list>]", "Totals numeric expressions."},
    {"TEXT", "TEXT ... ENDTEXT", "In a program: displays the lines between as they are."},
    {"TYPE", "TYPE <file>", "Displays a text file."},
    {"USE", "USE [<file>] [INDEX <index file list>] [ALIAS <alias>]", "Opens a database file in the current work area."},
    {"WAIT", "WAIT [<prompt>] [TO <memvar>]", "Waits for a key."},
    {"ZAP", "ZAP", "Removes all the records."},
    {"FUNCTIONS", "Functions",
     "ABS ASC AT BOF CDOW CHR CMONTH COL CTOD DATE DAY DBF DELETED DOW DTOC DTOS EOF EXP FIELD FILE FOUND\n"
     "IIF INT ISALPHA ISLOWER ISUPPER LEFT LEN LOG LOWER LTRIM LUPDATE MAX MIN MOD MONTH NDX RECCOUNT\n"
     "RECNO RECSIZE REPLICATE RIGHT ROUND ROW RTRIM SPACE SQRT STR STUFF SUBSTR TIME TRANSFORM TRIM TYPE\n"
     "UPPER VAL YEAR\n\nOperators: + - * / ** ^   = <> # < > <= >= $ (is contained in)   .AND. .OR. .NOT."},
};
const int kHelpN = (int)(sizeof kHelp / sizeof *kHelp);

// ---------------------------------------------------------------- one field being edited
struct FieldEdit {
    std::u32string buf;
    int cur = 0;
    char type = 'C';
    bool upper = false;   // PICTURE "@!"
    bool changed = false;
    bool clearOnType = false;  // the first character typed replaces the whole field (structure widths)
    void set(const std::string& s, char t) {
        buf = U8(s);
        cur = 0;
        type = t;
        changed = false;
    }
    int width() const { return (int)buf.size(); }
    bool literal(int i) const { return type == 'D' && i < (int)buf.size() && (buf[i] == U'/' || buf[i] == U'.' || buf[i] == U'-'); }
    // a typed character; false if it does not fit the field type
    bool type_(char32_t c, bool insert) {
        if (buf.empty()) return false;
        if (type == 'N' && !((c >= U'0' && c <= U'9') || c == U'.' || c == U'-' || c == U' ')) return false;
        if (type == 'D' && !(c >= U'0' && c <= U'9')) return false;
        if (type == 'L') {
            char32_t u = upc(c);
            if (u != U'T' && u != U'F' && u != U'Y' && u != U'N') return false;
            c = u;
        }
        if (upper) c = upc(c);
        if (clearOnType) {
            clearOnType = false;
            clear();
        }
        while (literal(cur)) ++cur;
        if (cur >= (int)buf.size()) return false;
        if (insert && type == 'C') {
            buf.insert(buf.begin() + cur, c);
            buf.pop_back();
        } else buf[cur] = c;
        ++cur;
        while (literal(cur)) ++cur;
        changed = true;
        return true;
    }
    void left() {
        if (cur > 0) --cur;
        while (cur > 0 && literal(cur)) --cur;
    }
    void right() {
        if (cur < (int)buf.size()) ++cur;
        while (literal(cur)) ++cur;
    }
    void backspace() {
        if (cur == 0) return;
        left();
        del();
    }
    void del() {
        if (cur >= (int)buf.size() || literal(cur)) return;
        if (type == 'C') {
            buf.erase(cur, 1);
            buf.push_back(U' ');
        } else buf[cur] = U' ';
        changed = true;
    }
    void clear() {
        for (int i = 0; i < (int)buf.size(); ++i)
            if (!literal(i)) buf[i] = U' ';
        cur = 0;
        changed = true;
    }
    bool atEnd() const { return cur >= (int)buf.size(); }
};

// a box that lists choices (ASSIST and the BROWSE menu)
struct PickBox {
    std::vector<std::string> items;
    std::vector<bool> dim;
    int sel = 0;
    int x = 0, y = 0;
    std::string title;
};

// the engine is shared with the dBASE IV Control Center look (apps/db/dos/dbase4cc.cpp)
void dbaseInitEngineImpl(App& A) {
    static bool started = false;
    xb::Engine& X = engine();
    if (started) return;
    started = true;
    X.defaultDir = toUtf8(fromW(A.cwd()));
    X.listFiles = [](const std::string& dir, const std::string& pat) {
        std::vector<std::string> v;
        for (const DirEntry& d : listDir(utf8ToW(dir), utf8ToW(pat)))
            if (!d.dir) v.push_back(toUtf8(fromW(d.name)));
        std::sort(v.begin(), v.end());
        return v;
    };
    X.clock = [] {
        SYSTEMTIME t;
        GetLocalTime(&t);
        char b[16];
        std::snprintf(b, sizeof b, "%02d:%02d:%02d", t.wHour, t.wMinute, t.wSecond);
        return std::string(b);
    };
    X.today = [] {
        SYSTEMTIME t;
        GetLocalTime(&t);
        return xb::julian(t.wYear, t.wMonth, t.wDay);
    };
    if (A.opt("dbase.screen", 0) == 1) {
        X.con.attr = 0x1F;
        X.con.attrHi = 0x70;
    }
    X.con.clear();
    X.con.row = 0;
}

class DBaseTheme : public LookBase {
public:
    explicit DBaseTheme(App& a, bool foxPro = false, bool clipper = false) : LookBase(a), X(engine()), fox(foxPro), clip(clipper) {
        dbaseInitEngine(A);
        if (clip) {  // a DOS prompt: no status bar, plain grey on black
            savedStatus = X.status;
            X.status = false;
            X.con.attr = 0x07;
            X.con.attrHi = 0x70;
            X.con.clear();
            X.con.row = X.con.col = 0;
            X.con.out("Clipper Summer '87 (a RetroWrite look after Nantucket's Clipper, 1987)");
            X.con.newline();
            X.con.out("CLIPPER name compiles NAME.PRG, PLINK86 FI name links it, and then NAME runs it.");
            X.con.newline();
            X.con.out("PE name edits a program; DIR, TYPE, CLS and EXIT work too.");
            X.con.newline();
            X.con.newline();
            return;
        }
        // FoxPro's desktop is white on blue; dBASE's screen is the user's choice (dbase.screen)
        uint8_t want = fox || A.opt("dbase.screen", 0) == 1 ? 0x1F : 0x07;
        if (X.con.attr != want) {
            X.con.attr = want;
            X.con.attrHi = fox ? 0x30 : 0x70;
            X.con.clear();
            X.con.row = X.con.col = 0;
        }
        if (fox) X.con.attrHi = 0x30;
    }
    ~DBaseTheme() override {
        if (clip) X.status = savedStatus;
    }
    const wchar_t* name() const override { return clip ? L"Clipper" : fox ? L"FoxPro 2" : L"dBASE III PLUS"; }
    bool idle() const override { return mode == M_DOT && !X.running() && X.req.type == xb::RQ_NONE; }
    bool requestClose() override {
        quitAll();
        return false;
    }
    void onActivate() override { lastDoc = nullptr; }

private:
    xb::Engine& X;
    bool fox = false;              // FoxPro 2: the menu bar, the desktop and the Command window
    bool clip = false;             // Clipper: a DOS prompt where programs are compiled, linked and run
    bool savedStatus = true;
    std::map<std::string, bool> clipCompiled, clipLinked;  // NAME -> compiled into NAME.OBJ / linked into NAME.EXE
    int foxMenu = -1, foxItem = 0;
    bool foxBar = false;
    std::vector<int> foxMenuX;
    enum Mode { M_DOT, M_LINE, M_KEY, M_READ, M_BROWSE, M_FORM, M_STRUCT, M_EDITOR, M_ASSIST, M_HELP };
    Mode mode = M_DOT;
    bool assistActive = false;     // full-screen commands return to ASSIST
    // the dot prompt
    std::u32string cmd;
    int ccur = 0;
    bool insertMode = false;
    int histPos = -1;
    // ACCEPT / INPUT / other one-line answers
    std::u32string line;
    int lcur = 0;
    std::function<void(const std::u32string&)> lineDone;
    std::function<void(char32_t)> keyDone;
    const void* lastDoc = nullptr;

    // colours
    uint8_t cStd() const { return X.con.attr; }
    uint8_t cHi() const { return X.con.attrHi; }
    uint8_t cBar() const { return 0x70; }

    // ============================================================ console
    int statusRow() const { return H - 3; }
    void fitConsole() {
        if (fox) {  // the desktop: every row under the menu bar
            if (X.con.w != W || X.con.h != H - 1) X.con.resize(W, H - 1);
            X.con.scrollBottom = H - 2;
            if (X.con.row > X.con.scrollBottom) X.con.row = X.con.scrollBottom;
            return;
        }
        if (X.con.w != W || X.con.h != H) X.con.resize(W, H);
        X.con.scrollBottom = X.status ? H - 4 : H - 1;
        if (X.con.row > X.con.scrollBottom) X.con.row = X.con.scrollBottom;
    }
    void drawConsole(Screen& s) {
        for (int r = 0; r < std::min(H, X.con.h); ++r)
            for (int c = 0; c < std::min(W, X.con.w); ++c) {
                size_t i = (size_t)r * X.con.w + c;
                s.put(c, r, X.con.ch[i], X.con.at[i]);
            }
    }
    std::u32string recInfo() {
        xb::Table* t = X.T();
        if (!t) return U"";
        if (t->count() == 0) return U("Rec: None");
        if (X.A().eof) return U("Rec: EOF/") + itou(t->count());
        return U("Rec: ") + itou(X.A().rec) + U("/") + itou(t->count());
    }
    void drawStatus(Screen& s, const char* modeName, const std::u32string& extra = U"", bool del = false) {
        if (!X.status) return;
        int y = statusRow();
        s.fill(0, y, W, 1, U' ', cBar());
        std::u32string t = U(modeName);
        while (t.size() < 14) t += U' ';
        t += U("\x01") + U8(X.curDrive()) + U("\x02");
        xb::Table* tb = X.T();
        std::u32string al = tb ? U8(tb->alias) : U"";
        while (al.size() < 12) al += U' ';
        t += al + U("\x03") + (extra.empty() ? recInfo() : extra);
        while (t.size() < 56) t += U' ';
        t += U("\x03");
        if (del) t += U("Del");
        int x = 0;
        for (char32_t c : t) {
            char32_t o = c == 1 ? 0x2551 : c == 2 ? 0x2551 : c == 3 ? 0x2551 : c;
            if (c == 1) { s.put(x++, y, 0x2551, cBar()); s.put(x++, y, U'<', cBar()); continue; }
            if (c == 2) { s.put(x++, y, U'>', cBar()); s.put(x++, y, 0x2551, cBar()); continue; }
            s.put(x++, y, o, cBar());
        }
        std::u32string right = (insertMode ? U("Ins ") : U("    ")) + (A.capsLock() ? U("Caps") : U("    "));
        s.text(W - (int)right.size() - 1, y, right, cBar());
    }
    void drawMessage(Screen& s, const std::u32string& m) {
        if (!X.status) return;
        int y = H - 2;
        s.fill(0, y, W, 1, U' ', cStd());
        s.text(std::max(0, (W - (int)m.size()) / 2), y, m, cStd(), W);
    }

    // ============================================================ the dot prompt
    void drawDot(Screen& s) {
        if (fox) return drawFox(s);
        drawConsole(s);
        int y = X.con.row, x = X.con.col;
        if (mode == M_DOT && !X.running()) {
            if (x > 0) {  // the prompt goes on a fresh line
                X.con.newline();
                y = X.con.row;
                x = 0;
                s.clear(cStd());
                drawConsole(s);
            }
            s.fill(0, y, W, 1, U' ', cStd());
            std::u32string pro = clip ? U8(clipPrompt()) : U(". ");
            int px = (int)pro.size();
            s.text(0, y, pro, cStd());
            int room = W - px - 1;
            int scroll = std::max(0, ccur - room + 1);
            s.text(px, y, cmd.substr(std::min((size_t)scroll, cmd.size())), cStd(), room);
            s.curOn = true;
            s.curX = px + ccur - scroll;
            s.curY = y;
            s.curBlock = !insertMode;
        } else if (mode == M_LINE) {
            int room = std::max(1, W - x - 1);
            int scroll = std::max(0, lcur - room + 1);
            s.text(x, y, line.substr(std::min((size_t)scroll, line.size())), cStd(), room);
            s.curOn = true;
            s.curX = x + lcur - scroll;
            s.curY = y;
            s.curBlock = false;
        } else if (mode == M_KEY) {
            s.curOn = true;
            s.curX = std::min(W - 1, x);
            s.curY = y;
        }
        drawStatus(s, X.running() ? "" : "Command Line");
        std::u32string m = msg.empty() ? U("Enter a dBASE III PLUS command.") : msg;
        if (X.running()) m = U"";
        if (mode == M_LINE || mode == M_KEY) m = U"";
        drawMessage(s, m);
    }

    void dotKey(const Key& k) {
        if (fox && foxKey(k)) return;
        switch (k.vk) {
            case VK_RETURN: {
                eatChar = true;
                std::string c = S8(cmd);
                if (clip) {
                    X.con.out(clipPrompt() + c);
                    X.con.newline();
                    cmd.clear();
                    ccur = 0;
                    histPos = -1;
                    msg.clear();
                    clipperCommand(c);
                    return;
                }
                if (!fox) {
                    X.con.out(". " + c);
                    X.con.newline();
                }
                cmd.clear();
                ccur = 0;
                histPos = -1;
                msg.clear();
                runCommand(c);
                return;
            }
            case VK_ESCAPE: eatChar = true; cmd.clear(); ccur = 0; return;
            case VK_LEFT: if (ccur > 0) --ccur; return;
            case VK_RIGHT: if (ccur < (int)cmd.size()) ++ccur; return;
            case VK_HOME: ccur = 0; return;
            case VK_END: ccur = (int)cmd.size(); return;
            case VK_INSERT: insertMode = !insertMode; return;
            case VK_BACK: eatChar = true; if (ccur > 0) cmd.erase(--ccur, 1); return;
            case VK_DELETE: if (ccur < (int)cmd.size()) cmd.erase(ccur, 1); return;
            case VK_UP:
            case VK_DOWN: {  // the command history (SET HISTORY)
                int n = (int)X.history.size();
                if (!n) return;
                if (k.vk == VK_UP) histPos = histPos < 0 ? n - 1 : std::max(0, histPos - 1);
                else histPos = histPos < 0 ? -1 : histPos + 1;
                if (histPos >= n) histPos = -1;
                cmd = histPos < 0 ? U"" : U8(X.history[histPos]);
                ccur = (int)cmd.size();
                return;
            }
            default: break;
        }
        if (k.ctrl && k.vk == 'Y') {
            cmd.clear();
            ccur = 0;
            return;
        }
        if (clip) return;  // DOS has no function-key commands
        // function keys type their commands (dBASE III PLUS defaults)
        static const char* fk[] = {nullptr, "HELP", "ASSIST", "LIST", "DIR", "DISPLAY STRUCTURE", "DISPLAY STATUS",
                                   "DISPLAY MEMORY", "DISPLAY", "APPEND", "EDIT"};
        for (int i = 1; i <= 10; ++i)
            if (k.vk == FK(i) && !k.ctrl && !k.alt && !k.shift) {
                eatChar = true;
                if (!fox) {
                    X.con.out(std::string(". ") + fk[i]);
                    X.con.newline();
                }
                cmd.clear();
                ccur = 0;
                runCommand(fox && i == 2 ? "DISPLAY STATUS" : fk[i]);  // FoxPro's F2 is SET (the View window)
                return;
            }
    }
    void dotChar(char32_t c) {
        if (c < 32) return;
        if (insertMode || ccur >= (int)cmd.size()) cmd.insert(cmd.begin() + ccur, c);
        else cmd[ccur] = c;
        ++ccur;
        if (cmd.size() > 254) cmd.resize(254);
    }


    // ============================================================ FoxPro 2: menus, desktop, Command window
    struct FoxItem {
        const char* label;   // "" = separator
        const char* cmd;     // the command it runs ("" none)
        const char* ask;     // a prompt for the rest of the command (nullptr: none)
    };
    struct FoxMenu {
        const char* title;
        std::vector<FoxItem> items;
    };
    static const std::vector<FoxMenu>& foxMenus() {
        static const std::vector<FoxMenu> m = {
            {"System", {{"About FoxPro...", "@about", nullptr}, {"Help...      F1", "HELP", nullptr}, {"", "", nullptr},
                        {"Filer", "DIR", nullptr}, {"Calculator", "@calc", nullptr}, {"Calendar/Diary", "@diary", nullptr}}},
            {"File", {{"New...", "CREATE ", "New database file: "}, {"Open...", "USE ", "Open database file: "}, {"Close", "USE", nullptr},
                      {"", "", nullptr}, {"Quit", "QUIT", nullptr}}},
            {"Edit", {{"Clear Command window", "@clearcmd", nullptr}, {"Copy command to document", "@copycmd", nullptr}}},
            {"Database", {{"Setup...", "DISPLAY STRUCTURE", nullptr}, {"Browse", "BROWSE", nullptr}, {"", "", nullptr},
                          {"Append From...", "APPEND FROM ", "Append from file: "}, {"Copy To...", "COPY TO ", "Copy to file: "},
                          {"Sort...", "SORT ON ", "Sort on (field TO file): "}, {"Index...", "INDEX ON ", "Index on (expression TO file): "},
                          {"", "", nullptr}, {"List", "LIST", nullptr}, {"Pack", "PACK", nullptr}, {"Reindex", "REINDEX", nullptr}}},
            {"Record", {{"Append", "APPEND", nullptr}, {"Change", "EDIT", nullptr}, {"", "", nullptr}, {"Goto Top", "GO TOP", nullptr},
                        {"Goto Bottom", "GO BOTTOM", nullptr}, {"Locate...", "LOCATE FOR ", "Locate for: "}, {"Continue", "CONTINUE", nullptr},
                        {"Seek...", "SEEK ", "Seek: "}, {"", "", nullptr}, {"Delete", "DELETE", nullptr}, {"Recall", "RECALL", nullptr}}},
            {"Program", {{"Do...", "DO ", "Do program: "}, {"Cancel", "CANCEL", nullptr}, {"Modify Command...", "MODIFY COMMAND ", "Program file: "}}},
            {"Window", {{"Clear", "CLEAR", nullptr}, {"View (status)", "DISPLAY STATUS", nullptr}, {"Memory", "DISPLAY MEMORY", nullptr}}},
        };
        return m;
    }
    void foxRun(const FoxItem& it) {
        std::string c = it.cmd;
        if (c == "@about") {
            say(U("FoxPro 2 - a RetroWrite look after Fox Software's FoxPro 2.0 (1991)"));
            return;
        }
        if (c == "@calc" || c == "@diary") {
            say(U("The Calculator and Calendar/Diary: Ctrl+Shift+K opens SideKick's"));
            return;
        }
        if (c == "@clearcmd") {
            X.history.clear();
            return;
        }
        if (c == "@copycmd") {
            if (!X.history.empty()) A.ed().insertText(U8(X.history.back() + "\n"));
            return;
        }
        if (it.ask) {
            ask(U(it.ask), U"", [this, c](const std::u32string& v) {
                if (v.empty()) return;
                foxCommand(c + S8(v));
            });
            return;
        }
        foxCommand(c);
    }
    // a menu choice goes into the Command window as if typed, as FoxPro shows it
    void foxCommand(const std::string& c) {
        msg.clear();  // FoxPro does not echo commands on the desktop; the Command window shows them
        runCommand(c);
    }
    bool foxKey(const Key& k) {
        const auto& M = foxMenus();
        int n = (int)M.size();
        if (foxMenu < 0 && !foxBar) {
            if (k.vk == FK(10) && !k.shift && !k.ctrl && !k.alt) {
                foxBar = true;
                foxItem = 0;
                eatChar = true;
                return true;
            }
            if (k.alt && !k.ctrl)
                for (int i = 0; i < n; ++i)
                    if (k.vk == M[i].title[0]) {
                        foxMenu = i;
                        foxItem = 0;
                        eatChar = true;
                        return true;
                    }
            return false;
        }
        eatChar = true;
        if (foxMenu < 0) {  // the bar
            switch (k.vk) {
                case VK_LEFT: foxItem = (foxItem + n - 1) % n; break;
                case VK_RIGHT: foxItem = (foxItem + 1) % n; break;
                case VK_DOWN: case VK_RETURN: foxMenu = foxItem; foxItem = 0; break;
                case VK_ESCAPE: case FK(10): foxBar = false; break;
                default:
                    for (int i = 0; i < n; ++i)
                        if (k.vk == M[i].title[0]) {
                            foxMenu = i;
                            foxItem = 0;
                        }
            }
            return true;
        }
        const auto& items = M[foxMenu].items;
        int ni = (int)items.size();
        auto step = [&](int d) {
            for (int q = 0; q < ni; ++q) {
                foxItem = (foxItem + d + ni) % ni;
                if (items[foxItem].label[0]) break;
            }
        };
        switch (k.vk) {
            case VK_UP: step(-1); return true;
            case VK_DOWN: step(1); return true;
            case VK_LEFT: foxMenu = (foxMenu + n - 1) % n; foxItem = 0; return true;
            case VK_RIGHT: foxMenu = (foxMenu + 1) % n; foxItem = 0; return true;
            case VK_ESCAPE: foxMenu = -1; foxBar = false; return true;
            case VK_RETURN: {
                FoxItem it = items[foxItem];
                foxMenu = -1;
                foxBar = false;
                foxRun(it);
                return true;
            }
        }
        for (int i = 0; i < ni; ++i)
            if (items[i].label[0] && k.vk == (int)toupper((unsigned char)items[i].label[0])) {
                FoxItem it = items[i];
                foxMenu = -1;
                foxBar = false;
                foxRun(it);
                return true;
            }
        return true;
    }
    void drawFox(Screen& s) {
        const uint8_t bar = 0x70, barHot = 0x74, barSel = 0x0F, box = 0x70, boxSel = 0x0F, boxHot = 0x74;
        const uint8_t cmdAt = 0x3F, cmdFrame = 0x3F, cmdTitle = 0x30;
        s.clear(cStd());
        // the desktop: the console under the menu bar
        for (int r = 0; r < std::min(H - 1, X.con.h); ++r)
            for (int c = 0; c < std::min(W, X.con.w); ++c) {
                size_t i = (size_t)r * X.con.w + c;
                s.put(c, r + 1, X.con.ch[i], X.con.at[i]);
            }
        // the menu bar
        const auto& M = foxMenus();
        s.fill(0, 0, W, 1, U' ', bar);
        foxMenuX.clear();
        int x = 1;
        for (int i = 0; i < (int)M.size(); ++i) {
            std::u32string t = U(M[i].title);
            foxMenuX.push_back(x);
            bool on = foxMenu == i || (foxBar && foxMenu < 0 && foxItem == i);
            s.fill(x, 0, (int)t.size() + 2, 1, U' ', on ? barSel : bar);
            s.text(x + 1, 0, t, on ? barSel : bar);
            s.put(x + 1, 0, t[0], on ? 0x0E : barHot);
            x += (int)t.size() + 2;
        }
        s.text(W - 10, 0, U(X.clock ? X.clock().c_str() : ""), bar);
        // the Command window, bottom right, with the commands typed so far
        int cw = std::min(W - 2, 46), ch = std::min(H - 3, 9);
        int cx = W - cw - 1, cy = H - ch - 1;
        s.fill(cx, cy, cw, ch, U' ', cmdAt);
        s.box(cx, cy, cw, ch, cmdFrame, true);
        s.shadow(cx, cy, cw, ch);
        s.text(cx + (cw - 9) / 2, cy, U(" Command "), cmdTitle);
        int rows = ch - 2;
        int hist = (int)X.history.size();
        bool typing = mode == M_DOT && !X.running();
        int shown = typing ? rows - 1 : rows;
        for (int r = 0; r < shown && r < hist; ++r) s.text(cx + 1, cy + 1 + std::max(0, shown - std::min(shown, hist)) + r,
                                                           U8(X.history[std::max(0, hist - shown) + r]), cmdAt, cw - 2);
        if (typing) {
            int y = cy + ch - 2, room = cw - 3;
            int scroll = std::max(0, ccur - room + 1);
            s.text(cx + 1, y, cmd.substr(std::min((size_t)scroll, cmd.size())), cmdAt, room);
            s.curOn = true;
            s.curX = cx + 1 + ccur - scroll;
            s.curY = y;
            s.curBlock = !insertMode;
        } else if (mode == M_LINE || mode == M_KEY) {  // ACCEPT / WAIT: on the desktop
            int y = X.con.row + 1, xx = X.con.col;
            if (mode == M_LINE) {
                int room = std::max(1, W - xx - 1);
                int scroll = std::max(0, lcur - room + 1);
                s.text(xx, y, line.substr(std::min((size_t)scroll, line.size())), cStd(), room);
                s.curX = xx + lcur - scroll;
            } else s.curX = std::min(W - 1, xx);
            s.curOn = true;
            s.curY = y;
            s.curBlock = false;
        }
        if (!msg.empty()) {  // FoxPro's messages: a box at the top right
            int mw = std::min(W - 4, (int)msg.size() + 4);
            s.fill(W - mw - 2, 2, mw, 3, U' ', 0x4F);
            s.box(W - mw - 2, 2, mw, 3, 0x4F, false);
            s.text(W - mw, 3, msg, 0x4F, mw - 4);
        }
        // a pull-down
        if (foxMenu >= 0) {
            const auto& items = M[foxMenu].items;
            int w = 0;
            for (auto& it : items) w = std::max(w, (int)strlen(it.label));
            w += 4;
            int mx = std::min(foxMenuX[foxMenu], W - w - 1), mh = (int)items.size() + 2;
            s.fill(mx, 1, w, mh, U' ', box);
            s.box(mx, 1, w, mh, box, false);
            s.shadow(mx, 1, w, mh);
            for (int i = 0; i < (int)items.size(); ++i) {
                int y = 2 + i;
                if (!items[i].label[0]) {
                    s.put(mx, y, 0x251C, box);
                    for (int k = 1; k < w - 1; ++k) s.put(mx + k, y, 0x2500, box);
                    s.put(mx + w - 1, y, 0x2524, box);
                    continue;
                }
                bool on = i == foxItem;
                s.fill(mx + 1, y, w - 2, 1, U' ', on ? boxSel : box);
                s.text(mx + 2, y, U(items[i].label), on ? boxSel : box, w - 3);
                s.put(mx + 2, y, (char32_t)items[i].label[0], on ? 0x0E : boxHot);
            }
        }
    }

    // ============================================================ running
    void runCommand(const std::string& c) {
        X.command(c);
        pump();
    }

    // ============================================================ Clipper: the DOS prompt
    std::string clipPrompt() const {
        std::string d = X.defaultDir.empty() ? std::string("C:") : X.defaultDir;
        for (auto& ch : d) ch = (char)toupper((unsigned char)ch);
        if (d.size() == 2 && d[1] == ':') d += "\\";
        return d + ">";
    }
    static std::string upperWord(const std::string& w) {
        std::string u = w;
        for (auto& ch : u) ch = (char)toupper((unsigned char)ch);
        return u;
    }
    // NAME of "name", "name.prg", "c:\dir\name.exe"
    static std::string baseName(const std::string& w) {
        std::string b = w;
        size_t sl = b.find_last_of("\\/:");
        if (sl != std::string::npos) b = b.substr(sl + 1);
        size_t dot = b.find('.');
        if (dot != std::string::npos) b = b.substr(0, dot);
        return upperWord(b);
    }
    void clipOut(const std::string& line) {
        X.con.out(line);
        X.con.newline();
    }
    void clipperCommand(const std::string& line) {
        std::vector<std::string> w;
        {
            std::string t;
            for (char ch : line) {
                if (ch == ' ' || ch == '\t') {
                    if (!t.empty()) w.push_back(t);
                    t.clear();
                } else t += ch;
            }
            if (!t.empty()) w.push_back(t);
        }
        if (w.empty()) return;
        std::string c0 = upperWord(w[0]);
        std::string arg = w.size() > 1 ? w[1] : "";
        if (c0 == "EXIT") {
            quitAll();
            return;
        }
        if (c0 == "CLS") {
            runCommand("CLEAR");
            return;
        }
        if (c0 == "DIR") {
            runCommand("DIR " + (arg.empty() ? std::string("*.*") : arg));
            return;
        }
        if (c0 == "TYPE") {
            if (arg.empty()) clipOut("Required parameter missing");
            else runCommand("TYPE " + arg);
            return;
        }
        if (c0 == "PE" || c0 == "EDIT" || c0 == "NE" || c0 == "Q") {
            if (arg.empty()) {
                clipOut("Usage: PE filename");
                return;
            }
            std::string f = arg.find('.') == std::string::npos ? arg + ".PRG" : arg;
            runCommand("MODIFY COMMAND " + f);
            return;
        }
        if (c0 == "CLIPPER") {
            if (arg.empty()) {
                clipOut("Usage: CLIPPER <file>[.PRG]  - compiles the program into an object file");
                return;
            }
            std::string name = baseName(arg);
            std::string path = X.fullPath(arg, ".PRG");
            std::wstring wp = utf8ToW(path);
            std::string data;
            if (!readFileBytes(wp, data)) {
                clipOut("Can't open " + name + ".PRG");
                return;
            }
            clipOut("Clipper Summer '87 (a RetroWrite look)");
            clipOut("Compiling " + name + ".PRG");
            int lines = 0, symbols = 0, consts = 0;
            std::map<std::string, bool> seen;
            std::string word;
            bool inStr = false;
            for (char ch : data) {
                if (ch == '\n') ++lines;
                if (ch == '"' || ch == '\'') {
                    if (!inStr) ++consts;
                    inStr = !inStr;
                }
                if (!inStr && (isalnum((unsigned char)ch) || ch == '_')) word += (char)toupper((unsigned char)ch);
                else {
                    if (!word.empty() && !isdigit((unsigned char)word[0]) && !seen[word]) {
                        seen[word] = true;
                        ++symbols;
                    }
                    if (!word.empty() && isdigit((unsigned char)word[0])) ++consts;
                    word.clear();
                }
            }
            clipOut("Code size " + std::to_string(lines * 19 + 64) + ", Symbols " + std::to_string(symbols) +
                    ", Constants " + std::to_string(consts));
            clipCompiled[name] = true;
            clipLinked.erase(name);
            return;
        }
        if (c0 == "PLINK86" || c0 == "RTLINK" || c0 == "TLINK" || c0 == "LINK") {
            std::string target;
            for (size_t i = 1; i < w.size(); ++i) {
                std::string u = upperWord(w[i]);
                if ((u == "FI" || u == "FILE") && i + 1 < w.size()) {
                    target = w[i + 1];
                    break;
                }
                if (u != "LIB" && target.empty() && u.find(',') == std::string::npos) target = w[i];
            }
            if (target.empty()) {
                clipOut("Usage: PLINK86 FI <file>  - links the object file with CLIPPER.LIB into an .EXE");
                return;
            }
            std::string name = baseName(target);
            if (!clipCompiled.count(name)) {
                clipOut("ERROR: file not found: " + name + ".OBJ  (compile it first: CLIPPER " + name + ")");
                return;
            }
            clipOut("Linking " + name + ".OBJ + CLIPPER.LIB + EXTEND.LIB");
            clipOut(name + ".EXE linked");
            clipLinked[name] = true;
            return;
        }
        // a program: NAME or NAME.EXE
        std::string name = baseName(w[0]);
        if (clipLinked.count(name)) {
            runCommand("CLEAR");
            runCommand("DO " + name);
            return;
        }
        if (clipCompiled.count(name)) clipOut("Bad command or file name  (link it first: PLINK86 FI " + name + ")");
        else {
            std::wstring wp = utf8ToW(X.fullPath(name, ".PRG"));
            std::string dummy;
            if (readFileBytes(wp, dummy)) clipOut("Bad command or file name  (compile and link it: CLIPPER " + name + ", PLINK86 FI " + name + ")");
            else clipOut("Bad command or file name");
        }
    }
    // runs the program (a time slice) and takes up whatever the engine waits for
    void pump() {
        DWORD t0 = GetTickCount();
        for (;;) {
            if (X.req.type != xb::RQ_NONE) {
                takeRequest();
                return;
            }
            if (!X.running()) break;
            X.step(2000);
            if (GetTickCount() - t0 > 60) {
                A.redraw();  // more next time round
                return;
            }
        }
        if (X.quitRequested) {
            X.quitRequested = false;
            exitCheck();
            return;
        }
        if (X.wantHelp) X.wantHelp = false;
        if (!X.message.empty()) {
            if (X.message == "\a") A.beep();
            X.message.clear();
        }
        mode = assistActive ? M_ASSIST : M_DOT;
        if (assistActive) assistAfterCommand();
    }

    void takeRequest() {
        xb::Request r = X.req;
        switch (r.type) {
            case xb::RQ_WAIT:
            case xb::RQ_PAGE:
                if (r.type == xb::RQ_PAGE) {
                    if (X.con.col > 0) X.con.newline();
                    X.con.out(r.prompt);
                }
                mode = M_KEY;
                keyDone = [this](char32_t c) {
                    if (X.req.type == xb::RQ_PAGE) {  // the prompt line goes away
                        X.con.col = 0;
                        X.con.clearRegion(X.con.row, 0, X.con.row, X.con.w - 1);
                        X.con.row = std::max(0, X.con.row - 1);
                        X.con.col = 0;
                        X.con.newline();
                    } else {
                        if (c >= 32) X.con.out(S8(std::u32string(1, c)));
                        X.con.newline();
                    }
                    X.resume(c >= 32 ? S8(std::u32string(1, c)) : std::string(c == U'\r' ? "\r" : ""));
                    mode = M_DOT;
                    pump();
                };
                return;
            case xb::RQ_CONFIRM:
                if (X.con.col > 0) X.con.newline();
                X.con.out(r.prompt + " ");
                mode = M_KEY;
                keyDone = [this](char32_t c) {
                    char32_t u = upc(c);
                    if (u != U'Y' && u != U'N') {
                        A.beep();
                        mode = M_KEY;
                        return;
                    }
                    X.con.out(u == U'Y' ? "Y" : "N");
                    X.con.newline();
                    X.resume(u == U'Y' ? "Y" : "N");
                    mode = M_DOT;
                    pump();
                };
                return;
            case xb::RQ_ACCEPT:
            case xb::RQ_INPUT:
                mode = M_LINE;
                line.clear();
                lcur = 0;
                lineDone = [this](const std::u32string& v) {
                    X.con.out(S8(v));
                    X.con.newline();
                    X.resume(S8(v));
                    mode = M_DOT;
                    pump();
                };
                return;
            case xb::RQ_READ: startRead(); return;
            case xb::RQ_BROWSE: startBrowse(r); return;
            case xb::RQ_EDIT: startForm(false, r); return;
            case xb::RQ_APPEND: startForm(true, r); return;
            case xb::RQ_CREATE:
                if (r.path.empty()) {
                    if (X.con.col > 0) X.con.newline();
                    X.con.out("Enter the name of the new file: ");
                    mode = M_LINE;
                    line.clear();
                    lcur = 0;
                    lineDone = [this](const std::u32string& v) {
                        X.con.out(S8(v));
                        X.con.newline();
                        if (v.empty()) {
                            X.resume("");
                            pump();
                            return;
                        }
                        X.req.path = X.fullPath(S8(v), ".dbf");
                        startStruct(X.req.path, false);
                    };
                    return;
                }
                startStruct(r.path, false);
                return;
            case xb::RQ_MODIFY_STRUCT: startStruct(X.T()->path, true); return;
            case xb::RQ_MODIFY_FILE: startEditor(r.path, -1, -1); return;
            case xb::RQ_ASSIST:
                X.resume("");
                startAssist();
                return;
            case xb::RQ_HELP:
                X.resume("");
                startHelp(r.topic);
                return;
            case xb::RQ_QUIT:
                X.resume("");
                X.quitRequested = false;
                X.con.out("*** END RUN dBASE III PLUS");
                X.con.newline();
                exitCheck();
                return;
            default: X.resume(""); return;
        }
    }

    void quitAll() {
        pr = Prompt{};
        X.flushAll();
        exitCheck();
    }

    // one-line input (ACCEPT, INPUT, file names)
    void lineKey(const Key& k) {
        switch (k.vk) {
            case VK_RETURN: {
                eatChar = true;
                auto f = lineDone;
                std::u32string v = line;
                lineDone = nullptr;
                if (f) f(v);
                return;
            }
            case VK_ESCAPE:
                eatChar = true;
                if (X.running() && X.escape) {
                    X.cancel();
                    mode = M_DOT;
                    lineDone = nullptr;
                    return;
                }
                line.clear();
                lcur = 0;
                return;
            case VK_LEFT: if (lcur > 0) --lcur; return;
            case VK_RIGHT: if (lcur < (int)line.size()) ++lcur; return;
            case VK_HOME: lcur = 0; return;
            case VK_END: lcur = (int)line.size(); return;
            case VK_BACK: eatChar = true; if (lcur > 0) line.erase(--lcur, 1); return;
            case VK_DELETE: if (lcur < (int)line.size()) line.erase(lcur, 1); return;
            default: break;
        }
    }

    // ============================================================ full-screen helpers
    // the cursor-key menu at the top of the full-screen commands (SET MENU ON; F1 switches it)
    int drawMenuBox(Screen& s, const std::vector<const char*>& rows) {
        if (!X.menu) return 0;
        int h = (int)rows.size() + 2, w = std::min(W, 80);
        s.fill(0, 0, w, h, U' ', cStd());
        s.box(0, 0, w, h, cStd(), true);
        for (int i = 0; i < (int)rows.size(); ++i) s.text(2, 1 + i, rows[i], cStd(), w - 4);
        return h;
    }
    std::u32string fsPrompt;                  // a question on the message line of a full-screen command
    std::function<void(char32_t)> fsKey;
    void fsAsk(const std::u32string& q, std::function<void(char32_t)> f) {
        fsPrompt = q;
        fsKey = std::move(f);
    }
    bool fsAnswer(const Key& k) {  // true if a question took the key (on WM_CHAR or Enter/Esc)
        if (!fsKey) return false;
        if (k.vk == VK_RETURN || k.vk == VK_ESCAPE) {
            eatChar = true;
            auto f = fsKey;
            fsKey = nullptr;
            fsPrompt.clear();
            f(k.vk == VK_RETURN ? U'\r' : 27);
        }
        return true;
    }
    bool fsAnswerChar(char32_t c) {
        if (!fsKey) return false;
        auto f = fsKey;
        fsKey = nullptr;
        fsPrompt.clear();
        f(c);
        return true;
    }
    int dispWidth(const xb::Field& f) const {
        switch (f.type) {
            case 'D': return X.century ? 10 : 8;
            case 'L': return 1;
            case 'M': return 4;
            default: return f.len;
        }
    }
    std::string editText(xb::Table* t, int rec, int f) {
        const xb::Field& fd = t->fields[f];
        if (fd.type == 'M') return t->get(rec, f).s.empty() ? "memo" : "Memo";
        if (fd.type == 'C') return xb::padR(t->raw(rec, f), fd.len);
        return X.toEditText(t->get(rec, f), fd.type, dispWidth(fd), fd.dec);
    }
    void storeField(xb::Table* t, int rec, int f, const std::u32string& buf) {
        const xb::Field& fd = t->fields[f];
        if (fd.type == 'M') return;
        std::string v = S8(buf);
        if (fd.type == 'C') t->put(rec, f, xb::Val::C(xb::trimR(v)));
        else t->put(rec, f, X.fromText(v, fd.type, fd.dec));
        X.indexesChanged(X.A());
    }
    bool editKey(FieldEdit& fe, const Key& k) {  // keys every field editor shares
        switch (k.vk) {
            case VK_LEFT: if (!k.ctrl) { fe.left(); return true; } return false;
            case VK_RIGHT: if (!k.ctrl) { fe.right(); return true; } return false;
            case VK_BACK: eatChar = true; fe.backspace(); return true;
            case VK_DELETE: fe.del(); return true;
            case VK_INSERT: insertMode = !insertMode; return true;
            default: break;
        }
        if (k.ctrl && k.vk == 'Y') {
            fe.clear();
            return true;
        }
        if (k.ctrl && k.vk == 'G') {
            fe.del();
            return true;
        }
        return false;
    }

    // ============================================================ READ (@ ... GET)
    int gi = 0;
    FieldEdit gfe;
    std::vector<std::string> getVals, getOrig;
    void startRead() {
        mode = M_READ;
        gi = 0;
        getVals.clear();
        for (auto& g : X.gets) getVals.push_back(g.buf);
        getOrig = getVals;
        loadGet();
    }
    void loadGet() {
        xb::Get& g = X.gets[gi];
        char t = g.type == 'U' ? 'C' : g.type;
        gfe.set(getVals[gi], t);
        gfe.upper = g.picture.find('!') != std::string::npos;
        gfe.clearOnType = t == 'N';
    }
    void leaveGet() {
        xb::Get& g = X.gets[gi];
        std::string v = S8(gfe.buf);
        if (g.type == 'N') v = X.toEditText(X.fromText(v, 'N', g.dec), 'N', g.width, g.dec);  // right-aligned again
        getVals[gi] = v;
    }
    void finishRead(bool keep) {
        leaveGet();
        if (!keep) getVals = getOrig;
        for (size_t i = 0; i < X.gets.size(); ++i) X.con.put(X.gets[i].row, X.gets[i].col, getVals[i], cHi());
        X.writeGets(getVals);
        X.resume("");
        mode = M_DOT;
        pump();
    }
    bool rangeOk() {
        xb::Get& g = X.gets[gi];
        if (g.range.empty() || g.type != 'N') return true;
        std::string err;
        auto parts = std::vector<std::string>();
        size_t c = g.range.find(',');
        if (c == std::string::npos) return true;
        xb::Val lo = X.evalStr(g.range.substr(0, c), err), hi = X.evalStr(g.range.substr(c + 1), err);
        double v = std::atof(S8(gfe.buf).c_str());
        if (lo.t == 'N' && hi.t == 'N' && (v < lo.n || v > hi.n)) {
            msg = U("RANGE is ") + U8(xb::trimL(X.str(lo, false))) + U(" to ") + U8(xb::trimL(X.str(hi, false)));
            A.beep();
            return false;
        }
        return true;
    }
    void moveGet(int d) {
        if (!rangeOk()) return;
        leaveGet();
        int n = (int)X.gets.size();
        if (gi + d >= n) {
            finishRead(true);
            return;
        }
        gi = std::max(0, gi + d);
        loadGet();
    }
    void readKey(const Key& k) {
        msg.clear();
        if (editKey(gfe, k)) return;
        switch (k.vk) {
            case VK_RETURN: eatChar = true; moveGet(1); return;
            case VK_DOWN: case VK_TAB: eatChar = k.vk == VK_TAB; moveGet(k.shift && k.vk == VK_TAB ? -1 : 1); return;
            case VK_UP: moveGet(-1); return;
            case VK_NEXT: case VK_PRIOR: if (rangeOk()) finishRead(true); return;
            case VK_ESCAPE: eatChar = true; finishRead(false); return;
            case VK_HOME: gfe.cur = 0; return;
            case VK_END: gfe.cur = (int)xb::trimR(S8(gfe.buf)).size(); return;
            default: break;
        }
        if (k.ctrl && (k.vk == VK_END || k.vk == 'W')) {
            if (rangeOk()) finishRead(true);
            return;
        }
    }
    void readChar(char32_t c) {
        if (c < 32) return;
        if (!gfe.type_(c, insertMode)) {
            if (X.bell) A.beep();
            return;
        }
        if (gfe.atEnd() && !X.confirm) {
            if (X.bell) A.beep();
            moveGet(1);
        }
    }
    void drawRead(Screen& s) {
        drawConsole(s);
        for (size_t i = 0; i < X.gets.size(); ++i) {
            const xb::Get& g = X.gets[i];
            std::u32string t = (int)i == gi ? gfe.buf : U8(getVals[i]);
            s.text(g.col, g.row, t, cHi());
        }
        const xb::Get& g = X.gets[gi];
        s.curOn = true;
        s.curX = g.col + gfe.cur;
        s.curY = g.row;
        s.curBlock = !insertMode;
        if (!msg.empty() && X.status) drawMessage(s, msg);
    }

    // ============================================================ BROWSE
    std::vector<int> bOrder;   // visible records in order
    std::vector<int> bFields;
    int bPos = 0, bTop = 0, bField = 0, bLeft = 0;
    FieldEdit bfe;
    bool bNoAppend = false;
    void buildOrder() {
        bOrder.clear();
        xb::Area& a = X.A();
        if (a.order) {
            xb::Index& ix = a.idx[a.order - 1];
            if (ix.stale) X.rebuildIndex(a, ix);
            for (int r : ix.order)
                if (X.visible(r)) bOrder.push_back(r);
        } else
            for (int r = 1; r <= a.t->count(); ++r)
                if (X.visible(r)) bOrder.push_back(r);
    }
    std::vector<int> fieldList(const std::vector<std::string>& names) {
        std::vector<int> v;
        xb::Table* t = X.T();
        for (const std::string& n : names) {
            int f = t->fieldIndex(n);
            if (f >= 0) v.push_back(f);
        }
        if (v.empty())
            for (int i = 0; i < (int)t->fields.size(); ++i) v.push_back(i);
        return v;
    }
    void startBrowse(const xb::Request& r) {
        mode = M_BROWSE;
        bFields = fieldList(r.fields);
        bNoAppend = r.noAppend;
        buildOrder();
        bPos = 0;
        for (int i = 0; i < (int)bOrder.size(); ++i)
            if (bOrder[i] == X.A().rec) bPos = i;
        bTop = std::max(0, bPos - 3);
        bField = 0;
        bLeft = 0;
        loadBrowseCell();
    }
    int curRec() const { return bOrder.empty() ? 0 : bOrder[bPos]; }
    void loadBrowseCell() {
        xb::Table* t = X.T();
        if (bOrder.empty()) {
            bfe.set("", 'C');
            return;
        }
        int f = bFields[bField];
        bfe.set(editText(t, curRec(), f), t->fields[f].type == 'M' ? 'X' : t->fields[f].type);
        bfe.clearOnType = t->fields[f].type == 'N';
        X.go(curRec());
    }
    void commitBrowseCell() {
        if (bOrder.empty() || !bfe.changed) return;
        storeField(X.T(), curRec(), bFields[bField], bfe.buf);
        bfe.changed = false;
    }
    int browseRows() const { return std::max(1, statusRow() - browseTop() - 1); }
    int browseTop() const { return X.menu ? 7 : 1; }
    void browseMove(int d) {
        commitBrowseCell();
        int n = (int)bOrder.size();
        if (bPos + d >= n) {
            if (d == 1 && !bNoAppend) {
                fsAsk(U("Add new records? (Y/N)"), [this](char32_t c) {
                    if (upc(c) != U'Y') return;
                    int r = X.T()->appendBlank();
                    X.indexesChanged(X.A());
                    bOrder.push_back(r);
                    bPos = (int)bOrder.size() - 1;
                    bField = 0;
                    if (bPos >= bTop + browseRows()) bTop = bPos - browseRows() + 1;
                    loadBrowseCell();
                });
                return;
            }
            bPos = std::max(0, n - 1);
        } else bPos = std::max(0, bPos + d);
        if (bPos < bTop) bTop = bPos;
        if (bPos >= bTop + browseRows()) bTop = bPos - browseRows() + 1;
        loadBrowseCell();
    }
    void browseField(int d) {
        commitBrowseCell();
        int n = (int)bFields.size();
        int nf = bField + d;
        if (nf >= n) {
            nf = 0;
            bField = 0;
            browseMove(1);
            return;
        }
        if (nf < 0) nf = 0;
        bField = nf;
        if (bField < bLeft) bLeft = bField;
        loadBrowseCell();
    }
    void endFullScreen() {
        X.resume("");
        X.con.clear();
        X.con.row = X.con.scrollBottom;
        mode = M_DOT;
        if (assistActive) {
            mode = M_ASSIST;
            return;
        }
        pump();
    }
    void browseKey(const Key& k) {
        if (fsAnswer(k)) return;
        msg.clear();
        if (k.vk == FK(1)) {
            X.menu = !X.menu;
            return;
        }
        if (k.vk == FK(10)) {
            browseMenu();
            return;
        }
        if (bOrder.empty()) {
            if (k.vk == VK_ESCAPE || (k.ctrl && (k.vk == VK_END || k.vk == 'W'))) endFullScreen();
            else if (!bNoAppend) browseMove(1);
            eatChar = true;
            return;
        }
        if (k.ctrl && (k.vk == VK_END || k.vk == 'W')) {
            commitBrowseCell();
            endFullScreen();
            return;
        }
        if (k.ctrl && k.vk == 'U') {
            X.T()->setDeleted(curRec(), !X.T()->deleted(curRec()));
            return;
        }
        if (k.ctrl && (k.vk == VK_NEXT || k.vk == VK_HOME) && X.T()->fields[bFields[bField]].type == 'M') {
            commitBrowseCell();
            startEditor("", X.cur, curRec() * 256 + bFields[bField]);
            return;
        }
        if (k.ctrl && k.vk == VK_LEFT) {
            if (bLeft > 0) --bLeft;
            if (bField > bLeft + 8) browseField(-1);
            if (bField < bLeft) { commitBrowseCell(); bField = bLeft; loadBrowseCell(); }
            return;
        }
        if (k.ctrl && k.vk == VK_RIGHT) {
            if (bLeft + 1 < (int)bFields.size()) ++bLeft;
            if (bField < bLeft) { commitBrowseCell(); bField = bLeft; loadBrowseCell(); }
            return;
        }
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; endFullScreen(); return;
            case VK_UP: browseMove(-1); return;
            case VK_DOWN: browseMove(1); return;
            case VK_PRIOR: browseMove(-browseRows()); return;
            case VK_NEXT: browseMove(browseRows()); return;
            case VK_HOME: browseField(-1); return;
            case VK_END: browseField(1); return;
            case VK_RETURN: eatChar = true; browseField(1); return;
            case VK_TAB: eatChar = true; browseField(k.shift ? -1 : 1); return;
            case VK_RIGHT:
                if (bfe.atEnd() || bfe.type == 'X') browseField(1);
                else bfe.right();
                return;
            case VK_LEFT:
                if (bfe.cur == 0) {
                    if (bField > 0) {
                        browseField(-1);
                        bfe.cur = std::max(0, bfe.width() - 1);
                    }
                } else bfe.left();
                return;
            default: break;
        }
        if (bfe.type != 'X') editKey(bfe, k);
    }
    void browseChar(char32_t c) {
        if (fsAnswerChar(c)) return;
        if (c < 32 || bOrder.empty() || bfe.type == 'X') return;
        if (!bfe.type_(c, insertMode)) {
            if (X.bell) A.beep();
            return;
        }
        if (bfe.atEnd() && !X.confirm) browseField(1);
    }
    void browseMenu() {
        menuBox = PickBox{};
        menuBox.items = {"Top", "Bottom", "Lock", "Record No.", "Freeze"};
        menuBox.dim = {false, false, true, false, true};
        menuBox.x = 0;
        menuBox.y = 0;
        menuOn = true;
        menuPick = [this](int i) {
            commitBrowseCell();
            if (i == 0) bPos = 0;
            else if (i == 1) bPos = std::max(0, (int)bOrder.size() - 1);
            else if (i == 3) {
                fsLine(U("Enter record number: "), [this](const std::u32string& v) {
                    int r = std::atoi(S8(v).c_str());
                    for (int k = 0; k < (int)bOrder.size(); ++k)
                        if (bOrder[k] == r) bPos = k;
                    if (bPos < bTop || bPos >= bTop + browseRows()) bTop = std::max(0, bPos - 2);
                    loadBrowseCell();
                });
                return;
            }
            if (bPos < bTop || bPos >= bTop + browseRows()) bTop = std::max(0, bPos - 2);
            loadBrowseCell();
        };
    }
    void drawBrowse(Screen& s) {
        s.clear(cStd());
        drawMenuBox(s, {"CURSOR    <-- -->     UP    DOWN       DELETE          Insert Mode:  Ins",
                        "Char:      <-  ->     Record:  Up Dn   Char:    Del    Exit:         ^End",
                        "Field:   Home End     Page:  PgUp PgDn Field:   ^Y     Abort:        Esc",
                        "Pan:      ^<- ^->     Help:  F1        Record:  ^U     Set Options:  F10"});
        xb::Table* t = X.T();
        int y0 = browseTop();
        // column positions from bLeft
        std::vector<std::pair<int, int>> cols;  // field list index, x
        int x = 0;
        for (int i = bLeft; i < (int)bFields.size(); ++i) {
            const xb::Field& f = t->fields[bFields[i]];
            int w = std::max(dispWidth(f), (int)f.name.size());
            if (x + w > W && !cols.empty()) break;
            cols.push_back({i, x});
            x += w + 1;
        }
        for (size_t c = 0; c < cols.size(); ++c) {
            const xb::Field& f = t->fields[bFields[cols[c].first]];
            int w = std::max(dispWidth(f), (int)f.name.size());
            std::u32string nm = U8(f.name);
            s.text(cols[c].second, y0 - 1, nm, cStd(), w);
            for (int i = (int)nm.size(); i < w; ++i) s.put(cols[c].second + i, y0 - 1, 0x2500, cStd());
            if (c + 1 < cols.size()) s.put(cols[c].second + w, y0 - 1, 0x252C, cStd());
        }
        for (int r = 0; r < browseRows() && bTop + r < (int)bOrder.size(); ++r) {
            int rec = bOrder[bTop + r];
            int y = y0 + r;
            bool curRow = bTop + r == bPos;
            for (size_t c = 0; c < cols.size(); ++c) {
                int fi = bFields[cols[c].first];
                const xb::Field& f = t->fields[fi];
                int w = std::max(dispWidth(f), (int)f.name.size());
                bool curCell = curRow && cols[c].first == bField;
                std::u32string v = curCell ? bfe.buf : U8(editText(t, rec, fi));
                s.text(cols[c].second, y, v, curRow ? cHi() : cStd(), w);
                if (c + 1 < cols.size()) s.put(cols[c].second + w, y, 0x2502, cStd());
                if (curCell) {
                    s.curOn = true;
                    s.curX = cols[c].second + std::min(bfe.cur, std::max(0, (int)v.size() - 1));
                    s.curY = y;
                    s.curBlock = !insertMode;
                }
            }
        }
        drawStatus(s, "BROWSE", U"", !bOrder.empty() && t->deleted(curRec()));
        drawMessage(s, !fsPrompt.empty() ? fsPrompt : !msg.empty() ? msg : U("View and edit fields."));
        if (menuOn) drawPickBox(s, menuBox);
        drawFsLine(s);
    }

    // a one-line answer on the message line of a full-screen command
    bool fsLineOn = false;
    std::u32string fsLineLabel;
    std::function<void(const std::u32string&)> fsLineDone;
    void fsLine(const std::u32string& label, std::function<void(const std::u32string&)> f) {
        fsLineOn = true;
        fsLineLabel = label;
        line.clear();
        lcur = 0;
        fsLineDone = std::move(f);
    }
    void drawFsLine(Screen& s) {
        if (!fsLineOn) return;
        int y = H - 2;
        s.fill(0, y, W, 1, U' ', cStd());
        s.text(0, y, fsLineLabel + line, cStd(), W);
        s.curOn = true;
        s.curX = std::min(W - 1, (int)fsLineLabel.size() + lcur);
        s.curY = y;
    }
    bool fsLineKey(const Key& k) {
        if (!fsLineOn) return false;
        if (k.vk == VK_RETURN || k.vk == VK_ESCAPE) {
            eatChar = true;
            fsLineOn = false;
            auto f = fsLineDone;
            fsLineDone = nullptr;
            if (k.vk == VK_RETURN && f) f(line);
            return true;
        }
        Key kk = k;
        (void)kk;
        switch (k.vk) {
            case VK_LEFT: if (lcur > 0) --lcur; break;
            case VK_RIGHT: if (lcur < (int)line.size()) ++lcur; break;
            case VK_BACK: eatChar = true; if (lcur > 0) line.erase(--lcur, 1); break;
            case VK_DELETE: if (lcur < (int)line.size()) line.erase(lcur, 1); break;
            case VK_HOME: lcur = 0; break;
            case VK_END: lcur = (int)line.size(); break;
            default: break;
        }
        return true;
    }
    bool fsLineChar(char32_t c) {
        if (!fsLineOn) return false;
        if (c >= 32) line.insert(line.begin() + lcur++, c);
        return true;
    }

    // pick boxes (BROWSE menu, ASSIST)
    PickBox menuBox;
    bool menuOn = false;
    std::function<void(int)> menuPick;
    void drawPickBox(Screen& s, const PickBox& b) {
        int w = (int)b.title.size() + 4;
        for (auto& i : b.items) w = std::max(w, (int)U8(i).size() + 4);
        int h = (int)b.items.size() + 2;
        int x = std::min(b.x, std::max(0, W - w)), y = b.y;
        s.fill(x, y, w, h, U' ', cStd());
        s.box(x, y, w, h, cStd(), false);
        if (!b.title.empty()) s.text(x + 2, y, U8(b.title), cStd());
        for (int i = 0; i < (int)b.items.size(); ++i) {
            bool dim = i < (int)b.dim.size() && b.dim[i];
            uint8_t a = i == b.sel ? cHi() : dim ? (uint8_t)((cStd() & 0xF0) | 0x08) : cStd();
            std::u32string t = U(" ") + U8(b.items[i]);
            while ((int)t.size() < w - 2) t += U' ';
            s.text(x + 1, y + 1 + i, t, a, w - 2);
        }
    }
    bool pickBoxKey(PickBox& b, const Key& k, int& chosen) {  // true when handled; chosen >= 0 on Enter
        chosen = -1;
        int n = (int)b.items.size();
        auto ok = [&](int i) { return !(i < (int)b.dim.size() && b.dim[i]); };
        switch (k.vk) {
            case VK_UP:
                for (int i = 1; i <= n; ++i)
                    if (ok((b.sel - i + n) % n)) { b.sel = (b.sel - i + n) % n; break; }
                return true;
            case VK_DOWN:
                for (int i = 1; i <= n; ++i)
                    if (ok((b.sel + i) % n)) { b.sel = (b.sel + i) % n; break; }
                return true;
            case VK_HOME: b.sel = 0; return true;
            case VK_END: b.sel = n - 1; return true;
            case VK_RETURN:
                eatChar = true;
                if (n && ok(b.sel)) chosen = b.sel;
                else A.beep();
                return true;
            default: return false;
        }
    }
    bool menuBoxKey(const Key& k) {
        if (!menuOn) return false;
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            menuOn = false;
            return true;
        }
        int c;
        pickBoxKey(menuBox, k, c);
        if (c >= 0) {
            menuOn = false;
            if (menuPick) menuPick(c);
        }
        return true;
    }

    // ============================================================ EDIT / APPEND
    bool fAppend = false;
    bool fNew = false;            // APPEND: the record on screen is not in the file yet
    std::vector<int> fFields;
    std::vector<FieldEdit> fBuf;
    int fField = 0, fTopField = 0;
    int fRec = 0;
    bool fDel = false;
    void startForm(bool append, const xb::Request& r) {
        mode = M_FORM;
        fAppend = append;
        fFields = fieldList(r.fields);
        fField = 0;
        fTopField = 0;
        if (append) newRecord();
        else {
            if (X.A().eof || X.T()->count() == 0) {
                if (X.T()->count() == 0) {  // nothing to edit: like dBASE, offer the blank form
                    fAppend = true;
                    newRecord();
                    return;
                }
                X.top();
            }
            loadRecord(X.A().rec);
        }
    }
    void newRecord() {
        fNew = true;
        fRec = 0;
        fDel = false;
        xb::Table* t = X.T();
        fBuf.clear();
        for (int f : fFields) {
            FieldEdit fe;
            const xb::Field& fd = t->fields[f];
            fe.set(fd.type == 'M' ? std::string("memo") : X.toEditText(xb::Val{}, fd.type, dispWidth(fd), fd.dec), fd.type == 'M' ? 'X' : fd.type);
            if (fd.type == 'N') {
                fe.set(std::string(fd.len, ' '), 'N');
                fe.clearOnType = true;
            }
            if (fd.type == 'C') fe.set(std::string(fd.len, ' '), 'C');
            fBuf.push_back(fe);
        }
        fField = 0;
        fTopField = 0;
    }
    void loadRecord(int rec) {
        fNew = false;
        fRec = rec;
        X.go(rec);
        xb::Table* t = X.T();
        fDel = t->deleted(rec);
        fBuf.clear();
        for (int f : fFields) {
            FieldEdit fe;
            fe.set(editText(t, rec, f), t->fields[f].type == 'M' ? 'X' : t->fields[f].type);
            fe.clearOnType = t->fields[f].type == 'N';
            fBuf.push_back(fe);
        }
    }
    bool formDirty() const {
        for (auto& fe : fBuf)
            if (fe.changed) return true;
        return false;
    }
    void saveRecord() {
        xb::Table* t = X.T();
        if (fNew) {
            if (!formDirty()) return;
            fRec = t->appendBlank();
            fNew = false;
        }
        for (size_t i = 0; i < fFields.size(); ++i)
            if (fBuf[i].changed) storeField(t, fRec, fFields[i], fBuf[i].buf);
        if (t->deleted(fRec) != fDel) t->setDeleted(fRec, fDel);
        X.indexesChanged(X.A());
        X.go(fRec);
        for (auto& fe : fBuf) fe.changed = false;
    }
    void formRecord(int d) {  // PgDn / PgUp
        saveRecord();
        if (fAppend) {
            if (d > 0) {
                newRecord();
                return;
            }
            if (fRec == 0) fRec = X.T()->count();
            if (fRec > 1) loadRecord(fRec - 1);
            fAppend = false;
            return;
        }
        X.go(fRec);
        X.skip(d);
        if (X.A().eof) {
            endFullScreen();
            return;
        }
        if (X.A().bof) {
            X.top();
        }
        loadRecord(X.A().rec);
        fField = 0;
    }
    int formTop() const { return X.menu ? 7 : 1; }
    int formRows() const { return std::max(1, statusRow() - formTop() - 1); }
    void formField(int d) {
        {   // a number goes back to the right when the cursor leaves it
            FieldEdit& fe = fBuf[fField];
            const xb::Field& fd = X.T()->fields[fFields[fField]];
            if (fd.type == 'N' && fe.changed) {
                fe.buf = U8(X.toEditText(X.fromText(S8(fe.buf), 'N', fd.dec), 'N', fd.len, fd.dec));
                fe.clearOnType = true;
            }
        }
        int n = (int)fFields.size();
        int nf = fField + d;
        if (nf >= n) {
            if (fAppend && fNew && !formDirty()) {  // Enter on an empty new record ends APPEND
                endFullScreen();
                return;
            }
            formRecord(1);
            fField = 0;
            fTopField = 0;
            return;
        }
        if (nf < 0) nf = 0;
        fField = nf;
        if (fField < fTopField) fTopField = fField;
        if (fField >= fTopField + formRows()) fTopField = fField - formRows() + 1;
    }
    void formKey(const Key& k) {
        if (fsAnswer(k)) return;
        msg.clear();
        FieldEdit& fe = fBuf[fField];
        if (k.vk == FK(1)) {
            X.menu = !X.menu;
            return;
        }
        if (k.ctrl && (k.vk == VK_END || k.vk == 'W')) {
            saveRecord();
            endFullScreen();
            return;
        }
        if (k.ctrl && k.vk == 'U') {
            fDel = !fDel;
            return;
        }
        if (k.ctrl && (k.vk == VK_NEXT || k.vk == VK_HOME) && fe.type == 'X') {  // the memo
            if (fNew) {
                fBuf[fField].changed = true;
                saveRecord();
            } else saveRecord();
            startEditor("", X.cur, fRec * 256 + fFields[fField]);
            return;
        }
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; endFullScreen(); return;
            case VK_RETURN:
                eatChar = true;
                if (fAppend && fNew && fField == 0 && !formDirty()) {
                    endFullScreen();
                    return;
                }
                formField(1);
                return;
            case VK_DOWN: formField(1); return;
            case VK_UP: formField(-1); return;
            case VK_NEXT: formRecord(1); return;
            case VK_PRIOR: formRecord(-1); return;
            case VK_HOME: fe.cur = 0; return;
            case VK_END: fe.cur = (int)xb::trimR(S8(fe.buf)).size(); return;
            default: break;
        }
        if (fe.type != 'X') editKey(fe, k);
    }
    void formChar(char32_t c) {
        if (fsAnswerChar(c)) return;
        if (c < 32) return;
        FieldEdit& fe = fBuf[fField];
        if (fe.type == 'X') return;
        if (!fe.type_(c, insertMode)) {
            if (X.bell) A.beep();
            return;
        }
        if (fe.atEnd() && !X.confirm) {
            if (X.bell) A.beep();
            formField(1);
        }
    }
    void drawForm(Screen& s) {
        s.clear(cStd());
        drawMenuBox(s, {"CURSOR    <-- -->     UP    DOWN       DELETE          Insert Mode:  Ins",
                        "Char:      <-  ->     Field:   Up Dn   Char:    Del    Exit/Save:    ^End",
                        "Word:    Home End     Page:  PgUp PgDn Field:   ^Y     Abort:        Esc",
                        "                      Help:  F1        Record:  ^U     Memo:         ^Home"});
        xb::Table* t = X.T();
        int y0 = formTop();
        for (int i = 0; i < formRows() && fTopField + i < (int)fFields.size(); ++i) {
            int k = fTopField + i;
            const xb::Field& fd = t->fields[fFields[k]];
            int y = y0 + i;
            s.text(0, y, U8(xb::padR(fd.name, 10)), cStd());
            s.text(11, y, fBuf[k].buf, cHi());
            if (k == fField) {
                s.curOn = fBuf[k].type != 'X';
                s.curX = 11 + std::min(fBuf[k].cur, std::max(0, fBuf[k].width() - 1));
                s.curY = y;
                s.curBlock = !insertMode;
            }
        }
        std::u32string rec = fNew ? U("Rec: EOF/") + itou(t->count()) : U("Rec: ") + itou(fRec) + U("/") + itou(t->count());
        drawStatus(s, fAppend ? "APPEND" : "EDIT", rec, fDel);
        drawMessage(s, !fsPrompt.empty() ? fsPrompt : !msg.empty() ? msg : U(""));
    }

    // ============================================================ CREATE / MODIFY STRUCTURE
    struct SField {
        std::u32string name;
        char type = 'C';
        int len = 10, dec = 0;
    };
    std::vector<SField> sf;
    int sRow = 0, sCol = 0, sTop = 0;
    FieldEdit sfe;
    bool sModify = false;
    std::string sPath;
    static const char* typeName(char t) {
        switch (t) {
            case 'N': return "Numeric";
            case 'D': return "Date";
            case 'L': return "Logical";
            case 'M': return "Memo";
            default: return "Character";
        }
    }
    void startStruct(const std::string& path, bool modify) {
        mode = M_STRUCT;
        sModify = modify;
        sPath = path;
        sf.clear();
        if (modify && X.T())
            for (const xb::Field& f : X.T()->fields) sf.push_back({U8(f.name), f.type, f.len, f.dec});
        sf.push_back(SField{});
        sf.back().len = 0;
        sRow = 0;
        sCol = 0;
        sTop = 0;
        loadStructCell();
    }
    bool fixedWidth(char t) const { return t == 'D' || t == 'L' || t == 'M'; }
    void loadStructCell() {
        SField& f = sf[sRow];
        if (sCol == 0) {
            std::u32string n = f.name;
            while (n.size() < 10) n += U' ';
            sfe.set(S8(n), 'C');
            sfe.upper = true;
        } else if (sCol == 2) {
            char b[8];
            std::snprintf(b, sizeof b, "%3d", f.len);
            sfe.set(f.len ? b : "   ", 'N');
            sfe.clearOnType = true;
        } else if (sCol == 3) {
            char b[8];
            std::snprintf(b, sizeof b, "%2d", f.dec);
            sfe.set(b, 'N');
            sfe.clearOnType = true;
        }
    }
    bool commitStructCell() {
        SField& f = sf[sRow];
        if (sCol == 0) {
            std::string n = xb::trimR(S8(sfe.buf));
            if (!n.empty() && !(std::isalpha((unsigned char)n[0]))) {
                msg = U("Field names begin with a letter and may contain letters, digits and underscores");
                A.beep();
                return false;
            }
            for (char c : n)
                if (!(std::isalnum((unsigned char)c) || c == '_')) {
                    msg = U("Field names begin with a letter and may contain letters, digits and underscores");
                    A.beep();
                    return false;
                }
            f.name = U8(xb::upperS(n));
        } else if (sCol == 2) {
            int v = std::atoi(xb::trimL(S8(sfe.buf)).c_str());
            int mx = f.type == 'N' ? 19 : 254;
            if (v < 1 || v > mx) {
                msg = U("Field width must be 1 to ") + itou(mx);
                A.beep();
                return false;
            }
            f.len = v;
        } else if (sCol == 3) {
            int v = std::atoi(xb::trimL(S8(sfe.buf)).c_str());
            if (v < 0 || (v > 0 && v > f.len - 2) || v > 15) {
                msg = U("Decimals must be 0 to the width less 2");
                A.beep();
                return false;
            }
            f.dec = v;
        }
        return true;
    }
    int structBytes() const {
        int n = 1;
        for (auto& f : sf)
            if (!f.name.empty()) n += f.len;
        return n;
    }
    void structCell(int d) {  // next / previous cell, wrapping to the next field
        if (!commitStructCell()) return;
        SField& f = sf[sRow];
        if (sCol == 0 && f.name.empty() && d > 0) return;  // an empty name: nothing more on this row
        int c = sCol + d;
        if (c == 1 && d > 0 && f.type != 'N' && fixedWidth(f.type)) c = 4;
        if (c == 3 && f.type != 'N') c = d > 0 ? 4 : 2;
        if (c == 2 && fixedWidth(f.type)) c = d > 0 ? 4 : 1;
        if (c >= 4) {
            if (f.len == 0) {
                msg = U("Enter the field width.");
                sCol = 2;
                loadStructCell();
                return;
            }
            structRow(1);
            sCol = 0;
            loadStructCell();
            return;
        }
        if (c < 0) {
            if (sRow > 0) {
                --sRow;
                sCol = sf[sRow].type == 'N' ? 3 : fixedWidth(sf[sRow].type) ? 1 : 2;
            } else c = 0;
        }
        if (c >= 0) sCol = c;
        loadStructCell();
    }
    void structRow(int d) {
        int nr = sRow + d;
        if (nr < 0) return;
        if (nr >= (int)sf.size()) {
            if (sf.back().name.empty()) return;
            if ((int)sf.size() >= 128) {
                msg = U("Too many fields.");
                return;
            }
            sf.push_back(SField{});
            sf.back().len = 0;
        }
        sRow = nr;
        int rows = std::max(1, statusRow() - structTop() - 1);
        if (sRow < sTop) sTop = sRow;
        if (sRow >= sTop + rows) sTop = sRow - rows + 1;
        if (sCol == 3 && sf[sRow].type != 'N') sCol = 0;
        loadStructCell();
    }
    int structTop() const { return (X.menu ? 7 : 1) + 2; }
    void setType(char t) {
        SField& f = sf[sRow];
        f.type = t;
        if (t == 'D') f.len = 8;
        if (t == 'L') f.len = 1;
        if (t == 'M') f.len = 10;
        if (t != 'N') f.dec = 0;
        if ((t == 'C' || t == 'N') && (f.len == 0 || fixedWidth(t))) f.len = 0;
    }
    void finishStruct() {
        std::vector<xb::Field> fields;
        for (auto& f : sf) {
            if (f.name.empty()) continue;
            if (f.len == 0) {
                msg = U("Field ") + f.name + U(" has no width.");
                A.beep();
                return;
            }
            xb::Field x;
            x.name = S8(f.name).substr(0, 10);
            x.type = f.type;
            x.len = f.len;
            x.dec = f.dec;
            fields.push_back(x);
        }
        if (fields.empty()) {
            endStruct();
            return;
        }
        fsAsk(U("Press ENTER to confirm. Any other key to resume."), [this, fields](char32_t c) {
            if (c != U'\r') return;
            std::string err;
            bool ok = sModify ? X.modifyStructure(fields, err) : X.createTable(sPath, fields, err);
            if (!ok) {
                msg = U8(err);
                A.beep();
                return;
            }
            if (sModify) {
                endStruct();
                return;
            }
            fsAsk(U("Input data records now? (Y/N)"), [this](char32_t a) {
                X.resume("");
                if (upc(a) == U'Y') {
                    xb::Request r;
                    r.type = xb::RQ_APPEND;
                    X.req = r;
                    startForm(true, r);
                    return;
                }
                endStruct(false);
            });
        });
    }
    void endStruct(bool resume = true) {
        if (resume) X.resume("");
        X.con.clear();
        X.con.row = X.con.scrollBottom;
        mode = assistActive ? M_ASSIST : M_DOT;
        if (!assistActive) pump();
    }
    void structKey(const Key& k) {
        if (fsAnswer(k)) return;
        msg.clear();
        if (k.vk == FK(1)) {
            X.menu = !X.menu;
            return;
        }
        if (k.ctrl && (k.vk == VK_END || k.vk == 'W')) {
            if (commitStructCell()) finishStruct();
            return;
        }
        if (k.ctrl && k.vk == 'N') {  // insert a field here
            if (!commitStructCell()) return;
            SField f;
            f.len = 0;
            sf.insert(sf.begin() + sRow, f);
            sCol = 0;
            loadStructCell();
            return;
        }
        if (k.ctrl && k.vk == 'U') {  // delete this field
            if (sf.size() > 1) sf.erase(sf.begin() + sRow);
            if (sRow >= (int)sf.size()) sRow = (int)sf.size() - 1;
            if (!sf.back().name.empty()) {
                sf.push_back(SField{});
                sf.back().len = 0;
            }
            sCol = 0;
            loadStructCell();
            return;
        }
        if (sCol == 1) {  // the type: space cycles, a letter picks
            if (k.vk == VK_SPACE) {
                static const char order[] = "CNDLM";
                const char* p = std::strchr(order, sf[sRow].type);
                setType(order[((p ? p - order : 0) + 1) % 5]);
                eatChar = true;
                return;
            }
        }
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                fsAsk(U("Are you sure you want to abandon operation? (Y/N)"), [this](char32_t c) {
                    if (upc(c) == U'Y') endStruct();
                });
                return;
            case VK_RETURN: eatChar = true; structCell(1); return;
            case VK_UP: if (commitStructCell()) structRow(-1); return;
            case VK_DOWN: if (commitStructCell()) structRow(1); return;
            case VK_PRIOR: if (commitStructCell()) structRow(-8); return;
            case VK_NEXT: if (commitStructCell()) structRow(8); return;
            case VK_RIGHT:
                if (sCol == 1 || sfe.atEnd()) structCell(1);
                else sfe.right();
                return;
            case VK_LEFT:
                if (sCol == 1 || sfe.cur == 0) structCell(-1);
                else sfe.left();
                return;
            case VK_HOME: sfe.cur = 0; return;
            case VK_END: sfe.cur = (int)xb::trimR(S8(sfe.buf)).size(); return;
            default: break;
        }
        if (sCol != 1) editKey(sfe, k);
    }
    void structChar(char32_t c) {
        if (fsAnswerChar(c)) return;
        if (c < 32) return;
        if (sCol == 1) {
            char32_t u = upc(c);
            if (u == U'C' || u == U'N' || u == U'D' || u == U'L' || u == U'M') {
                setType((char)u);
                structCell(1);
            } else A.beep();
            return;
        }
        if (sCol == 0 && sfe.cur >= 10) return;
        if (!sfe.type_(c, insertMode)) {
            A.beep();
            return;
        }
        if (sfe.atEnd()) structCell(1);
    }
    void drawStruct(Screen& s) {
        s.clear(cStd());
        drawMenuBox(s, {"CURSOR    <-- -->     INSERT          DELETE           Up a field:    Up",
                        "Char:      <-  ->     Char:    Ins    Char:    Del     Down a field:  Dn",
                        "Word:    Home End     Field:   ^N     Word:    ^Y      Exit/Save:     ^End",
                        "Pan:      ^<- ^->     Help:    F1     Field:   ^U      Abort:         Esc"});
        int y0 = structTop();
        char b[64];
        std::snprintf(b, sizeof b, "Bytes remaining:   %5d", 4000 - structBytes());
        s.text(0, y0 - 2, b, cStd());
        s.text(0, y0 - 1, "      Field Name  Type        Width   Dec", cStd());
        int rows = std::max(1, statusRow() - y0 - 1);
        for (int i = 0; i < rows && sTop + i < (int)sf.size(); ++i) {
            int k = sTop + i, y = y0 + i;
            const SField& f = sf[k];
            std::snprintf(b, sizeof b, "%4d", k + 1);
            s.text(0, y, b, cStd());
            std::u32string name = k == sRow && sCol == 0 ? sfe.buf : f.name;
            while (name.size() < 10) name += U' ';
            s.text(6, y, name, cHi());
            std::u32string ty = U(typeName(f.type));
            while (ty.size() < 9) ty += U' ';
            s.text(18, y, ty, cHi());
            std::u32string wd;
            if (k == sRow && sCol == 2) wd = sfe.buf;
            else if (f.len) {
                std::snprintf(b, sizeof b, "%3d", f.len);
                wd = U(b);
            } else wd = U("   ");
            s.text(30, y, wd, cHi());
            if (f.type == 'N') {
                std::u32string dc;
                if (k == sRow && sCol == 3) dc = sfe.buf;
                else {
                    std::snprintf(b, sizeof b, "%2d", f.dec);
                    dc = U(b);
                }
                s.text(38, y, dc, cHi());
            }
            if (k == sRow) {
                int cx = sCol == 0 ? 6 : sCol == 1 ? 18 : sCol == 2 ? 30 : 38;
                s.curOn = true;
                s.curX = cx + (sCol == 1 ? 0 : std::min(sfe.cur, std::max(0, sfe.width() - 1)));
                s.curY = y;
                s.curBlock = !insertMode;
            }
        }
        std::string file = sPath;
        size_t sl = file.find_last_of("\\/");
        if (sl != std::string::npos) file = file.substr(sl + 1);
        drawStatus(s, sModify ? "MODIFY STRUCTURE" : "CREATE", U("Field: ") + itou(sRow + 1) + U("/") + itou((long long)sf.size()));
        std::u32string m = !fsPrompt.empty() ? fsPrompt : !msg.empty() ? msg
                                                      : sCol == 0 ? U("Enter the field name.")
                                                      : sCol == 1 ? U("Field type: Character, Numeric, Date, Logical, Memo (space changes it)")
                                                      : sCol == 2 ? U("Enter the field width.")
                                                                  : U("Enter the number of decimal places.");
        drawMessage(s, m);
        if (X.status) {
            s.fill(0, H - 1, W, 1, U' ', cStd());
            std::u32string f = U(sModify ? "Modify structure of " : "Create a database file: ") + U8(xb::upperS(file));
            s.text(std::max(0, (W - (int)f.size()) / 2), H - 1, f, cStd(), W);
        }
    }

    // ============================================================ the editor (MODIFY COMMAND, memos)
    std::unique_ptr<Editor> ed;
    std::string edPath;
    int edArea = -1, edKey = -1;   // a memo: area and (record * 256 + field)
    int edReturn = M_DOT;
    void startEditor(const std::string& path, int area, int key) {
        edReturn = mode;
        mode = M_EDITOR;
        edPath = path;
        edArea = area;
        edKey = key;
        ed = std::make_unique<Editor>(std::make_shared<Document>());
        setLayout(*ed, false, 1000, 4, 0, false);
        std::string text;
        if (area >= 0) {
            xb::Table* t = X.areas[area].t.get();
            text = t ? t->get(key / 256, key % 256).s : "";
        } else {
            FILE* f = _wfopen(utf8ToW(path).c_str(), L"rb");
            if (f) {
                char buf[8192];
                size_t n;
                while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
                std::fclose(f);
                size_t z = text.find('\x1A');
                if (z != std::string::npos) text.resize(z);
                text = xb::cp437ToUtf8(text);
            }
        }
        std::string clean;
        for (char c : text)
            if (c != '\r') clean += c;
        if (!clean.empty()) ed->insertText(U8(clean));
        ed->docHome(false);
        ed->doc->dirty = false;
    }
    void endEditor(bool save) {
        if (save && ed) {
            std::u32string t = ed->doc->text(Pos{}, ed->doc->end());
            std::string u = S8(t);
            if (edArea >= 0) {
                xb::Table* tb = X.areas[edArea].t.get();
                if (tb) {
                    tb->put(edKey / 256, edKey % 256, xb::Val::C(u));
                    X.flushAll();
                }
            } else {
                std::string o;
                for (char c : u) {
                    if (c == '\n') o += "\r\n";
                    else o += c;
                }
                if (!o.empty() && o.substr(o.size() - 2) != "\r\n") o += "\r\n";
                o = xb::utf8ToCp437(o);
                FILE* f = _wfopen(utf8ToW(edPath).c_str(), L"wb");
                if (!f) {
                    msg = U("Unable to write the file.");
                    A.beep();
                    return;
                }
                std::fwrite(o.data(), 1, o.size(), f);
                std::fclose(f);
            }
        }
        ed.reset();
        if (edArea >= 0) {  // back to BROWSE / EDIT
            mode = (Mode)edReturn;
            if (mode == M_BROWSE) loadBrowseCell();
            if (mode == M_FORM) loadRecord(fRec);
            return;
        }
        endFullScreen();
    }
    void editorKey(const Key& k) {
        if (fsAnswer(k)) return;
        Editor& e = *ed;
        if (k.vk == FK(1)) {
            X.menu = !X.menu;
            return;
        }
        if (k.ctrl && (k.vk == VK_END || k.vk == 'W')) {
            endEditor(true);
            return;
        }
        if (k.ctrl && k.vk == VK_PRIOR && edArea >= 0) {
            endEditor(true);
            return;
        }
        if (k.vk == VK_ESCAPE || (k.ctrl && k.vk == 'Q')) {
            eatChar = true;
            if (!e.doc->dirty) {
                endEditor(false);
                return;
            }
            fsAsk(U("Are you sure you want to abandon operation? (Y/N)"), [this](char32_t c) {
                if (upc(c) == U'Y') endEditor(false);
            });
            return;
        }
        int rows = std::max(1, statusRow() - (X.menu ? 7 : 1));
        if (k.ctrl) {
            switch (k.vk) {
                case 'Y': e.delLine(); return;
                case 'T': e.delWordRight(); return;
                case 'N': e.newline(); e.left(false); return;
                case 'S': e.left(false); return;
                case 'D': e.right(false); return;
                case 'E': e.up(false); return;
                case 'X': e.down(false); return;
                case 'A': e.wordLeft(false); return;
                case 'F': e.wordRight(false); return;
                case 'R': e.pageUp(rows, false); return;
                case 'C': e.pageDown(rows, false); return;
                case 'V': insertMode = !insertMode; e.overwrite = !insertMode; return;
                case 'G': e.del(); return;
                case VK_LEFT: e.lineHome(false); return;
                case VK_RIGHT: e.lineEnd(false); return;
                case VK_HOME: e.docHome(false); return;
                case VK_END: e.docEnd(false); return;
                default: break;
            }
        }
        switch (k.vk) {
            case VK_LEFT: e.left(false); break;
            case VK_RIGHT: e.right(false); break;
            case VK_UP: e.up(false); break;
            case VK_DOWN: e.down(false); break;
            case VK_HOME: e.wordLeft(false); break;
            case VK_END: e.wordRight(false); break;
            case VK_PRIOR: e.pageUp(rows, false); break;
            case VK_NEXT: e.pageDown(rows, false); break;
            case VK_RETURN: eatChar = true; e.newline(); break;
            case VK_BACK: eatChar = true; e.backspace(); break;
            case VK_DELETE: e.del(); break;
            case VK_INSERT: insertMode = !insertMode; e.overwrite = !insertMode; break;
            case VK_TAB: eatChar = true; e.typeChar(U'\t'); break;
            default: break;
        }
    }
    void editorChar(char32_t c) {
        if (fsAnswerChar(c)) return;
        if (c < 32) return;
        ed->overwrite = !insertMode;
        ed->typeChar(c);
    }
    void drawEditor(Screen& s) {
        s.clear(cStd());
        int top = drawMenuBox(s, {"CURSOR:   <-- -->     INSERT:          DELETE:            Insert Mode:  Ins",
                                  "Char:      <-  ->     Char:    Ins     Char:     Del      Exit/Save:    ^End",
                                  "Word:    Home End     Line:    ^N      Word:     ^T       Abort:        Esc",
                                  "Line:     ^<- ^->     Help:    F1      Line:     ^Y",
                                  "Page:    PgUp PgDn"});
        if (top) ++top;
        else top = 1;
        int h = std::max(1, statusRow() - top);
        TextStyle st;
        st.text = cStd();
        st.bold = cStd();
        st.under = cStd();
        st.ital = cStd();
        st.boldUnder = cStd();
        st.sel = cHi();
        st.realUnder = false;
        st.tabGlyph = U' ';
        drawText(s, *ed, 0, top, W, h, st, true);
        s.curBlock = !insertMode;
        std::string name = edArea >= 0 ? std::string("memo field") : edPath;
        size_t sl = name.find_last_of("\\/");
        if (sl != std::string::npos) name = name.substr(sl + 1);
        drawStatus(s, edArea >= 0 ? "Edit: memo" : "Edit:", U("Line: ") + itou(ed->cur.p + 1) + U(" Col: ") + itou(ed->cur.o + 1));
        std::u32string m = !fsPrompt.empty() ? fsPrompt : !msg.empty() ? msg : U8(xb::upperS(name));
        drawMessage(s, m);
    }

    // ============================================================ ASSIST
    struct AStep {
        int kind = 0;   // 0 a box, 1 a line of text
        PickBox box;
        std::u32string label;
        std::function<void(int)> onPick;
        std::function<void(const std::u32string&)> onText;
        std::function<void(int)> onSide;  // Left/Right in a box (field lists end that way)
        std::vector<std::string> help;    // message line per item
    };
    std::vector<AStep> steps;
    int aTop = 0;
    bool aPulled = true;
    std::string aCmd;           // the command being built (shown on the action line)
    std::string aVerb, aFields, aScope, aFor, aWhile, aExtra;
    bool aWaitKey = false;      // output on the screen: "Press any key to continue work in ASSIST."
    bool aOutput = false;
    PickBox aBox;               // the pull-down
    std::vector<std::string> aHelp;

    void startAssist() {
        assistActive = true;
        mode = M_ASSIST;
        aTop = 0;
        steps.clear();
        aCmd.clear();
        pullDown();
    }
    void leaveAssist() {
        assistActive = false;
        steps.clear();
        mode = M_DOT;
        X.con.clear();
        X.con.row = X.con.scrollBottom;
    }
    bool haveDb() { return X.T() != nullptr; }
    void pullDown() {
        static const char* tops[] = {"Set Up", "Create", "Update", "Position", "Retrieve", "Organize", "Modify", "Tools"};
        (void)tops;
        aBox = PickBox{};
        bool db = haveDb();
        bool idx = db && X.A().order > 0;
        auto add = [&](const char* item, bool dim, const char* help) {
            aBox.items.push_back(item);
            aBox.dim.push_back(dim);
            aHelp.push_back(help);
        };
        aHelp.clear();
        switch (aTop) {
            case 0:
                add("Database file", false, "Select a database file.");
                add("Format for Screen", true, "Select a screen format file.");
                add("Query", true, "Select a query file.");
                add("Catalog", true, "Select a catalog file.");
                add("View", true, "Select a view file.");
                add("Quit dBASE III PLUS", false, "Leave dBASE III PLUS and return to the operating system.");
                break;
            case 1:
                add("Database file", false, "Create a new database file.");
                add("Format", true, "Create a screen format.");
                add("View", true, "Create a view.");
                add("Query", true, "Create a query.");
                add("Report", true, "Create a report form.");
                add("Label", true, "Create a label form.");
                break;
            case 2:
                add("Append", !db, "Add new records to the end of the database file.");
                add("Edit", !db, "Change the contents of records.");
                add("Display", !db, "Display one or more records.");
                add("Browse", !db, "Display and edit records in a table.");
                add("Replace", !db, "Change the contents of a field in records.");
                add("Delete", !db, "Mark records for deletion.");
                add("Recall", !db, "Remove deletion marks.");
                add("Pack", !db, "Remove the records that are marked for deletion.");
                break;
            case 3:
                add("Seek", !idx, "Find a record by its index key.");
                add("Locate", !db, "Find the first record that matches a condition.");
                add("Continue", !db, "Find the next record that matches the condition.");
                add("Skip", !db, "Move forward or backward through the records.");
                add("Goto Record", !db, "Go to the first, the last or a numbered record.");
                break;
            case 4:
                add("List", !db, "Display records without pausing.");
                add("Display", !db, "Display records a screenful at a time.");
                add("Report", true, "Print a report.");
                add("Label", true, "Print labels.");
                add("Sum", !db, "Total numeric fields.");
                add("Average", !db, "Average numeric fields.");
                add("Count", !db, "Count records.");
                break;
            case 5:
                add("Index", !db, "Create an index file.");
                add("Sort", !db, "Create a sorted copy of the database file.");
                add("Copy", !db, "Copy records to another file.");
                break;
            case 6:
                add("Database file", !db, "Change the structure of the database file in use.");
                add("Format", true, "Change a screen format.");
                add("View", true, "Change a view.");
                add("Query", true, "Change a query.");
                add("Report", true, "Change a report form.");
                add("Label", true, "Change a label form.");
                break;
            default:
                add("Set drive", false, "Choose the default drive.");
                add("Copy file", false, "Copy a file.");
                add("Directory", false, "List the files on a drive.");
                add("Rename", false, "Rename a file.");
                add("Erase", false, "Erase a file.");
                add("List structure", !db, "Display the structure of the database file.");
                add("Import", true, "Import a PFS file.");
                add("Export", true, "Export to a PFS file.");
                break;
        }
        aBox.sel = 0;
        while (aBox.sel < (int)aBox.items.size() && aBox.dim[aBox.sel]) ++aBox.sel;
        if (aBox.sel >= (int)aBox.items.size()) aBox.sel = 0;
        aBox.x = topX(aTop);
        aBox.y = 1;
    }
    int topX(int i) const {
        static const char* tops[] = {"Set Up", "Create", "Update", "Position", "Retrieve", "Organize", "Modify", "Tools"};
        int x = 1;
        for (int k = 0; k < i; ++k) x += (int)std::strlen(tops[k]) + 2;
        return x;
    }
    // ---- steps
    void stepBox(const std::vector<std::string>& items, const std::string& title, std::function<void(int)> pick,
                 const std::vector<std::string>& help = {}, std::function<void(int)> side = nullptr) {
        AStep s;
        s.kind = 0;
        s.box.items = items;
        s.box.title = title;
        s.box.x = steps.empty() ? aBox.x + 8 : steps.back().box.x + 8;
        s.box.y = steps.empty() ? 3 : steps.back().box.y + 2;
        s.onPick = std::move(pick);
        s.help = help;
        s.onSide = std::move(side);
        steps.push_back(s);
    }
    void stepText(const std::string& label, std::function<void(const std::u32string&)> done, const std::string& def = "") {
        AStep s;
        s.kind = 1;
        s.label = U8(label);
        s.onText = std::move(done);
        steps.push_back(s);
        line = U8(def);
        lcur = (int)line.size();
    }
    void assistRun(const std::string& cmd, bool output) {
        steps.clear();
        aCmd = cmd;
        aOutput = output;
        X.con.clear();
        X.con.row = 2;
        X.con.col = 0;
        int keep = X.con.scrollBottom;
        X.command(cmd);
        X.con.scrollBottom = keep;
        pump();
    }
    void assistAfterCommand() {
        if (aOutput || !X.lastError.empty()) {
            aWaitKey = true;
            aOutput = false;
        }
        X.lastError.clear();
        pullDown();
    }
    std::string q(const std::string& v) { return "\"" + v + "\""; }
    std::vector<std::string> drives() {
        std::vector<std::string> v;
        for (const std::wstring& d : listDrives()) v.push_back(toUtf8(fromW(d.substr(0, 2))));
        if (v.empty()) v.push_back(X.curDrive());
        return v;
    }
    // a drive, then a file of that drive's current directory (the default directory on its drive)
    void pickFileOn(const std::string& pattern, const std::string& title, std::function<void(const std::string&)> then) {
        auto dv = drives();
        stepBox(dv, "", [this, dv, pattern, title, then](int i) {
            std::string d = dv[i];
            std::string dir = xb::upperS(X.curDrive()) == xb::upperS(d) ? X.defaultDir : d + "\\";
            std::vector<std::string> files = X.listFiles ? X.listFiles(dir, pattern) : std::vector<std::string>();
            if (files.empty()) {
                msg = U("No files of that type on this drive.");
                A.beep();
                return;
            }
            std::vector<std::string> up;
            for (auto& f : files) up.push_back(xb::upperS(f));
            stepBox(up, title, [this, dir, up, then](int k) {
                std::string full = dir;
                if (!full.empty() && full.back() != '\\' && full.back() != '/') full += "\\";
                then(full + up[k]);
            });
        });
    }
    std::vector<std::string> fieldNames() {
        std::vector<std::string> v;
        if (X.T())
            for (auto& f : X.T()->fields) v.push_back(f.name);
        return v;
    }
    std::string assembled() {
        std::string c = aVerb;
        if (!aFields.empty()) c += " " + aFields;
        if (!aExtra.empty()) c += " " + aExtra;
        if (!aScope.empty()) c += " " + aScope;
        if (!aFor.empty()) c += " FOR " + aFor;
        if (!aWhile.empty()) c += " WHILE " + aWhile;
        return c;
    }
    // the condition builder: field, operator, value, then more or done
    void buildCondition(bool whileCond) {
        auto fn = fieldNames();
        stepBox(fn, "", [this, fn, whileCond](int f) {
            std::string field = fn[f];
            int fi = X.T()->fieldIndex(field);
            char ty = X.T()->fields[fi].type;
            std::vector<std::string> ops = {"=  Equal To", "<= Less Than or Equal To", "<  Less Than", ">  More Than",
                                            ">= More Than or Equal To", "<> Not Equal To"};
            if (ty == 'L') ops = {"=  Equal To"};
            stepBox(ops, "", [this, field, ty, whileCond, ops](int o) {
                std::string op = xb::trimR(ops[o].substr(0, 2));
                auto finish = [this, field, op, whileCond](const std::string& val) {
                    std::string cond = field + " " + op + " " + val;
                    std::string& target = whileCond ? aWhile : aFor;
                    target += cond;
                    aCmd = assembled();
                    stepBox({"No more conditions", "Combine with .AND.", "Combine with .OR."}, "", [this, whileCond](int k) {
                        std::string& t = whileCond ? aWhile : aFor;
                        if (k == 0) {
                            while (steps.size() > 1) steps.pop_back();
                            aCmd = assembled();
                            return;
                        }
                        t += k == 1 ? " .AND. " : " .OR. ";
                        while (steps.size() > 1) steps.pop_back();
                        buildCondition(whileCond);
                    });
                };
                if (ty == 'L') {
                    stepBox({".T.", ".F."}, "", [finish](int v) { finish(v == 0 ? ".T." : ".F."); });
                    return;
                }
                const char* lbl = ty == 'C' ? "Enter a character string (without quotes): " : ty == 'D' ? "Enter a date: " : "Enter a numeric value: ";
                stepText(lbl, [this, ty, finish](const std::u32string& v) {
                    std::string s = S8(v);
                    if (ty == 'C') s = q(s);
                    else if (ty == 'D') s = "CTOD(" + q(s) + ")";
                    steps.pop_back();
                    finish(s);
                });
            });
        });
    }
    // the options box under List / Display / Sum ... ("Execute the command" etc.)
    void optionsFor(const std::string& verb, bool fieldList, bool output) {
        aVerb = verb;
        aFields.clear();
        aScope.clear();
        aFor.clear();
        aWhile.clear();
        aExtra.clear();
        aCmd = assembled();
        std::vector<std::string> items = {"Execute the command", "Specify scope"};
        if (fieldList) items.push_back("Construct a field list");
        items.push_back("Build a search condition");
        items.push_back("Build a scope condition");
        stepBox(items, "", [this, fieldList, output, items](int i) {
            const std::string& it = items[i];
            if (it == "Execute the command") {
                std::string c = assembled();
                if (aVerb == "DISPLAY" && aScope.empty() && aFor.empty() && aWhile.empty()) c = "DISPLAY";
                assistRun(c, output);
                return;
            }
            if (it == "Specify scope") {
                stepBox({"Default scope", "ALL", "NEXT", "RECORD", "REST"}, "", [this](int k) {
                    if (k == 0) aScope.clear();
                    else if (k == 1) aScope = "ALL";
                    else if (k == 4) aScope = "REST";
                    else {
                        std::string kw = k == 2 ? "NEXT" : "RECORD";
                        stepText("Enter a numeric value: ", [this, kw](const std::u32string& v) {
                            aScope = kw + " " + S8(v);
                            aCmd = assembled();
                            steps.pop_back();
                            steps.pop_back();
                        });
                        return;
                    }
                    aCmd = assembled();
                    steps.pop_back();
                });
                return;
            }
            if (it == "Construct a field list") {
                aFields.clear();
                auto fn = fieldNames();
                stepBox(fn, "", [this, fn](int f) {
                    aFields += (aFields.empty() ? "" : ",") + fn[f];
                    aCmd = assembled();
                }, {}, [this](int) {
                    steps.pop_back();
                });
                msg = U("Select fields with Enter; press <- or -> when the list is done.");
                return;
            }
            buildCondition(it == "Build a scope condition");
        });
    }
    void assistChoose(int item) {
        switch (aTop) {
            case 0:
                if (item == 0)
                    pickFileOn("*.dbf", "", [this](const std::string& f) {
                        aCmd = "USE " + f;
                        std::vector<std::string> ndx = X.listFiles ? X.listFiles(X.defaultDir, "*.ndx") : std::vector<std::string>();
                        if (ndx.empty()) {
                            assistRun(aCmd, false);
                            return;
                        }
                        stepBox({"No", "Yes"}, "Is the file indexed?", [this, ndx, f](int yes) {
                            if (!yes) {
                                assistRun("USE " + f, false);
                                return;
                            }
                            std::vector<std::string> up;
                            for (auto& n : ndx) up.push_back(xb::upperS(n));
                            aExtra.clear();
                            stepBox(up, "Index files", [this, up, f](int k) {
                                aExtra += (aExtra.empty() ? "" : ",") + up[k];
                                aCmd = "USE " + f + " INDEX " + aExtra;
                            }, {}, [this, f](int) {
                                assistRun("USE " + f + (aExtra.empty() ? "" : " INDEX " + aExtra), false);
                            });
                            msg = U("Select index files with Enter; press <- or -> when done.");
                        });
                    });
                else if (item == 5) assistRun("QUIT", false);
                return;
            case 1:
                if (item == 0)
                    stepBox(drives(), "", [this](int) {
                        stepText("Enter the name of the file: ", [this](const std::u32string& v) {
                            if (v.empty()) return;
                            assistRun("CREATE " + S8(v), false);
                        });
                    });
                return;
            case 2: {
                static const char* verbs[] = {"APPEND", "EDIT", "DISPLAY", "BROWSE", "REPLACE", "DELETE", "RECALL", "PACK"};
                std::string v = verbs[item];
                if (v == "APPEND" || v == "EDIT" || v == "BROWSE" || v == "PACK") {
                    assistRun(v, v == "PACK");
                    return;
                }
                if (v == "REPLACE") {
                    auto fn = fieldNames();
                    stepBox(fn, "", [this, fn](int f) {
                        std::string field = fn[f];
                        char ty = X.T()->fields[X.T()->fieldIndex(field)].type;
                        stepText(ty == 'C' ? "Enter a character string (without quotes): " : "Enter an expression: ",
                                 [this, field, ty](const std::u32string& val) {
                                     steps.clear();
                                     std::string e = S8(val);
                                     if (ty == 'C') e = q(e);
                                     optionsFor("REPLACE", false, true);
                                     aFields = field + " WITH " + e;
                                     aCmd = assembled();
                                 });
                    });
                    return;
                }
                optionsFor(v, v == "DISPLAY", true);
                return;
            }
            case 3:
                if (item == 0) {
                    stepText("Enter an expression: ", [this](const std::u32string& v) { assistRun("SEEK " + S8(v), false); });
                } else if (item == 1) {
                    aVerb = "LOCATE";
                    aFor.clear();
                    aScope.clear();
                    aWhile.clear();
                    aFields.clear();
                    aExtra.clear();
                    stepBox({"Execute the command", "Specify scope", "Build a search condition", "Build a scope condition"}, "",
                            [this](int i) {
                                if (i == 0) {
                                    if (aFor.empty()) {
                                        msg = U("Build a search condition first.");
                                        A.beep();
                                        return;
                                    }
                                    assistRun(assembled(), true);
                                } else if (i == 1)
                                    stepBox({"Default scope", "ALL", "REST"}, "", [this](int k) {
                                        aScope = k == 1 ? "ALL" : k == 2 ? "REST" : "";
                                        aCmd = assembled();
                                        steps.pop_back();
                                    });
                                else buildCondition(i == 3);
                            });
                } else if (item == 2) assistRun("CONTINUE", true);
                else if (item == 3) {
                    stepText("Enter a numeric value: ", [this](const std::u32string& v) { assistRun("SKIP " + (v.empty() ? std::string("1") : S8(v)), true); }, "1");
                } else
                    stepBox({"TOP", "BOTTOM", "RECORD"}, "", [this](int k) {
                        if (k == 0) assistRun("GOTO TOP", false);
                        else if (k == 1) assistRun("GOTO BOTTOM", false);
                        else stepText("Enter a numeric value: ", [this](const std::u32string& v) { assistRun("GOTO " + S8(v), false); });
                    });
                return;
            case 4: {
                static const char* verbs[] = {"LIST", "DISPLAY", "REPORT", "LABEL", "SUM", "AVERAGE", "COUNT"};
                std::string v = verbs[item];
                optionsFor(v, v != "COUNT", true);
                return;
            }
            case 5:
                if (item == 0)
                    stepText("Enter an index key expression: ", [this](const std::u32string& key) {
                        std::string k = S8(key);
                        steps.pop_back();
                        stepBox(drives(), "", [this, k](int) {
                            stepText("Enter the name of the index file: ", [this, k](const std::u32string& f) {
                                assistRun("INDEX ON " + k + " TO " + S8(f), true);
                            });
                        });
                    });
                else if (item == 1) {
                    aFields.clear();
                    auto fn = fieldNames();
                    stepBox(fn, "", [this, fn](int f) {
                        aFields += (aFields.empty() ? "" : ",") + fn[f];
                        aCmd = "SORT ON " + aFields;
                    }, {}, [this](int) {
                        if (aFields.empty()) return;
                        std::string fl = aFields;
                        steps.clear();
                        stepBox(drives(), "", [this, fl](int) {
                            stepText("Enter the name of the file: ", [this, fl](const std::u32string& f) {
                                assistRun("SORT ON " + fl + " TO " + S8(f), true);
                            });
                        });
                    });
                    msg = U("Select the key fields with Enter; press <- or -> when done.");
                } else
                    stepBox(drives(), "", [this](int) {
                        stepText("Enter the name of the file: ", [this](const std::u32string& f) {
                            std::string name = S8(f);
                            steps.clear();
                            optionsFor("COPY TO " + name, true, true);
                        });
                    });
                return;
            case 6:
                if (item == 0) assistRun("MODIFY STRUCTURE", false);
                return;
            default:
                if (item == 0)
                    stepBox(drives(), "", [this](int k) {
                        std::string d = drives()[k];
                        assistRun("SET DEFAULT TO " + (xb::upperS(d) == X.curDrive() ? X.defaultDir : d), false);
                    });
                else if (item == 1)
                    pickFileOn("*.*", "", [this](const std::string& f) {
                        stepText("Enter the name of the target file: ", [this, f](const std::u32string& t) {
                            assistRun("COPY FILE " + f + " TO " + S8(t), false);
                        });
                    });
                else if (item == 2)
                    stepBox(drives(), "", [this](int) {
                        stepBox({".dbf Database Files", ".ndx Index Files", ".prg Command Files", ".txt Text Files", "*.* All Files"}, "",
                                [this](int t) {
                                    static const char* pats[] = {"", "*.ndx", "*.prg", "*.txt", "*.*"};
                                    assistRun(std::string("DIR ") + pats[t], true);
                                });
                    });
                else if (item == 3)
                    pickFileOn("*.*", "", [this](const std::string& f) {
                        stepText("Enter the new name of the file: ", [this, f](const std::u32string& t) {
                            assistRun("RENAME " + f + " TO " + S8(t), false);
                        });
                    });
                else if (item == 4)
                    pickFileOn("*.*", "", [this](const std::string& f) {
                        stepBox({"No", "Yes"}, "Erase " + f + "?", [this, f](int y) {
                            if (y) assistRun("ERASE " + f, true);
                            else steps.clear();
                        });
                    });
                else if (item == 5) assistRun("LIST STRUCTURE", true);
                return;
        }
    }
    void assistKey(const Key& k) {
        if (aWaitKey) {
            aWaitKey = false;
            eatChar = true;
            X.con.clear();
            return;
        }
        if (k.vk == FK(1)) {
            startHelp(aHelp.empty() ? "" : "ASSIST");
            return;
        }
        if (!steps.empty()) {
            AStep& st = steps.back();
            if (k.vk == VK_ESCAPE) {
                eatChar = true;
                steps.pop_back();
                if (steps.empty()) aCmd.clear();
                return;
            }
            if (st.kind == 1) {
                if (k.vk == VK_RETURN) {
                    eatChar = true;
                    auto f = st.onText;
                    std::u32string v = line;
                    if (f) f(v);
                    return;
                }
                switch (k.vk) {
                    case VK_LEFT: if (lcur > 0) --lcur; break;
                    case VK_RIGHT: if (lcur < (int)line.size()) ++lcur; break;
                    case VK_BACK: eatChar = true; if (lcur > 0) line.erase(--lcur, 1); break;
                    case VK_DELETE: if (lcur < (int)line.size()) line.erase(lcur, 1); break;
                    case VK_HOME: lcur = 0; break;
                    case VK_END: lcur = (int)line.size(); break;
                    default: break;
                }
                return;
            }
            if ((k.vk == VK_LEFT || k.vk == VK_RIGHT) && st.onSide) {
                auto f = st.onSide;
                f(0);
                return;
            }
            int c;
            pickBoxKey(st.box, k, c);
            if (c >= 0) {
                auto f = st.onPick;
                f(c);
            }
            return;
        }
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                leaveAssist();
                return;
            case VK_LEFT:
                aTop = (aTop + 7) % 8;
                pullDown();
                return;
            case VK_RIGHT:
                aTop = (aTop + 1) % 8;
                pullDown();
                return;
            default: break;
        }
        int c;
        pickBoxKey(aBox, k, c);
        if (c >= 0) assistChoose(c);
    }
    void assistChar(char32_t c) {
        if (aWaitKey) return;
        if (!steps.empty() && steps.back().kind == 1) {
            if (c >= 32) line.insert(line.begin() + lcur++, c);
            return;
        }
        // the first letter of a top menu
        static const char* tops[] = {"Set Up", "Create", "Update", "Position", "Retrieve", "Organize", "Modify", "Tools"};
        if (steps.empty())
            for (int i = 0; i < 8; ++i)
                if (upc(c) == (char32_t)tops[i][0]) {
                    aTop = i;
                    pullDown();
                    return;
                }
    }
    void drawAssist(Screen& s) {
        static const char* tops[] = {"Set Up", "Create", "Update", "Position", "Retrieve", "Organize", "Modify", "Tools"};
        s.clear(cStd());
        if (aWaitKey) drawConsole(s);
        s.fill(0, 0, W, 1, U' ', cBar());
        for (int i = 0; i < 8; ++i) s.text(topX(i), 0, tops[i], i == aTop ? cStd() : cBar());
        SYSTEMTIME t;
        GetLocalTime(&t);
        char b[32];
        int h12 = t.wHour % 12 == 0 ? 12 : t.wHour % 12;
        std::snprintf(b, sizeof b, "%02d:%02d:%02d %s", h12, t.wMinute, t.wSecond, t.wHour < 12 ? "am" : "pm");
        s.text(W - 11, 0, b, cBar());
        if (aWaitKey) {
            drawStatus(s, "ASSIST");
            drawMessage(s, U("Press any key to continue work in ASSIST."));
            return;
        }
        drawPickBox(s, aBox);
        for (auto& st : steps)
            if (st.kind == 0) drawPickBox(s, st.box);
        int ay = statusRow() - 1;
        s.fill(0, ay, W, 1, U' ', cStd());
        s.text(0, ay, U("Command: ") + U8(aCmd), cStd(), W);
        drawStatus(s, "ASSIST");
        s.fill(0, H - 2, W, 1, U' ', cStd());
        std::u32string nav = U("Move selection bar - ") + std::u32string(1, 0x2191) + std::u32string(1, 0x2193) +
                             U(". Select - ") + std::u32string(1, 0x25C4) + std::u32string(1, 0x2500) + std::u32string(1, 0x2518) +
                             U(". Leave menu - ") + std::u32string(1, 0x2190) + std::u32string(1, 0x2192) + U(". Help - F1. Exit - Esc.");
        if (X.status) s.text(std::max(0, (W - (int)nav.size()) / 2), H - 2, nav, cStd(), W);
        std::u32string m = msg;
        if (m.empty()) {
            if (!steps.empty() && steps.back().kind == 0 && steps.back().box.sel < (int)steps.back().help.size())
                m = U8(steps.back().help[steps.back().box.sel]);
            else if (steps.empty() && aBox.sel < (int)aHelp.size())
                m = U8(aHelp[aBox.sel]);
        }
        s.fill(0, H - 1, W, 1, U' ', cStd());
        s.text(std::max(0, (W - (int)m.size()) / 2), H - 1, m, cStd(), W);
        if (!steps.empty() && steps.back().kind == 1) {
            int y = ay - 2;
            s.fill(0, y, W, 1, U' ', cStd());
            const AStep& st = steps.back();
            s.text(2, y, st.label + line, cHi(), W - 4);
            s.curOn = true;
            s.curX = std::min(W - 1, 2 + (int)st.label.size() + lcur);
            s.curY = y;
        }
    }

    // ============================================================ HELP
    int hSel = 0;
    bool hList = true;
    int hReturn = M_DOT;
    void startHelp(const std::string& topic) {
        if (mode != M_HELP) hReturn = mode;
        mode = M_HELP;
        hList = true;
        hSel = 0;
        if (!topic.empty() && topic != "ASSIST") {
            std::string t = xb::upperS(topic);
            for (int i = 0; i < kHelpN; ++i)
                if (t == kHelp[i].name || (t.size() >= 4 && std::strncmp(kHelp[i].name, t.c_str(), t.size()) == 0)) {
                    hSel = i;
                    hList = false;
                }
        }
    }
    void helpKey(const Key& k) {
        eatChar = true;
        int perCol = std::max(1, H - 8), cols = 5;
        (void)cols;
        if (k.vk == VK_ESCAPE) {
            mode = (Mode)hReturn;
            if (mode == M_HELP) mode = M_DOT;
            return;
        }
        if (!hList) {
            if (k.vk == VK_NEXT) hSel = std::min(kHelpN - 1, hSel + 1);
            else if (k.vk == VK_PRIOR) hSel = std::max(0, hSel - 1);
            else if (k.vk == FK(10) || k.vk == VK_BACK || k.vk == VK_RETURN) hList = true;
            return;
        }
        switch (k.vk) {
            case VK_UP: hSel = std::max(0, hSel - 1); break;
            case VK_DOWN: hSel = std::min(kHelpN - 1, hSel + 1); break;
            case VK_LEFT: hSel = std::max(0, hSel - perCol); break;
            case VK_RIGHT: hSel = std::min(kHelpN - 1, hSel + perCol); break;
            case VK_RETURN: hList = false; break;
            default: break;
        }
    }
    void drawHelp(Screen& s) {
        s.clear(cStd());
        int w = std::min(W, 80);
        s.box(0, 0, w, H - 3, cStd(), true);
        if (hList) {
            s.text(2, 1, "dBASE III PLUS HELP -  Commands and Functions", cStd());
            s.text(2, 2, "Choose a keyword with the arrow keys and press Enter.", cStd());
            int perCol = std::max(1, H - 8);
            for (int i = 0; i < kHelpN; ++i) {
                int col = i / perCol, row = i % perCol;
                s.text(3 + col * 14, 4 + row, kHelp[i].name, i == hSel ? cHi() : cStd());
            }
        } else {
            const HelpEntry& e = kHelp[hSel];
            s.text(2, 1, U(e.name), cHi());
            s.text(2, 3, "Syntax:", cStd());
            // wrap the syntax line
            std::string syn = e.syntax;
            int y = 4;
            while (!syn.empty() && y < H - 5) {
                std::string part = syn.substr(0, w - 6);
                if ((int)syn.size() > w - 6) {
                    size_t sp = part.find_last_of(' ');
                    if (sp != std::string::npos && sp > 10) part = part.substr(0, sp);
                }
                s.text(4, y++, U8(part), cStd(), w - 6);
                syn = syn.size() > part.size() ? xb::trimL(syn.substr(part.size())) : "";
            }
            ++y;
            std::string txt = e.text;
            size_t a = 0;
            while (a <= txt.size() && y < H - 4) {
                size_t b2 = txt.find('\n', a);
                s.text(2, y++, U8(txt.substr(a, b2 == std::string::npos ? std::string::npos : b2 - a)), cStd(), w - 4);
                if (b2 == std::string::npos) break;
                a = b2 + 1;
            }
        }
        drawStatus(s, "HELP", U"");
        drawMessage(s, hList ? U("Esc to leave help.") : U("PgDn next  PgUp previous  F10 or Enter: the list  Esc: leave help"));
    }

    // ============================================================ dispatch
public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        fitConsole();
        adoptDocument();
        s.clear(cStd());
        s.curOn = false;
        // a program keeps running between screen updates
        if (mode == M_DOT && (X.running() || X.req.type != xb::RQ_NONE) && !inPump) {
            inPump = true;
            pump();
            inPump = false;
        }
        switch (mode) {
            case M_DOT:
            case M_LINE:
            case M_KEY: drawDot(s); break;
            case M_READ: drawRead(s); drawStatus(s, ""); break;
            case M_BROWSE: drawBrowse(s); break;
            case M_FORM: drawForm(s); break;
            case M_STRUCT: drawStruct(s); break;
            case M_EDITOR: drawEditor(s); break;
            case M_ASSIST: drawAssist(s); break;
            case M_HELP: drawHelp(s); break;
        }
        if (pr.type != Prompt::NONE) {
            s.fill(0, H - 1, W, 1, U' ', cStd());
            drawPrompt(s, 0, H - 1, cStd(), cStd(), W);
        }
    }
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (promptKey(k)) return;
        if (fsLineKey(k)) return;
        if (menuBoxKey(k)) return;
        // Esc interrupts a running program (SET ESCAPE ON)
        if (k.vk == VK_ESCAPE && X.running() && X.escape && (mode == M_DOT || mode == M_LINE || mode == M_KEY)) {
            eatChar = true;
            X.cancel();
            mode = M_DOT;
            return;
        }
        switch (mode) {
            case M_DOT: if (!X.running()) dotKey(k); break;
            case M_LINE: lineKey(k); break;
            case M_KEY:
                if (k.vk == VK_RETURN || k.vk == VK_ESCAPE || k.vk == VK_SPACE) {
                    eatChar = true;
                    auto f = keyDone;
                    if (f) f(k.vk == VK_RETURN ? U'\r' : k.vk == VK_SPACE ? U' ' : 27);
                }
                break;
            case M_READ: readKey(k); break;
            case M_BROWSE: browseKey(k); break;
            case M_FORM: formKey(k); break;
            case M_STRUCT: structKey(k); break;
            case M_EDITOR: editorKey(k); break;
            case M_ASSIST: assistKey(k); break;
            case M_HELP: helpKey(k); break;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (fsLineChar(c)) return;
        if (menuOn) return;
        switch (mode) {
            case M_DOT: if (!X.running()) dotChar(c); break;
            case M_LINE:
                if (c >= 32) line.insert(line.begin() + lcur++, c);
                break;
            case M_KEY: {
                auto f = keyDone;
                if (f && c >= 32) f(c);
                break;
            }
            case M_READ: readChar(c); break;
            case M_BROWSE: browseChar(c); break;
            case M_FORM: formChar(c); break;
            case M_STRUCT: structChar(c); break;
            case M_EDITOR: editorChar(c); break;
            case M_ASSIST: assistChar(c); break;
            case M_HELP: break;
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (mode == M_ASSIST && y == 0 && steps.empty()) {
            for (int i = 7; i >= 0; --i)
                if (x >= topX(i)) {
                    aTop = i;
                    pullDown();
                    return;
                }
        }
        if (mode == M_ASSIST && steps.empty() && y > aBox.y && y <= aBox.y + (int)aBox.items.size() && x >= aBox.x) {
            int i = y - aBox.y - 1;
            if (!aBox.dim[i]) {
                aBox.sel = i;
                if (ev == ME_DBL || true) assistChoose(i);
            }
        }
    }
    void onWheel(int lines) override {
        if (mode == M_BROWSE && !bOrder.empty()) browseMove(lines > 0 ? 1 : -1);
    }

private:
    bool inPump = false;
    // a .DBF opened from Explorer / the command line becomes the database in use
    void adoptDocument() {
        if (A.eds.empty() || mode != M_DOT || X.running()) return;
        Editor& e = A.ed();
        if (e.doc.get() == lastDoc && e.doc->path == lastPath) return;
        lastDoc = e.doc.get();
        lastPath = e.doc->path;
        std::wstring ext = extOf(e.doc->path);
        if (ext != L".dbf" && ext != L".prg") return;
        std::string p = toUtf8(fromW(e.doc->path));
        if (ext == L".prg") return;  // programs stay text documents (DO runs them)
        std::string err;
        size_t sl = p.find_last_of("\\/");
        if (sl != std::string::npos) X.defaultDir = p.substr(0, sl);
        if (X.use(p, {}, "", err)) {
            X.con.out(". USE " + xb::upperS(p.substr(sl == std::string::npos ? 0 : sl + 1)));
            X.con.newline();
            if (!e.doc->dirty) {
                A.closeDoc(A.curEd);
                lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
                lastPath = A.eds.empty() ? L"" : A.ed().doc->path;
            }
        }
    }
    std::wstring lastPath;
};

}  // namespace

Theme* makeDBaseTheme(App& a) { return new DBaseTheme(a); }
Theme* makeFoxProTheme(App& a) { return new DBaseTheme(a, true); }
Theme* makeClipperTheme(App& a) { return new DBaseTheme(a, false, true); }
xb::Engine& dbaseEngine() { return engine(); }
void dbaseInitEngine(App& a) { dbaseInitEngineImpl(a); }
