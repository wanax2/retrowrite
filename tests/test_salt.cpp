// test_salt.cpp - SALT, Telix's script language (apps/term/core/salt), native
#include <cstdio>
#include <cstring>
#include "salt.h"
#include "xfer.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

struct Host : ScriptHost {
    std::string sent, shown, msg, logText, captureFile;
    int dialState = 0, xferState = 1, beeps = 0, clears = 0, hangups = 0;
    bool connected = false, capOn = false, askAsked = false;
    std::string dialed, xferFile;
    int xferProto = -1;
    bool xferUp = false;
    void scriptSend(const std::string& b) override { sent += b; }
    void scriptDisplay(const std::string& t) override { shown += t; }
    void scriptMessage(const std::string& t) override { msg = t; }
    bool scriptDial(const std::string& w) override {
        dialed = w;
        dialState = 0;
        return true;
    }
    int scriptDialState() override { return dialState; }
    void scriptHangup() override { ++hangups; connected = false; }
    bool scriptTransfer(int p, bool up, const std::vector<std::string>& f) override {
        xferProto = p;
        xferUp = up;
        xferFile = f.empty() ? "" : f[0];
        xferState = 0;
        return true;
    }
    int scriptTransferState() override { return xferState; }
    void scriptCapture(bool on, const std::string& f) override { capOn = on; captureFile = f; }
    void scriptEmulation(int) override {}
    void scriptBeep() override { ++beeps; }
    void scriptClear() override { ++clears; }
    void scriptAsk(const std::string&, bool) override { askAsked = true; }
    void scriptLog(const std::string& t) override { logText += t; }
    bool scriptConnected() override { return connected; }
    std::string scriptLoad(const std::string&, bool& ok) override { ok = false; return ""; }
};

static bool runAll(Salt& s, Host&, const std::string& src, std::string& err) {
    if (!s.load(src, "T.SLT", err)) return false;
    s.start();
    for (int i = 0; i < 50 && s.running(); ++i) s.tick(100);
    return true;
}

