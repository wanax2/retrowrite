// pascal.h - the Turbo Pascal look's compiler and interpreter (no UI, no Windows).
//
// A program is parsed into a tree (with Turbo Pascal's error numbers and messages, and the line
// and column of the error) and then run by walking the tree. The language is the core of Turbo
// Pascal 5.5: PROGRAM / USES / CONST / TYPE / VAR, procedures and functions (value and VAR
// parameters, nesting, recursion), integer / longint / word / byte, real / double, boolean,
// char, string[n], enumerations, subranges, arrays (several dimensions, any ordinal index),
// records (and WITH), IF / CASE / WHILE / REPEAT / FOR, sets in IN tests, and the standard
// procedures and functions - Write/WriteLn with :width:decimals, Read/ReadLn, Inc/Dec,
// Str/Val, Copy/Pos/Length/Delete/Insert/Concat/UpCase, Abs/Sqr/Sqrt/Sin/Cos/ArcTan/Exp/Ln,
// Trunc/Round/Int/Frac, Ord/Chr/Succ/Pred/Odd, Random/Randomize, High/Low, Halt/Exit and
// Break/Continue - and the Crt unit (ClrScr, GotoXY, WhereX/Y, TextColor, TextBackground,
// Delay, KeyPressed, ReadKey).
//
// The program talks to the screen and keyboard through a Host. A Host also sees every
// statement before it runs (Host::step), which is how the IDE traces, steps, stops at
// breakpoints and lets watches be evaluated while the program is paused.
#pragma once
#include <memory>
#include <string>
#include <vector>

namespace pas {

class Host {
public:
    virtual ~Host() {}
    virtual void write(const std::string& text) = 0;       // at the cursor (\n starts a line)
    virtual bool readLine(std::string& line) = 0;          // false: the program is being stopped
    virtual int readKey() = 0;                             // a character; -1 stops the program
    virtual bool keyPressed() { return false; }
    virtual void clrScr() {}
    virtual void gotoXY(int x, int y) {}
    virtual int whereX() { return 1; }
    virtual int whereY() { return 1; }
    virtual void textColor(int c) {}
    virtual void textBackground(int c) {}
    virtual void delay(int ms) {}
    virtual bool stopRequested() { return false; }         // Ctrl+Break
    // before each statement: its line (1-based) and the depth of calls (0 = the main program)
    virtual void step(int line, int depth) {}
};

struct Error {
    int code = 0;          // Turbo Pascal's error number (compile) or runtime error number
    std::string msg;       // "Error 85: ";" expected."  /  "Runtime error 200: Division by zero"
    int line = 0, col = 0; // 1-based
};

struct Impl;
class Program {
public:
    Program();
    ~Program();
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    bool compile(const std::string& source, Error& err);
    int lines() const;                     // source lines compiled
    // run the compiled program; false and err on a runtime error (err.code 0 when stopped by
    // the user, or by Halt with an exit code (err.code = -1, msg = "Halt(n)"))
    bool run(Host& host, Error& err);
    // while the program is paused in Host::step: an expression in the current routine's scope
    std::string evaluate(const std::string& expr);
    std::string callStack();               // "MAIN / HANOI / HANOI", innermost last
    std::string programName() const;

private:
    std::unique_ptr<Impl> p;
};

// the error text for a compile error number
std::string errorText(int code);
std::string runtimeText(int code);

}  // namespace pas
