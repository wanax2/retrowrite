// salt.h - SALT, Telix's script language (Script Application Language for Telix, deadMan's
// Software / Exis, 1988-): C-like source (.SLT) with int and str variables, functions, if / else,
// while, do / while, for, break, continue, return, and the communications built-ins:
//
//   cputs(s) cputc(c) cgetc() cgetct(tenths) cinp_cnt() flushbuf()       the line
//   waitfor(s, secs) track(s, mode) track_hit(h) track_free(h)           watching for text
//   prints(s) printsc(s) printc(c) printn(n) clear_scr() status_wind(s, t) alarm(n)
//   dial(entries, tries, nolink) carrier() online() hangup()
//   send(proto, file) receive(proto, name) capture(file | "*CLOSE*")
//   delay(tenths) inkey() inkeyw() gets(buf, max) terminal()
//   strlen strcat strcpy strupper strlower strcmpi strcmp substr strposi strpos subchr setchr
//   itos stoi toupper tolower curtime date time exit
//
// Strings are passed by reference (a function can change a str argument), ints by value, as in
// SALT. Telix compiled .SLT into .SLC with CS.EXE; this runs the source directly.
//
// It runs as a coroutine: a thread of its own that hands control back and forth with the caller,
// so only one side runs at a time. tick() lets it run until it has to wait (for text, a delay,
// a call, a key, an answer); feed() gives it what came in from the line.
#pragma once
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "script.h"

namespace salt {
struct Node;
struct Func;
struct Val {
    bool isStr = false;
    long long i = 0;
    std::string s;
    static Val num(long long v) { Val r; r.i = v; return r; }
    static Val str(const std::string& v) { Val r; r.isStr = true; r.s = v; return r; }
};
struct Unit;   // the parsed program
}  // namespace salt

class Salt {
public:
    explicit Salt(ScriptHost& h);
    ~Salt();
    bool load(const std::string& text, const std::string& name, std::string& err);
    void start(const std::string& pending = "");   // pending: text already on the line (a prompt)
    void stop(const std::string& why = "Stopped");
    void feed(const char* d, size_t n);
    void tick(int ms);
    void answer(const std::string& text);   // gets()
    void key(int c);                         // a key typed while the script reads the keyboard
    bool running() const { return run; }
    bool waitingForAnswer() const { return waitAsk; }
    bool wantsKeys() const { return run && keysWanted; }
    std::string name, error, status;
    int line() const { return curLine; }
    std::map<std::string, std::string> vars;   // preset str globals: _entry_name etc. (lower case)
    std::vector<std::string> output;           // tests: what prints/printsc showed

private:
    ScriptHost& host;
    std::unique_ptr<salt::Unit> unit;
    // the coroutine
    std::thread th;
    std::mutex mu;
    std::condition_variable cv;
    bool scriptTurn = false, run = false, stopping = false, finished = false;
    std::string stopWhy;
    void resume();      // caller side: let the script run until it yields
    void yield();       // script side: hand control back (throws when stopping)
    void body();
    // time and input
    long long now = 0;  // ms, advanced by tick()
    std::string recent; // received text for waitfor (escape sequences kept: matching is by text)
    std::deque<int> rx; // received bytes for cgetc
    std::deque<int> keys;
    bool keysWanted = false, waitAsk = false, haveAnswer = false;
    std::string answerText;
    int curLine = 0;
    struct Track {
        std::string text;
        size_t got = 0;   // characters matched so far
        bool hit = false, used = false;
    };
    std::vector<Track> tracks;
    friend struct SaltExec;
};