int main() {
    // ---- the language
    {
        Host h;
        Salt s(h);
        std::string err;
        bool ok = runAll(s, h,
                         "int total = 0;\n"
                         "int sq(int x) { return x * x; }\n"
                         "addto(str d, str t) { strcat(d, t); }\n"
                         "main() {\n"
                         "  int i; str buf[40];\n"
                         "  for (i = 1; i <= 4; i++) total = total + sq(i);   // 30\n"
                         "  printn(total); prints(\"\");\n"
                         "  buf = \"Tel\"; addto(buf, \"ix\");\n"
                         "  prints(buf);\n"
                         "  i = 0; while (1) { if (++i >= 5) break; }\n"
                         "  printn(i);\n"
                         "  do { i -= 2; } while (i > 0);\n"
                         "  printn(i);\n"
                         "  if (strcmpi(buf, \"TELIX\") == 0 && !(1 > 2)) prints(\"same\"); else prints(\"different\");\n"
                         "  str up[10] = \"abc\"; strupper(up); prints(up);\n"
                         "  str part[10]; substr(\"Hello world\", 6, 5, part); prints(part);\n"
                         "  printn(strposi(\"Hello World\", \"WORLD\", 0)); printn(strlen(\"four\"));\n"
                         "  str n[8]; itos(42, n); printn(stoi(n) + 1);\n"
                         "  printn(17 % 5); printn(-3 + 10 / 2);\n"
                         "}\n",
                         err);
        CHECK(ok);
        CHECK(err.empty());
        CHECK(s.error.empty());
        if (h.shown != "30\r\nTelix\r\n5-1same\r\nABC\r\nworld\r\n644322") std::printf("[%s]\n", h.shown.c_str());
        CHECK(h.shown == "30\r\nTelix\r\n5-1same\r\nABC\r\nworld\r\n644322");
        CHECK(!s.running());
        CHECK(s.status == "Finished");
    }
    // compile errors carry the line
    {
        Host h;
        Salt s(h);
        std::string err;
        CHECK(!s.load("main() {\n int x = ;\n}\n", "BAD.SLT", err));
        CHECK(err.find("line 2") != std::string::npos);
        CHECK(!s.load("foo() { }\n", "NOMAIN.SLT", err));
        CHECK(err.find("main") != std::string::npos);
        CHECK(!s.load("main() { str s = \"x; }\n", "Q.SLT", err));
    }
    // run-time errors stop the script with a message
    {
        Host h;
        Salt s(h);
        std::string err;
        runAll(s, h, "main() {\n int a = 1;\n a = a / 0;\n}\n", err);
        CHECK(!s.running());
        CHECK(s.error.find("line 3") != std::string::npos);
        CHECK(s.error.find("division by zero") != std::string::npos);
        CHECK(h.msg == s.error);
        runAll(s, h, "main() { nosuch(1); }", err);
        CHECK(s.error.find("unknown function nosuch") != std::string::npos);
        runAll(s, h, "main() { int a; a = \"x\"; }", err);
        CHECK(s.error.find("is an int") != std::string::npos);
    }
    // ---- a log-in script: waitfor / cputs against what comes in from the line
    {
        Host h;
        h.connected = true;
        Salt s(h);
        std::string err;
        s.vars["_entry_name"] = "Rusty BBS";
        CHECK(s.load("str name[30] = \"CHRIS\";\n"
                     "main() {\n"
                     "  prints(_entry_name);\n"
                     "  if (!waitfor(\"first name\", 20)) { prints(\"no prompt\"); return; }\n"
                     "  cputs(name); cputs(\"^M\");\n"
                     "  if (waitfor(\"Password:\", 5)) cputs(\"secret^M\");\n"
                     "  else prints(\"timed out\");\n"
                     "}\n",
                     "LOGIN.SLT", err));
        s.start();
        CHECK(s.running());
        CHECK(s.status.find("first name") != std::string::npos);
        s.tick(1000);
        CHECK(h.sent.empty());
        const char* in = "Welcome!\r\nEnter your FIRST NAME: ";
        s.feed(in, strlen(in));
        s.tick(10);
        CHECK(h.sent == "CHRIS\r");
        CHECK(s.running());
        for (int i = 0; i < 60; ++i) s.tick(100);   // 6 seconds: past the 5 second timeout
        CHECK(!s.running());
        CHECK(h.shown == "Rusty BBS\r\ntimed out\r\n");
    }
    // ---- dial, send, receive wait for the result
    {
        Host h;
        Salt s(h);
        std::string err;
        CHECK(s.load("main() {\n"
                     "  if (dial(\"Rusty BBS\", 3, 0)) {\n"
                     "    if (receive('Z', \"\")) prints(\"got it\");\n"
                     "    send('X', \"UP.ZIP\");\n"
                     "    capture(\"SESSION.CAP\"); capture(\"*CLOSE*\");\n"
                     "    hangup();\n"
                     "  } else prints(\"no answer\");\n"
                     "}\n",
                     "CALL.SLT", err));
        s.start();
        CHECK(h.dialed == "Rusty BBS");
        s.tick(100);
        CHECK(s.running());
        h.dialState = 1;
        h.connected = true;
        s.tick(100);
        CHECK(h.xferProto == XP_ZMODEM && !h.xferUp);
        h.xferState = 1;
        s.tick(100);
        CHECK(h.shown == "got it\r\n");
        CHECK(h.xferUp && h.xferFile == "UP.ZIP" && h.xferProto == XP_XMODEM);
        h.xferState = -1;
        s.tick(100);
        CHECK(h.captureFile.empty() && !h.capOn);
        CHECK(h.hangups == 1);
        CHECK(!s.running());
    }
    // ---- delay, track, gets, keys
    {
        Host h;
        Salt s(h);
        std::string err;
        CHECK(s.load("main() {\n"
                     "  int t; str ans[20];\n"
                     "  t = track(\"NO CARRIER\", 0);\n"
                     "  delay(20);\n"
                     "  if (track_hit(0) == t) prints(\"dropped\");\n"
                     "  gets(ans, 5); prints(ans);\n"
                     "  printn(inkeyw());\n"
                     "}\n",
                     "T.SLT", err));
        s.start();
        s.tick(1000);
        CHECK(s.running());   // 2 seconds of delay
        s.feed("xx no carrier\r\n", 15);
        s.tick(1500);
        CHECK(h.shown == "dropped\r\n");
        CHECK(h.askAsked && s.waitingForAnswer());
        s.answer("hello there");
        s.tick(10);
        CHECK(h.shown == "dropped\r\nhello\r\n");
        CHECK(s.wantsKeys());
        s.key('q');
        s.tick(10);
        CHECK(h.shown == "dropped\r\nhello\r\n113");
        CHECK(!s.running());
    }
    // ---- stopping a script that waits, and a loop that never waits
    {
        Host h;
        Salt s(h);
        std::string err;
        CHECK(s.load("main() { waitfor(\"never\", 1000); prints(\"no\"); }", "W.SLT", err));
        s.start();
        s.tick(100);
        s.stop("Stopped by user");
        CHECK(!s.running());
        CHECK(s.status == "Stopped by user");
        CHECK(h.shown.empty());
        CHECK(s.load("main() { int i; while (1) { i++; } }", "L.SLT", err));
        s.start();   // comes back: the loop hands over now and then
        CHECK(s.running());
        s.stop();
        CHECK(!s.running());
        // a script whose host call stops it (hang-up ends the script)
        CHECK(s.load("main() { hangup(); delay(10); prints(\"after\"); }", "H.SLT", err));
        struct StopHost : Host {
            Salt* sp = nullptr;
            void scriptHangup() override { sp->stop("Disconnected"); }
        } sh;
        Salt s2(sh);
        sh.sp = &s2;
        CHECK(s2.load("main() { hangup(); delay(10); prints(\"after\"); }", "H.SLT", err));
        s2.start();
        s2.tick(100);
        CHECK(!s2.running());
        CHECK(sh.shown.empty());
        CHECK(s2.status == "Disconnected");
    }
    // ---- recursion and deep calls
    {
        Host h;
        Salt s(h);
        std::string err;
        runAll(s, h, "int fact(int n) { if (n <= 1) return 1; return n * fact(n - 1); }\n main() { printn(fact(10)); }", err);
        CHECK(h.shown == "3628800");
        runAll(s, h, "int f(int n) { return f(n + 1); }\n main() { f(0); }", err);
        CHECK(s.error.find("too many calls") != std::string::npos);
    }
    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
