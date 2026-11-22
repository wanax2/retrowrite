// qb.h - a QBasic 1.1 interpreter (no UI, no Windows): the language of MS-DOS 5's QBASIC.EXE -
// line numbers and labels, block IF / SELECT CASE / FOR / DO / WHILE, SUB and FUNCTION with
// SHARED and STATIC, user TYPEs, arrays, strings, DATA, files, ON ERROR, and the screen: SCREEN 0
// text with COLOR and LOCATE, and the graphics modes (1, 2, 7, 8, 9, 12, 13) with PSET, LINE,
// CIRCLE, PAINT, DRAW, GET / PUT and PALETTE. PLAY and SOUND go to the host.
//
// The program runs on a coroutine (its own thread, handing control back and forth with the
// caller as the BBS engine does), so INPUT, SLEEP and long loops simply wait: tick() lets it run
// for a slice of time, key() feeds the keyboard. qbasic.cpp (apps/qbasic/dos) is the IDE around it;
// tests/test_qb.cpp runs programs here natively.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace qb {

// what a program needs from outside
struct Host {
    virtual ~Host() {}
    virtual double timer();                                  // seconds since midnight
    virtual std::string date();                              // "10-21-2026"
    virtual std::string time();                              // "14:22:05"
    virtual void sound(double hz, double ms) {}              // SOUND, PLAY, BEEP (hz 0 = a rest)
    virtual bool readFile(const std::string& path, std::string& data);
    virtual bool writeFile(const std::string& path, const std::string& data, bool append);
    virtual bool exists(const std::string& path);
    virtual bool removeFile(const std::string& path);
    virtual bool renameFile(const std::string& from, const std::string& to);
    virtual std::string fullPath(const std::string& p) { return p; }  // relative to the program's folder
};

struct Cell {
    uint8_t ch = ' ';     // CP437
    uint8_t at = 0x07;    // VGA attribute (blink bit = 0x80)
};

// a syntax or run-time error
struct Error {
    int code = 0;          // QBasic's error number (2 = Syntax error ...)
    int line = 0;          // 1-based source line (0 = none)
    std::string msg;
};
std::string errorText(int code);

class Machine;

// ---------------------------------------------------------------- the program as parsed
struct Node;
using NodeP = std::shared_ptr<Node>;

enum Vt : uint8_t { VT_INT = 0, VT_LONG, VT_SINGLE, VT_DOUBLE, VT_STRING, VT_RECORD };

struct TypeDef {
    std::string name;
    struct Field {
        std::string name;
        Vt vt;
        int recType = -1;      // VT_RECORD: index of its TypeDef
        int fixedLen = 0;      // STRING * n
    };
    std::vector<Field> fields;
};

struct Value;
using Rec = std::vector<Value>;
struct Value {
    Vt vt = VT_SINGLE;
    double n = 0;
    std::string s;
    std::shared_ptr<Rec> rec;  // VT_RECORD (copied on assignment)
    int recType = -1;
    int fixedLen = 0;          // a STRING * n variable keeps its length
    bool isStr() const { return vt == VT_STRING; }
    static Value num(double v, Vt t = VT_DOUBLE) {
        Value x;
        x.vt = t;
        x.n = v;
        return x;
    }
    static Value str(const std::string& v) {
        Value x;
        x.vt = VT_STRING;
        x.s = v;
        return x;
    }
};

struct Array {
    std::vector<int> lo, hi;
    std::vector<Value> data;
    Vt vt = VT_SINGLE;
    int recType = -1, fixedLen = 0;
    bool dynamic = false;
};

// an instruction of a procedure: statements and the jumps the control structures become
struct Instr {
    enum Op : uint8_t {
        STMT, JMP, JMPF, JMPT, FOR_INIT, FOR_NEXT, GOSUB, RETURN, END, STOP, NOP, SELECT_SET, CASE_TEST, EXIT_PROC,
    } op = NOP;
    NodeP node;        // STMT: the statement; JMPF: the condition; FOR_*: the FOR node; CASE_TEST: the case list
    int target = -1;   // jumps; FOR_INIT: after the NEXT; FOR_NEXT: the loop body; CASE_TEST: next case
    int slot = -1;     // FOR / SELECT state slot
    int line = 0;      // source line
};

