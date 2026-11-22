// script.h - the communications app's script language (.SCR files), in the spirit of QModem's:
// one command per line, ";" comments, ":label" lines, strings in quotes with ^M-style control
// characters and %VAR% variables.
//
//   SEND "text^M"            WAITFOR "a" ["b" ...] [secs]   TIMEOUT secs     PAUSE secs
//   IF SUCCESS|FAILURE GOTO label      IF MATCH n GOTO label  IF %v% = "x" GOTO label (= <> < >)
//   GOTO label   GOSUB label   RETURN   SET name "value"   INC name   DEC name
//   ASK name "prompt" [PASSWORD]   DISPLAY "text"   MESSAGE "text"   BEEP   CLEAR
//   DIAL "entry or address"   HANGUP   EMULATION ANSI|VT100|VT102|AVATAR|TTY
//   DOWNLOAD Z|Y|G|X|C|1|K ["file"]   UPLOAD Z|Y|G|X|C|1|K|A "file" ["file" ...]
//   CAPTURE ON ["file"] | OFF   LOG "text"   WHEN "text" "reply"   WHEN CLEAR
//   EXECUTE "other.scr"   EXIT
// Variables: anything SET or ASKed, plus DATE, TIME, NAME, USER, PASSWORD, ADDRESS (the entry
// being called) and MATCH (which WAITFOR string matched).
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

class ScriptHost {
public:
    virtual ~ScriptHost() {}
    virtual void scriptSend(const std::string& bytes) = 0;
    virtual void scriptDisplay(const std::string& text) = 0;   // shown locally on the terminal
    virtual void scriptMessage(const std::string& text) = 0;   // status line message
    virtual bool scriptDial(const std::string& what) = 0;      // false: can't start
    virtual int scriptDialState() = 0;                         // 0 dialing, 1 connected, -1 failed
    virtual void scriptHangup() = 0;
    virtual bool scriptTransfer(int proto, bool upload, const std::vector<std::string>& files) = 0;
    virtual int scriptTransferState() = 0;                     // 0 running, 1 ok, -1 failed
    virtual void scriptCapture(bool on, const std::string& file) = 0;
    virtual void scriptEmulation(int emu) = 0;
    virtual void scriptBeep() = 0;
    virtual void scriptClear() = 0;
    virtual void scriptAsk(const std::string& prompt, bool password) = 0;  // answer with Script::answer
    virtual void scriptLog(const std::string& text) = 0;
    virtual bool scriptConnected() = 0;
    virtual std::string scriptLoad(const std::string& name, bool& ok) = 0;  // EXECUTE: the file's text
};

class Script {
public:
    explicit Script(ScriptHost& h) : host(h) {}
    bool load(const std::string& text, const std::string& name, std::string& err);  // parses; labels checked
    void start();
    void stop(const std::string& why = "Stopped");
    void feed(const char* d, size_t n);  // received bytes (WAITFOR / WHEN)
    void tick(int ms);                   // runs until it has to wait
    void answer(const std::string& text);// ASK
    bool running() const { return run; }
    bool waitingForAnswer() const { return waitAsk; }
    std::string name, error, status;     // status: what it is doing ("Waiting for ...")
    int line() const { return pc < (int)lines.size() ? lines[pc].src : 0; }
    std::map<std::string, std::string> vars;  // upper-case names
    static std::string expand(const std::string& s, const std::map<std::string, std::string>& vars);

private:
    struct Line {
        int src;                 // source line number
        std::string cmd;         // upper-case
        std::vector<std::string> args;  // quoted strings unquoted (escapes still raw), words as written
        std::vector<bool> quoted;
    };
    ScriptHost& host;
    std::vector<Line> lines;
    std::map<std::string, int> labels;
    std::vector<int> stack;
    int pc = 0;
    bool run = false, success = true;
    int timeoutSecs = 30;
    // waiting
    enum Wait { W_NONE, W_FOR, W_PAUSE, W_DIAL, W_XFER, W_ASK } wait = W_NONE;
    int waitMs = 0, waitLimit = 0;
    std::vector<std::string> waitFor;  // upper-cased strings
    std::string recent;                // received text (escape sequences removed), upper-cased
    bool waitAsk = false;
    std::string askVar;
    // ESC-sequence filter
    int escState = 0;
    struct When {
        std::string text, reply;
    };
    std::vector<When> whens;
    std::string whenBuf;
    bool step();  // one command; false = wait or end
    void jump(const std::string& label);
    std::string arg(const Line& l, size_t i) const;  // expanded
    bool compare(const std::string& a, const std::string& op, const std::string& b) const;
};

// "^M" -> CR etc. (also \r \n \t \\ \")
std::string scriptControls(const std::string& s);