struct Proc {
    std::string name;      // upper case, with its suffix for functions ("FACT#")
    bool isFunction = false, isStatic = false;
    Vt retType = VT_SINGLE;
    struct Param {
        std::string name;
        bool array = false;
        Vt vt = VT_SINGLE;
        int recType = -1;
    };
    std::vector<Param> params;
    std::vector<Instr> code;
    std::map<std::string, int> labels;     // label / line number -> instruction
    std::vector<std::string> shared;       // SHARED names (module variables seen inside)
    int stateSlots = 0;                    // FOR and SELECT CASE state
    int line = 0;
    struct SlotDecl {
        std::string name;
        Vt vt = VT_SINGLE;
        int recType = -1, fixedLen = 0;
    };
    std::vector<SlotDecl> vars, arrays;    // local (module: global) variables and arrays, by slot
    std::string retKey;                    // FUNCTION: the name its value is assigned to
};

struct Program {
    Proc main;
    std::map<std::string, std::shared_ptr<Proc>> procs;   // SUB and FUNCTION by name (upper case)
    std::vector<TypeDef> types;
    std::vector<std::pair<int, Value>> data;               // DATA items: (source line, value)
    std::map<std::string, size_t> dataLabels;              // label / line number -> first DATA item after it
    std::map<std::string, Value> consts;                   // CONST (module level)
    std::vector<std::string> sharedModule;                 // DIM SHARED / COMMON SHARED names
    std::vector<std::string> sourceLines;
};

// parse source (CP437 text, CR LF or LF lines) into p; false + err on a syntax error
bool parse(const std::string& src, Program& p, Error& err);

// ---------------------------------------------------------------- the machine
class Machine {
public:
    explicit Machine(Host& h);
    ~Machine();

    bool load(const std::string& src, Error& err);  // parse (stops a running program)
    void start();                                   // RUN: from the top, everything cleared
    void cont();                                    // CONTINUE after STOP / Ctrl+Break
    void stop();                                    // stop at once (Ctrl+Break: run() returns, "break")
    void tick(int ms);                              // let the program run (up to ms of real time)
    void key(int code);                             // a key: ASCII, or 0x100 + scan code (arrows ...)
    bool running() const { return state == RUNNING || state == WAIT_INPUT || state == WAIT_KEY || state == SLEEPING; }
    bool waitingInput() const { return state == WAIT_INPUT; }
    bool ended() const { return state == ENDED; }
    bool failed() const { return state == FAILED; }
    bool stopped() const { return state == STOPPED; }
    Error error;                                    // after failed()
    int stopLine = 0;                               // STOP / break: the line it stopped at
    bool immediate(const std::string& line, Error& err);  // the Immediate window: a line run at once

    // the screen
    int mode = 0;                                   // SCREEN n
    int cols = 80, rows = 25;                       // text grid
    std::vector<Cell> cells;
    int curX = 0, curY = 0;                         // 0-based
    bool cursorOn = false;                          // LOCATE ,,1 / INPUT
    int pw = 0, ph = 0;                             // graphics: pixels
    std::vector<uint8_t> pix;                       // colour indices
    uint32_t palette[256];                          // 0xRRGGBB for each attribute / colour
    uint64_t screenVersion = 0;                     // bumps when anything shows
    bool textHasGraphics() const { return mode != 0; }

    // the program's own console for the Immediate window and tests
    std::string transcript;                         // every character PRINTed (tests)

private:
    friend class Runner;
    Host& H;
    Program prog;
    bool loaded = false;
    enum State { IDLE, RUNNING, WAIT_INPUT, WAIT_KEY, SLEEPING, ENDED, FAILED, STOPPED } state = IDLE;
    std::thread th;
    std::mutex mu;
    std::condition_variable cv;
    bool myTurn = false, stopping = false, finished = true;
    long long budgetUntil = 0;   // ms clock
    long long clockMs = 0;
    std::deque<int> keys;
    std::unique_ptr<class Runner> run;
    void resume();
    void join();
    void startJob(std::function<void()> job);
public:
    // used by the runner (on its thread)
    bool yieldNow();             // give the UI a turn; false = stopping
    long long nowMs() const { return clockMs; }
    std::deque<int>& keyQueue() { return keys; }
    void setState(int s) { state = (State)s; }
    void stampScreen() { ++screenVersion; }
};

}  // namespace qb
