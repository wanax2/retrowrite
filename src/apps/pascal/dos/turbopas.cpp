// turbopas.cpp - the Turbo Pascal 5.5 IDE (Borland, 1989): the edit window with its status
// line, the Watch window below it, the main menu across the top (File Edit Run Compile Options
// Debug Break/watch) and the function-key line at the bottom.
//
// Programs really compile and run (apps/pascal/core): Ctrl+F9 runs the program on the user
// screen (Alt+F5 looks at it later), a compile error puts the cursor on the error with
// "Error 85: ";" expected." above it, a runtime error does the same with the runtime error.
// The integrated debugger traces (F7) and steps (F8) with the execution bar on the current
// line, runs to the cursor (F4), stops at breakpoints (Ctrl+F8), shows watches (Ctrl+F7) in
// the Watch window as the program runs, evaluates expressions (Ctrl+F4) and lists the call
// stack (Ctrl+F3). Ctrl+Break stops a running program; Ctrl+F2 resets it.
//
// The program runs on its own thread; it pauses inside Host::step while the IDE shows where
// it is, and waits there for the next F7/F8/Ctrl+F9.
#include <windows.h>
#include <shlobj.h>
#include <cstdio>
#include <deque>
#include <set>
#include "look.h"
#include "pascal.h"

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

std::wstring tpDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\TurboPascal";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
void writeIfMissing(const std::wstring& p, const char* text) {
    if (fileExists(p)) return;
    FILE* f = _wfopen(p.c_str(), L"wb");
    if (!f) return;
    for (const char* c = text; *c; ++c) {
        if (*c == '\n') std::fputc('\r', f);
        std::fputc(*c, f);
    }
    std::fclose(f);
}
void makeSamples() {
    std::wstring d = tpDir() + L"\\";
    writeIfMissing(d + L"HELLO.PAS",
                   "program Hello;\n"
                   "{ The first program: Ctrl+F9 runs it, Alt+F5 shows its output }\n"
                   "var\n"
                   "  Name: string;\n"
                   "begin\n"
                   "  Write('What is your name? ');\n"
                   "  ReadLn(Name);\n"
                   "  WriteLn('Hello, ', Name, '!');\n"
                   "end.\n");
    writeIfMissing(d + L"PRIMES.PAS",
                   "program Primes;\n"
                   "{ The sieve of Eratosthenes }\n"
                   "const\n"
                   "  Max = 500;\n"
                   "var\n"
                   "  Sieve: array[2..Max] of Boolean;\n"
                   "  I, J, Count: Integer;\n"
                   "begin\n"
                   "  for I := 2 to Max do Sieve[I] := True;\n"
                   "  for I := 2 to Max do\n"
                   "    if Sieve[I] then\n"
                   "    begin\n"
                   "      J := I * I;\n"
                   "      while J <= Max do\n"
                   "      begin\n"
                   "        Sieve[J] := False;\n"
                   "        J := J + I;\n"
                   "      end;\n"
                   "    end;\n"
                   "  Count := 0;\n"
                   "  for I := 2 to Max do\n"
                   "    if Sieve[I] then\n"
                   "    begin\n"
                   "      Write(I:5);\n"
                   "      Inc(Count);\n"
                   "      if Count mod 15 = 0 then WriteLn;\n"
                   "    end;\n"
                   "  WriteLn;\n"
                   "  WriteLn(Count, ' primes below ', Max);\n"
                   "end.\n");
    writeIfMissing(d + L"HANOI.PAS",
                   "program Hanoi;\n"
                   "{ Recursion: trace it with F7 and watch N (Ctrl+F7) }\n"
                   "var\n"
                   "  Moves: Integer;\n"
                   "\n"
                   "procedure Move(N: Integer; From, Dest, Via: Char);\n"
                   "begin\n"
                   "  if N > 0 then\n"
                   "  begin\n"
                   "    Move(N - 1, From, Via, Dest);\n"
                   "    WriteLn('Move disk ', N, ' from ', From, ' to ', Dest);\n"
                   "    Inc(Moves);\n"
                   "    Move(N - 1, Via, Dest, From);\n"
                   "  end;\n"
                   "end;\n"
                   "\n"
                   "begin\n"
                   "  Moves := 0;\n"
                   "  Move(4, 'A', 'C', 'B');\n"
                   "  WriteLn(Moves, ' moves');\n"
                   "end.\n");
    writeIfMissing(d + L"GUESS.PAS",
                   "program Guess;\n"
                   "{ Random numbers and ReadLn }\n"
                   "var\n"
                   "  Secret, Try, Tries: Integer;\n"
                   "begin\n"
                   "  Randomize;\n"
                   "  Secret := Random(100) + 1;\n"
                   "  Tries := 0;\n"
                   "  WriteLn('I am thinking of a number from 1 to 100.');\n"
                   "  repeat\n"
                   "    Write('Your guess: ');\n"
                   "    ReadLn(Try);\n"
                   "    Inc(Tries);\n"
                   "    if Try < Secret then WriteLn('Higher...')\n"
                   "    else if Try > Secret then WriteLn('Lower...');\n"
                   "  until Try = Secret;\n"
                   "  WriteLn('Got it in ', Tries, ' tries!');\n"
                   "end.\n");
    writeIfMissing(d + L"SORT.PAS",
                   "program Sort;\n"
                   "{ A bubble sort of records }\n"
                   "type\n"
                   "  Person = record\n"
                   "    Name: string[20];\n"
                   "    Age: Integer;\n"
                   "  end;\n"
                   "var\n"
                   "  People: array[1..5] of Person;\n"
                   "  I, J: Integer;\n"
                   "  T: Person;\n"
                   "\n"
                   "procedure Add(I: Integer; N: string; A: Integer);\n"
                   "begin\n"
                   "  People[I].Name := N;\n"
                   "  People[I].Age := A;\n"
                   "end;\n"
                   "\n"
                   "begin\n"
                   "  Add(1, 'Philippe', 41); Add(2, 'Anders', 29); Add(3, 'Niklaus', 55);\n"
                   "  Add(4, 'Zack', 35); Add(5, 'Gene', 33);\n"
                   "  for I := 1 to 4 do\n"
                   "    for J := 1 to 5 - I do\n"
                   "      if People[J].Age > People[J + 1].Age then\n"
                   "      begin\n"
                   "        T := People[J]; People[J] := People[J + 1]; People[J + 1] := T;\n"
                   "      end;\n"
                   "  for I := 1 to 5 do\n"
                   "    with People[I] do WriteLn(Name:12, Age:4);\n"
                   "end.\n");
    writeIfMissing(d + L"COLORS.PAS",
                   "program Colors;\n"
                   "{ The Crt unit: colours, GotoXY, KeyPressed }\n"
                   "uses Crt;\n"
                   "var\n"
                   "  C, I: Integer;\n"
                   "begin\n"
                   "  ClrScr;\n"
                   "  for C := 1 to 15 do\n"
                   "  begin\n"
                   "    TextColor(C);\n"
                   "    GotoXY(C * 4, C + 2);\n"
                   "    Write('Turbo');\n"
                   "  end;\n"
                   "  TextColor(LightGray);\n"
                   "  GotoXY(1, 20);\n"
                   "  Write('Press a key...');\n"
                   "  I := 0;\n"
                   "  repeat\n"
                   "    Inc(I);\n"
                   "    TextColor(I mod 15 + 1);\n"
                   "    GotoXY(30, 20); Write('*** ', I, ' ***');\n"
                   "    Delay(100);\n"
                   "  until KeyPressed;\n"
                   "end.\n");
}

// ================================================================ the running program
struct UCell {
    char32_t ch = U' ';
    uint8_t at = AT(LIGHTGRAY, BLACK);
};
class Runner : public pas::Host {
public:
    static const int UW = 80, UH = 25;
    CRITICAL_SECTION cs;
    HANDLE hResume = nullptr, hInput = nullptr, hThread = nullptr;
    HWND wnd = nullptr;
    pas::Program* prog = nullptr;
    // the user screen
    UCell scr[UH][UW];
    int cx = 0, cy = 0;
    uint8_t attr = AT(LIGHTGRAY, BLACK);
    // state shared with the IDE
    volatile LONG stop = 0;
    bool running = false, finished = false, paused = false;
    bool ok = true;
    pas::Error err;
    int pauseLine = 0, pauseDepth = 0, pauseCount = 0;
    enum Mode { M_RUN, M_INTO, M_OVER, M_TO };
    int mode = M_RUN, stepDepth = 0, toLine = 0;
    std::set<int> breaks;
    int lastBreakLine = -1;
    // input
    bool needLine = false, needKey = false;
    std::deque<std::string> lines;
    std::deque<int> keys;
    std::u32string editing;   // the line being typed (echoed on the user screen)
    int editX = 0, editY = 0;

    Runner() {
        InitializeCriticalSection(&cs);
        hResume = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        hInput = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        clear();
    }
    ~Runner() {
        reset();
        CloseHandle(hResume);
        CloseHandle(hInput);
        DeleteCriticalSection(&cs);
    }
    void clear() {
        for (auto& r : scr)
            for (auto& c : r) c = UCell{};
        cx = cy = 0;
    }
    void lock() { EnterCriticalSection(&cs); }
    void unlock() { LeaveCriticalSection(&cs); }
    void wake() {
        if (wnd) InvalidateRect(wnd, nullptr, FALSE);
    }
    bool active() const { return hThread != nullptr; }

    void start(pas::Program* p, int m, int depth, int line) {
        prog = p;
        mode = m;
        stepDepth = depth;
        toLine = line;
        stop = 0;
        running = true;
        finished = false;
        paused = false;
        ok = true;
        needLine = needKey = false;
        lines.clear();
        keys.clear();
        editing.clear();
        lastBreakLine = -1;
        attr = AT(LIGHTGRAY, BLACK);
        DWORD id;
        hThread = CreateThread(nullptr, 256 * 1024 * 1024, thunk, this, STACK_SIZE_PARAM_IS_A_RESERVATION, &id);
    }
    static DWORD WINAPI thunk(LPVOID p) {
        Runner* r = (Runner*)p;
        pas::Error e;
        bool ok = r->prog->run(*r, e);
        r->lock();
        r->ok = ok;
        r->err = e;
        r->running = false;
        r->finished = true;
        r->paused = false;
        r->unlock();
        r->wake();
        return 0;
    }
    // continue a paused program
    void resume(int m, int line = 0) {
        lock();
        mode = m;
        stepDepth = pauseDepth;
        toLine = line;
        paused = false;
        lastBreakLine = pauseLine;
        unlock();
        SetEvent(hResume);
    }
    // Ctrl+F2: stop and forget the program
    void reset() {
        if (!hThread) return;
        InterlockedExchange(&stop, 1);
        SetEvent(hResume);
        SetEvent(hInput);
        WaitForSingleObject(hThread, 5000);
        CloseHandle(hThread);
        hThread = nullptr;
        running = paused = false;
    }
    // after the thread finished
    void join() {
        if (!hThread) return;
        WaitForSingleObject(hThread, 2000);
        CloseHandle(hThread);
        hThread = nullptr;
    }

    // ---------------------------------------------------------------- the Host
    void scroll() {
        for (int y = 1; y < UH; ++y)
            for (int x = 0; x < UW; ++x) scr[y - 1][x] = scr[y][x];
        for (int x = 0; x < UW; ++x) scr[UH - 1][x] = UCell{U' ', attr};
        --cy;
    }
    void putc32(char32_t c) {
        if (c == U'\n') {
            cx = 0;
            if (++cy >= UH) scroll();
            return;
        }
        if (c == U'\r') {
            cx = 0;
            return;
        }
        if (c == 7) return;
        if (c == 8) {
            if (cx > 0) --cx;
            return;
        }
        if (cx >= UW) {
            cx = 0;
            if (++cy >= UH) scroll();
        }
        scr[cy][cx] = UCell{c, attr};
        ++cx;
    }
    void write(const std::string& t) override {
        bool valid = false;
        std::u32string u = fromUtf8(t, &valid);
        if (!valid) {
            u.clear();
            for (unsigned char c : t) u += (char32_t)c;
        }
        lock();
        for (char32_t c : u) putc32(c);
        unlock();
        wake();
    }
    bool readLine(std::string& line) override {
        lock();
        needLine = true;
        editing.clear();
        editX = cx;
        editY = cy;
        unlock();
        wake();
        for (;;) {
            if (stop) return false;
            lock();
            if (!lines.empty()) {
                line = lines.front();
                lines.pop_front();
                needLine = false;
                unlock();
                return true;
            }
            unlock();
            WaitForSingleObject(hInput, 100);
        }
    }
    int readKey() override {
        lock();
        needKey = true;
        unlock();
        wake();
        for (;;) {
            if (stop) return -1;
            lock();
            if (!keys.empty()) {
                int k = keys.front();
                keys.pop_front();
                needKey = false;
                unlock();
                return k;
            }
            unlock();
            WaitForSingleObject(hInput, 100);
        }
    }
    bool keyPressed() override {
        lock();
        bool k = !keys.empty();
        unlock();
        return k;
    }
    void clrScr() override {
        lock();
        for (auto& r : scr)
            for (auto& c : r) c = UCell{U' ', attr};
        cx = cy = 0;
        unlock();
        wake();
    }
    void gotoXY(int x, int y) override {
        lock();
        if (x >= 1 && x <= UW && y >= 1 && y <= UH) {
            cx = x - 1;
            cy = y - 1;
        }
        unlock();
    }
    int whereX() override { return cx + 1; }
    int whereY() override { return cy + 1; }
    void textColor(int c) override {
        lock();
        attr = (uint8_t)((attr & 0xF0) | (c & 15));
        unlock();
    }
    void textBackground(int c) override {
        lock();
        attr = (uint8_t)((attr & 0x0F) | ((c & 7) << 4));
        unlock();
    }
    void delay(int ms) override {
        wake();
        for (int t = 0; t < ms && !stop; t += 20) Sleep(std::min(20, ms - t));
    }
    bool stopRequested() override { return stop != 0; }
    void step(int line, int depth) override {
        lock();
        bool hit = false;
        if (breaks.count(line) && line != lastBreakLine) hit = true;
        if (line != lastBreakLine) lastBreakLine = -1;
        if (mode == M_INTO) hit = true;
        else if (mode == M_OVER && depth <= stepDepth) hit = true;
        else if (mode == M_TO && line == toLine) hit = true;
        if (!hit) {
            unlock();
            return;
        }
        paused = true;
        ++pauseCount;
        pauseLine = line;
        pauseDepth = depth;
        unlock();
        wake();
        while (!stop) {
            if (WaitForSingleObject(hResume, 200) == WAIT_OBJECT_0) break;
        }
    }
};

struct State {
    bool init = false;
    std::vector<std::u32string> watches;
    bool pauseAfterRun = true;
    bool rangeCheck = true;
};
State& ST() {
    static State s;
    return s;
}

// ================================================================ the look
class TurboPascalTheme : public LookBase {
public:
    explicit TurboPascalTheme(App& a) : LookBase(a), S(ST()) {
        if (!S.init) {
            S.init = true;
            makeSamples();
        }
        run.wnd = (HWND)A.hwnd;
    }
    ~TurboPascalTheme() override { run.reset(); }
    const wchar_t* name() const override { return L"Turbo Pascal"; }
    bool idle() const override { return pr.type == Prompt::NONE && menu < 0 && !run.active() && box.empty(); }
    bool requestClose() override {
        run.reset();
        exitCheck();
        return false;
    }

private:
    State& S;
    Runner run;
    pas::Program prog;
    bool compiled = false;          // prog holds the current text
    std::u32string compiledText;
    int menu = -1, menuSel = 0;     // the open pull-down (-1: none); -2 the bar itself
    bool watchFocus = false, zoom = false;
    int watchSel = 0;
    int prefix = 0;                 // Ctrl+K / Ctrl+Q
    bool userScreen = false;        // Alt+F5 / while running
    bool waitAfterRun = false;      // the finished program's screen until a key
    std::vector<std::string> box;   // a message box (Compile, Get info, Call stack ...)
    std::string boxTitle;
    std::u32string statusErr;       // an error shown in the edit window's status line
    std::wstring lastFind;
    bool helpOn = false;
    int shownPause = -1;

    const uint8_t cBar = AT(BLACK, LIGHTGRAY), cBarHot = AT(RED, LIGHTGRAY), cBarSel = AT(WHITE, BLACK), cEdit = AT(YELLOW, BLUE),
                  cFrame = AT(WHITE, BLUE), cStat = AT(BLACK, CYAN), cWatch = AT(WHITE, BLUE), cExec = AT(BLACK, CYAN),
                  cBreak = AT(WHITE, RED), cSel = AT(BLUE, LIGHTGRAY), cErr = AT(WHITE, RED), cBox = AT(BLACK, LIGHTGRAY);

    // ============================================================ helpers
    Editor& ed() { return A.ed(); }
    std::u32string sourceText() {
        Editor& e = ed();
        return e.doc->text(Pos{}, e.doc->end());
    }
    std::string fileName() {
        if (ed().doc->path.empty()) return "NONAME.PAS";
        std::string n = wToUtf8(fileNameOf(ed().doc->path));
        for (auto& c : n) c = (char)toupper((unsigned char)c);
        return n;
    }
    void gotoLine(int line, int col = 1) {
        Editor& e = ed();
        int p = std::clamp(line - 1, 0, (int)e.doc->paras.size() - 1);
        int o = std::clamp(col - 1, 0, (int)e.doc->paras[p].t.size());
        e.moveTo(Pos{p, o}, false);
    }
    bool compile(bool showBox) {
        std::u32string t = sourceText();
        if (compiled && t == compiledText && !showBox) return true;
        pas::Error e;
        statusErr.clear();
        bool ok = prog.compile(S8(t), e);
        compiled = ok;
        compiledText = t;
        if (!ok) {
            gotoLine(e.line, e.col);
            statusErr = U8(e.msg);
            A.beep();
            return false;
        }
        if (showBox) {
            boxTitle = "Compile";
            box = {"Main file: " + fileName(), "Compiling: " + fileName(), "", "Destination: Memory",
                   "Lines compiled: " + std::to_string(prog.lines()), "", "Success : Press any key"};
        }
        return true;
    }
    // start or continue the program
    void go(int mode, int line = 0) {
        menu = -1;
        if (run.active() && run.paused) {
            run.resume(mode, line);
            if (mode == Runner::M_RUN || mode == Runner::M_TO) userScreen = true;
            return;
        }
        if (run.active()) return;
        if (!compile(false)) return;
        run.lock();
        run.clear();
        run.unlock();
        waitAfterRun = false;
        run.start(&prog, mode, 0, line);
        userScreen = mode == Runner::M_RUN || mode == Runner::M_TO;
    }
    void resetProgram() {
        if (!run.active()) {
            say(U("Program not running"));
            return;
        }
        run.reset();
        userScreen = false;
        say(U("Program reset"));
    }
    // the program finished (or stopped with an error)
    void checkFinished() {
        if (!run.active()) return;
        run.lock();
        bool fin = run.finished;
        bool ok = run.ok;
        pas::Error e = run.err;
        run.unlock();
        if (!fin) return;
        run.join();
        if (ok) {
            if (S.pauseAfterRun) {
                waitAfterRun = true;
                userScreen = true;
            } else userScreen = false;
            return;
        }
        userScreen = false;
        if (e.code == 0) {
            say(U("Program stopped (Ctrl+Break)"));
            return;
        }
        if (e.code == -1) {
            say(U8(e.msg));
            return;
        }
        gotoLine(e.line);
        statusErr = U8(e.msg);
        A.beep();
    }

    // ============================================================ menus
    struct MItem {
        std::string label, key;
        std::function<void()> act;
    };
    std::vector<std::pair<std::string, std::vector<MItem>>> menus() {
        return {
            {"File", {{"Load", "F3", [this] { loadAsk(); }},
                      {"Pick", "Alt-F3", [this] { pickRecent(); }},
                      {"New", "", [this] { A.newDoc(); newFile(); }},
                      {"Save", "F2", [this] { saveFile(); }},
                      {"Write to", "", [this] { writeTo(); }},
                      {"Directory", "", [this] { directory(); }},
                      {"Change dir", "", [this] { changeDir(); }},
                      {"OS shell", "", [this] { A.runCommand(L""); }},
                      {"Quit", "Alt-X", [this] { run.reset(); exitCheck(); }}}},
            {"Edit", {}},
            {"Run", {{"Run", "Ctrl-F9", [this] { go(Runner::M_RUN); }},
                     {"Program reset", "Ctrl-F2", [this] { resetProgram(); }},
                     {"Go to cursor", "F4", [this] { go(Runner::M_TO, ed().cur.p + 1); }},
                     {"Trace into", "F7", [this] { go(Runner::M_INTO); }},
                     {"Step over", "F8", [this] { go(Runner::M_OVER); }},
                     {"User screen", "Alt-F5", [this] { userScreen = true; }}}},
            {"Compile", {{"Compile", "Alt-F9", [this] { compile(true); }},
                         {"Make", "F9", [this] { compile(true); }},
                         {"Build", "", [this] { compiled = false; compile(true); }},
                         {"Destination  Memory", "", [this] { say(U("Destination: Memory (the program runs inside the IDE)")); }},
                         {"Find error", "", [this] { if (!statusErr.empty()) say(statusErr); else say(U("No error")); }},
                         {"Get info", "", [this] { getInfo(); }}}},
            {"Options", {{std::string("Range checking   ") + (S.rangeCheck ? "On" : "Off"), "", [this] { S.rangeCheck = !S.rangeCheck; }},
                         {std::string("Pause after run  ") + (S.pauseAfterRun ? "On" : "Off"), "", [this] { S.pauseAfterRun = !S.pauseAfterRun; }},
                         {"Directories", "", [this] { say(U("Programs: ") + fromW(tpDir())); }}}},
            {"Debug", {{"Evaluate", "Ctrl-F4", [this] { evaluate(); }},
                       {"Call stack", "Ctrl-F3", [this] { callStack(); }},
                       {"Find procedure", "", [this] { findProc(); }},
                       {"Integrated debugging  On", "", [this] {}},
                       {"Refresh display", "", [this] {}}}},
            {"Break/watch", {{"Add watch", "Ctrl-F7", [this] { addWatch(); }},
                             {"Delete watch", "", [this] { if (!S.watches.empty()) S.watches.erase(S.watches.begin() + std::min(watchSel, (int)S.watches.size() - 1)); }},
                             {"Edit watch", "", [this] { editWatch(); }},
                             {"Remove all watches", "", [this] { S.watches.clear(); }},
                             {"Toggle breakpoint", "Ctrl-F8", [this] { toggleBreak(); }},
                             {"Clear all breakpoints", "", [this] { run.lock(); run.breaks.clear(); run.unlock(); }},
                             {"View next breakpoint", "", [this] { nextBreak(); }}}},
        };
    }
    int menuX(int i) {
        static const int xs[] = {2, 9, 16, 22, 32, 42, 50};
        return xs[i];
    }
    void drawMenuBar(Screen& s) {
        auto m = menus();
        s.fill(0, 0, W, 1, U' ', cBar);
        for (int i = 0; i < (int)m.size(); ++i) {
            bool on = menu == i || (menu == -2 && menuSel == i);
            int x = menuX(i);
            s.text(x - 1, 0, U8(" " + m[i].first + " "), on ? cBarSel : cBar);
            if (!on) s.put(x, 0, (char32_t)m[i].first[0], cBarHot);
        }
        if (menu < 0 || m[menu].second.empty()) return;
        auto& items = m[menu].second;
        int w = 0;
        for (auto& it : items) w = std::max(w, (int)(it.label.size() + it.key.size()) + 6);
        int x = std::min(menuX(menu) - 1, W - w - 1), h = (int)items.size() + 2;
        s.fill(x, 1, w, h, U' ', cBar);
        s.box(x, 1, w, h, cBar, true);
        s.shadow(x, 1, w, h);
        for (int i = 0; i < (int)items.size(); ++i) {
            uint8_t at = i == menuSel ? cBarSel : cBar;
            s.fill(x + 1, 2 + i, w - 2, 1, U' ', at);
            s.text(x + 2, 2 + i, U8(items[i].label), at);
            if (i != menuSel) s.put(x + 2, 2 + i, (char32_t)items[i].label[0], cBarHot);
            s.text(x + w - 2 - (int)items[i].key.size(), 2 + i, U8(items[i].key), at);
        }
    }
    bool menuKey(const Key& k) {
        if (menu == -1) return false;
        auto m = menus();
        int n = (int)m.size();
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            menu = menu >= 0 ? -2 : -1;
            if (menu == -2) return true;
            return true;
        }
        if (menu == -2) {
            switch (k.vk) {
                case VK_LEFT: menuSel = (menuSel + n - 1) % n; return true;
                case VK_RIGHT: menuSel = (menuSel + 1) % n; return true;
                case VK_RETURN:
                case VK_DOWN:
                    eatChar = true;
                    openMenu(menuSel);
                    return true;
            }
            return true;
        }
        int ni = (int)m[menu].second.size();
        switch (k.vk) {
            case VK_LEFT: openMenu((menu + n - 1) % n); return true;
            case VK_RIGHT: openMenu((menu + 1) % n); return true;
            case VK_UP: menuSel = (menuSel + ni - 1) % ni; return true;
            case VK_DOWN: menuSel = (menuSel + 1) % ni; return true;
            case VK_RETURN: {
                eatChar = true;
                auto f = m[menu].second[menuSel].act;
                menu = -1;
                if (f) f();
                return true;
            }
        }
        return true;
    }
    bool menuChar(char32_t c) {
        if (menu == -1) return false;
        auto m = menus();
        c = upc(c);
        if (menu == -2) {
            for (int i = 0; i < (int)m.size(); ++i)
                if ((char32_t)m[i].first[0] == c) openMenu(i);
            return true;
        }
        auto& items = m[menu].second;
        for (int i = 0; i < (int)items.size(); ++i)
            if (upc((char32_t)items[i].label[0]) == c) {
                auto f = items[i].act;
                menu = -1;
                if (f) f();
                return true;
            }
        return true;
    }
    void openMenu(int i) {
        if (i == 1) {
            // Edit: back into the editor
            menu = -1;
            watchFocus = false;
            return;
        }
        menu = i;
        menuSel = 0;
    }

    // ============================================================ commands
    void loadAsk() {
        ask(U("Load File Name: "), U8(wToUtf8(tpDir()) + "\\*.PAS"), [this](const std::u32string& v) {
            std::wstring p = A.fullPath(toW(v));
            if (p.find_first_of(L"*?") != std::wstring::npos) {
                pickFiles(p);
                return;
            }
            if (extOf(p).empty()) p += L".PAS";
            std::wstring err;
            if (!A.open(p, 0, err)) error(err);
            newFile();
        });
    }
    std::vector<std::wstring> pickList;
    int pickSel = 0;
    std::string pickTitle;
    void pickFiles(const std::wstring& pattern) {
        pickList.clear();
        std::wstring dir = pattern.substr(0, pattern.find_last_of(L"\\/") + 1);
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) pickList.push_back(dir + fd.cFileName);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        std::sort(pickList.begin(), pickList.end());
        if (pickList.empty()) {
            error("No files match");
            return;
        }
        pickSel = 0;
        pickTitle = wToUtf8(pattern);
    }
    void pickRecent() {
        pickList = A.set.recent;
        if (pickList.size() > 8) pickList.resize(8);
        if (pickList.empty()) {
            error("Pick list is empty");
            return;
        }
        pickSel = 0;
        pickTitle = "Pick";
    }
    // another file in the edit window: its own breakpoints
    void newFile() {
        compiled = false;
        statusErr.clear();
        run.lock();
        run.breaks.clear();
        run.unlock();
    }
    void saveFile() {
        if (ed().doc->path.empty()) {
            writeTo();
            return;
        }
        std::wstring err;
        if (!A.save(ed(), ed().doc->path, err, FMT_TXT)) error(err);
        else say(U("Saving ") + U8(fileName()));
    }
    void writeTo() {
        ask(U("New Name: "), U8(wToUtf8(tpDir()) + "\\" + (ed().doc->path.empty() ? std::string("NONAME.PAS") : fileName())),
            [this](const std::u32string& v) {
                std::wstring p = A.fullPath(toW(v));
                if (extOf(p).empty()) p += L".PAS";
                std::wstring err;
                if (!A.save(ed(), p, err, FMT_TXT)) error(err);
            });
    }
    void directory() { pickFiles(tpDir() + L"\\*.*"); }
    void changeDir() {
        ask(U("New Directory: "), fromW(A.cwd()), [this](const std::u32string& v) {
            if (!SetCurrentDirectoryW(A.fullPath(toW(v)).c_str())) error("Invalid directory");
        });
    }
    void getInfo() {
        compile(false);
        boxTitle = "Information";
        box = {"Primary file:   " + fileName(), "Current file:   " + fileName(), "",
               "Lines compiled: " + std::to_string(compiled ? prog.lines() : 0),
               "Program:        " + (compiled ? prog.programName() : std::string("(not compiled)")),
               "Status:         " + std::string(run.active() ? (run.paused ? "Paused" : "Running") : "Not running"),
               std::string("Breakpoints:    ") + std::to_string(run.breaks.size()), "", "Press any key"};
    }
    void evaluate() {
        if (!run.active() || !run.paused) {
            error("Evaluate works while the program is paused (F7 / F8 / breakpoint)");
            return;
        }
        Pos a, b;
        std::u32string def;
        if (ed().wordAt(a, b)) def = ed().doc->text(a, b);
        ask(U("Evaluate: "), def, [this](const std::u32string& v) {
            if (v.empty()) return;
            std::string r = prog.evaluate(S8(v));
            say(v + U(" = ") + U8(r));
        });
    }
    void callStack() {
        if (!run.active() || !run.paused) {
            error("Call stack works while the program is paused");
            return;
        }
        std::string cs = prog.callStack();
        boxTitle = "Call Stack";
        box.clear();
        std::vector<std::string> parts;
        size_t i = 0;
        while (i < cs.size()) {
            size_t j = cs.find(" / ", i);
            parts.push_back(cs.substr(i, j == std::string::npos ? std::string::npos : j - i));
            i = j == std::string::npos ? cs.size() : j + 3;
        }
        for (int k = (int)parts.size() - 1; k >= 0; --k) box.push_back(parts[k]);
        box.push_back("");
        box.push_back("Press any key");
    }
    void findProc() {
        ask(U("Find procedure: "), U"", [this](const std::u32string& v) {
            std::string want = S8(v);
            for (auto& c : want) c = (char)toupper((unsigned char)c);
            Editor& e = ed();
            for (int p = 0; p < (int)e.doc->paras.size(); ++p) {
                std::u32string t;
                for (auto& ch : e.doc->paras[p].t) t += ch.c;
                std::string u = S8(t);
                for (auto& c : u) c = (char)toupper((unsigned char)c);
                for (const char* kw : {"PROCEDURE ", "FUNCTION "}) {
                    size_t at = u.find(std::string(kw) + want);
                    if (at != std::string::npos) {
                        size_t end = at + std::strlen(kw) + want.size();
                        if (end >= u.size() || !std::isalnum((unsigned char)u[end])) {
                            gotoLine(p + 1, (int)at + 1);
                            return;
                        }
                    }
                }
            }
            error("Unknown procedure");
        });
    }
    void addWatch() {
        Pos a, b;
        std::u32string def;
        if (ed().wordAt(a, b)) def = ed().doc->text(a, b);
        ask(U("Add Watch: "), def, [this](const std::u32string& v) {
            if (!v.empty()) S.watches.push_back(v);
        });
    }
    void editWatch() {
        if (S.watches.empty()) return;
        int i = std::min(watchSel, (int)S.watches.size() - 1);
        ask(U("Edit Watch: "), S.watches[i], [this, i](const std::u32string& v) {
            if (i < (int)S.watches.size()) S.watches[i] = v;
        });
    }
    void toggleBreak() {
        int line = ed().cur.p + 1;
        run.lock();
        if (run.breaks.count(line)) run.breaks.erase(line);
        else run.breaks.insert(line);
        run.unlock();
    }
    void nextBreak() {
        run.lock();
        std::set<int> b = run.breaks;
        run.unlock();
        if (b.empty()) {
            error("No breakpoints");
            return;
        }
        int cur = ed().cur.p + 1;
        auto it = b.upper_bound(cur);
        gotoLine(it == b.end() ? *b.begin() : *it);
    }

    // ============================================================ drawing
public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        checkFinished();
        s.curOn = false;
        bool running = run.active() && !run.paused;
        if (userScreen || (running && !run.paused)) {
            drawUser(s);
            if (pr.type != Prompt::NONE) drawPromptBox(s);
            return;
        }
        s.clear(cEdit);
        drawMenuBar(s);
        int watchH = zoom ? 0 : std::max(3, std::min(8, H / 5));
        int ey0 = 1, ey1 = H - 2 - watchH;   // edit frame rows
        drawEdit(s, ey0, ey1);
        if (!zoom) drawWatch(s, ey1 + 1, H - 2);
        drawKeys(s);
        if (!pickList.empty()) drawPick(s);
        if (!box.empty()) drawBox(s);
        if (helpOn) drawHelp(s);
        if (pr.type != Prompt::NONE) drawPromptBox(s);
        if (menu >= 0 || menu == -2) s.curOn = false;
        // re-draw the menu last so pull-downs sit on top
        if (menu >= 0) drawMenuBar(s);
    }

private:
    void drawUser(Screen& s) {
        s.clear(AT(LIGHTGRAY, BLACK));
        run.lock();
        int ox = 0, oy = 0;
        for (int y = 0; y < Runner::UH && y + oy < H; ++y)
            for (int x = 0; x < Runner::UW && x + ox < W; ++x) s.put(ox + x, oy + y, run.scr[y][x].ch, run.scr[y][x].at);
        if (run.needLine && run.active() && !run.paused) {
            // the line being typed
            int x = run.editX, y = run.editY;
            for (char32_t c : run.editing) {
                if (x >= Runner::UW) break;
                s.put(x++, y, c, run.attr);
            }
            s.curX = std::min(x, W - 1);
            s.curY = y;
            s.curOn = true;
            s.curBlock = false;
        } else if (run.active() && !run.paused) {
            s.curX = std::min(run.cx, W - 1);
            s.curY = std::min(run.cy, H - 1);
            s.curOn = true;
            s.curBlock = false;
        }
        run.unlock();
    }
    void drawEdit(Screen& s, int y0, int y1) {
        Editor& e = ed();
        setLayout(e, false, 0, 8, 0, false);
        e.autoIndent = true;
        // the frame: title "Edit" centred
        s.box(0, y0, W, y1 - y0 + 1, cFrame, !watchFocus);
        s.text((W - 6) / 2, y0, U" Edit ", watchFocus ? cFrame : AT(BLACK, LIGHTGRAY));
        // the status line inside
        int sy = y0 + 1;
        s.fill(1, sy, W - 2, 1, U' ', cStat);
        if (!statusErr.empty()) {
            s.fill(1, sy, W - 2, 1, U' ', cErr);
            s.text(2, sy, statusErr, cErr, W - 4);
        } else {
            char b[96];
            std::snprintf(b, sizeof b, "     Line %-5d Col %-4d %s %s   Tab Fill Unindent %s ", e.cur.p + 1, e.lay.colOf(*e.doc, e.cur) + 1,
                          e.overwrite ? "Overwrite" : "Insert   ", e.autoIndent ? "Indent" : "      ", e.doc->dirty ? "*" : " ");
            std::string st = b;
            std::string path = e.doc->path.empty() ? "NONAME.PAS" : wToUtf8(e.doc->path);
            for (auto& c : path) c = (char)toupper((unsigned char)c);
            int room = W - 3 - (int)st.size();
            if ((int)path.size() > room) path = "..." + path.substr(path.size() - std::max(0, room - 3));
            s.text(1, sy, U8(st + path), cStat, W - 2);
        }
        TextStyle st;
        st.text = cEdit;
        st.bold = cEdit;
        st.under = cEdit;
        st.ital = cEdit;
        st.boldUnder = cEdit;
        st.sel = AT(BLUE, LIGHTGRAY);
        st.realUnder = false;
        st.hardPage = 0;
        st.tabGlyph = U' ';
        int tx = 1, ty = sy + 1, tw = W - 2, th = y1 - ty;
        run.lock();
        std::set<int> breaks = run.breaks;
        int execLine = run.active() && run.paused ? run.pauseLine : 0;
        int pauseId = run.active() && run.paused ? run.pauseCount : -1;
        run.unlock();
        if (pauseId >= 0 && pauseId != shownPause) {
            // a new stop: the cursor goes to the execution bar
            shownPause = pauseId;
            gotoLine(execLine);
        }
        bool cursor = !watchFocus && menu == -1 && pr.type == Prompt::NONE && box.empty() && pickList.empty() && !helpOn;
        drawText(s, e, tx, ty, tw, th, st, cursor, [&](int row, int li) {
            if (li < 0) return;
            int para = e.lay.lines[li].p + 1;
            uint8_t at = 0;
            if (breaks.count(para)) at = cBreak;
            if (para == execLine) at = cExec;
            if (at)
                for (int x = tx; x < tx + tw; ++x) s.attr(x, ty + row, at);
        });
    }
    void drawWatch(Screen& s, int y0, int y1) {
        s.box(0, y0, W, y1 - y0 + 1, cFrame, watchFocus);
        s.text((W - 7) / 2, y0, U" Watch ", watchFocus ? AT(BLACK, LIGHTGRAY) : cFrame);
        bool paused = run.active() && run.paused;
        for (int i = 0; i < (int)S.watches.size() && y0 + 1 + i < y1; ++i) {
            std::u32string val = paused ? U8(prog.evaluate(S8(S.watches[i]))) : U("Unknown identifier");
            std::u32string line = U" • " + S.watches[i] + U(": ") + val;
            bool on = watchFocus && i == watchSel;
            s.text(1, y0 + 1 + i, line, on ? cSel : cWatch, W - 2);
        }
    }
    void drawKeys(Screen& s) {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cBar);
        struct K { const char* k; const char* t; };
        static const K edit[] = {{"F1", "-Help  "}, {"F5", "-Zoom  "}, {"F6", "-Switch  "}, {"F7", "-Trace  "},
                                 {"F8", "-Step  "}, {"F9", "-Make  "}, {"F10", "-Menu"}};
        static const K watch[] = {{"F1", "-Help  "}, {"Ins", "-Add  "}, {"Del", "-Delete  "}, {"Enter", "-Edit  "},
                                  {"F6", "-Switch  "}, {"F10", "-Menu"}};
        int x = 1;
        const K* ks = watchFocus ? watch : edit;
        int n = watchFocus ? 6 : 7;
        for (int i = 0; i < n; ++i) {
            x += s.text(x, y, ks[i].k, cBarHot);
            x += s.text(x, y, ks[i].t, cBar);
        }
        if (!msg.empty()) {
            s.fill(0, y, W, 1, U' ', cBar);
            s.text(1, y, fitMsg(msg, W - 2), cBar, W - 2);
        }
        if (run.active() && run.paused) s.text(W - 9, y, "PAUSED", cBarHot);
    }
    void drawPromptBox(Screen& s) {
        int w = std::min(W - 4, 64), x = (W - w) / 2, y = 6;
        s.fill(x, y, w, 3, U' ', cBox);
        s.box(x, y, w, 3, cBox, true);
        s.shadow(x, y, w, 3);
        drawPrompt(s, x + 2, y + 1, cBox, AT(WHITE, BLUE), w - 4);
    }
    void drawBox(Screen& s) {
        int w = 40;
        for (auto& l : box) w = std::max(w, (int)l.size() + 6);
        int h = (int)box.size() + 2, x = (W - w) / 2, y = std::max(2, (H - h) / 2 - 2);
        s.fill(x, y, w, h, U' ', cBox);
        s.box(x, y, w, h, cBox, true);
        s.shadow(x, y, w, h);
        s.text(x + (w - (int)boxTitle.size() - 2) / 2, y, U8(" " + boxTitle + " "), cBox);
        for (int i = 0; i < (int)box.size(); ++i) s.text(x + 3, y + 1 + i, U8(box[i]), cBox);
    }
    void drawPick(Screen& s) {
        int rows = std::min((int)pickList.size(), H - 8), w = 50;
        int x = (W - w) / 2, y = 3;
        s.fill(x, y, w, rows + 2, U' ', cBox);
        s.box(x, y, w, rows + 2, cBox, true);
        s.shadow(x, y, w, rows + 2);
        std::string t = " " + pickTitle + " ";
        if ((int)t.size() > w - 4) t = " ..." + t.substr(t.size() - (w - 8));
        s.text(x + 2, y, U8(t), cBox);
        int top = std::max(0, pickSel - rows + 1);
        for (int i = 0; i < rows && top + i < (int)pickList.size(); ++i) {
            bool on = top + i == pickSel;
            s.fill(x + 1, y + 1 + i, w - 2, 1, U' ', on ? cBarSel : cBox);
            s.text(x + 2, y + 1 + i, fromW(fileNameOf(pickList[top + i])), on ? cBarSel : cBox, w - 4);
        }
    }
    void drawHelp(Screen& s) {
        static const char* lines[] = {
            "Turbo Pascal - keys",
            "",
            "F2 Save     F3 Load     Alt-F3 Pick     Alt-X Quit     F10 Menu",
            "Ctrl-F9 Run           Alt-F5 User screen    Ctrl-F2 Program reset",
            "F7 Trace into         F8 Step over          F4 Go to cursor",
            "Ctrl-F8 Breakpoint    Ctrl-F7 Add watch     Ctrl-F4 Evaluate",
            "Ctrl-F3 Call stack    Alt-F9 Compile        F9 Make",
            "F5 Zoom (hide the Watch window)             F6 Edit <-> Watch",
            "Ctrl-Break stops a running program",
            "",
            "Editing: arrows, Home/End, PgUp/PgDn, Ctrl-arrows by word,",
            "Ctrl-Y delete line, Ctrl-K B/K mark a block, Ctrl-K C/V/Y copy,",
            "move, delete it, Ctrl-K H hide it, Ctrl-Q F find, Ctrl-Q A replace,",
            "Ctrl-L find again; Shift-arrows select; Ctrl-Ins / Shift-Ins clipboard",
            "",
            "Press any key",
        };
        int n = (int)(sizeof lines / sizeof *lines), w = 72, x = (W - w) / 2, y = 2;
        s.fill(x, y, w, n + 2, U' ', AT(BLACK, CYAN));
        s.box(x, y, w, n + 2, AT(BLACK, CYAN), true);
        for (int i = 0; i < n; ++i) s.text(x + 3, y + 1 + i, lines[i], AT(BLACK, CYAN), w - 6);
    }

    // ============================================================ keys
public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU || k.vk == VK_CAPITAL) return;
        eatChar = false;
        checkFinished();
        // Ctrl+Break stops the program, whatever the screen
        if ((k.vk == VK_CANCEL || (k.ctrl && k.vk == VK_PAUSE) || (k.ctrl && k.vk == 'C' && run.active() && !run.paused)) && run.active()) {
            eatChar = true;
            InterlockedExchange(&run.stop, 1);
            SetEvent(run.hResume);
            SetEvent(run.hInput);
            return;
        }
        if (promptKey(k)) return;
        // the user screen: the running program's keyboard, or any key to leave it
        if (userScreen || (run.active() && !run.paused)) {
            if (run.active() && !run.paused) {
                programKey(k);
                return;
            }
            eatChar = true;
            userScreen = false;
            waitAfterRun = false;
            return;
        }
        if (!msg.empty()) msg.clear();
        if (helpOn) {
            eatChar = true;
            helpOn = false;
            return;
        }
        if (!box.empty()) {
            eatChar = true;
            box.clear();
            return;
        }
        if (!pickList.empty()) {
            switch (k.vk) {
                case VK_UP: if (pickSel > 0) --pickSel; return;
                case VK_DOWN: if (pickSel < (int)pickList.size() - 1) ++pickSel; return;
                case VK_ESCAPE: eatChar = true; pickList.clear(); return;
                case VK_RETURN: {
                    eatChar = true;
                    std::wstring p = pickList[pickSel];
                    pickList.clear();
                    std::wstring err;
                    if (!A.open(p, 0, err)) error(err);
                    newFile();
                    return;
                }
            }
            return;
        }
        if (menuKey(k)) return;
        // global keys
        if (k.vk == FK(10)) {
            menu = -2;
            menuSel = 0;
            return;
        }
        if (k.alt && !k.ctrl) {
            switch (k.vk) {
                case 'F': eatChar = true; openMenu(0); return;
                case 'E': eatChar = true; openMenu(1); return;
                case 'R': eatChar = true; openMenu(2); return;
                case 'C': eatChar = true; openMenu(3); return;
                case 'O': eatChar = true; openMenu(4); return;
                case 'D': eatChar = true; openMenu(5); return;
                case 'B': eatChar = true; openMenu(6); return;
                case 'X': eatChar = true; run.reset(); exitCheck(); return;
            }
            if (k.vk == FK(3)) { pickRecent(); return; }
            if (k.vk == FK(5)) { userScreen = true; return; }
            if (k.vk == FK(9)) { compile(true); return; }
        }
        if (k.ctrl && !k.alt) {
            if (k.vk == FK(9)) { go(Runner::M_RUN); return; }
            if (k.vk == FK(2)) { resetProgram(); return; }
            if (k.vk == FK(8)) { toggleBreak(); return; }
            if (k.vk == FK(7)) { addWatch(); return; }
            if (k.vk == FK(4)) { evaluate(); return; }
            if (k.vk == FK(3)) { callStack(); return; }
        }
        switch (k.vk) {
            case FK(1): helpOn = true; return;
            case FK(2): saveFile(); return;
            case FK(3): loadAsk(); return;
            case FK(4): go(Runner::M_TO, ed().cur.p + 1); return;
            case FK(5): zoom = !zoom; if (zoom) watchFocus = false; return;
            case FK(6): if (!zoom) watchFocus = !watchFocus; return;
            case FK(7): go(Runner::M_INTO); return;
            case FK(8): go(Runner::M_OVER); return;
            case FK(9): compile(true); return;
        }
        if (watchFocus) {
            int n = (int)S.watches.size();
            switch (k.vk) {
                case VK_UP: if (watchSel > 0) --watchSel; return;
                case VK_DOWN: if (watchSel < n - 1) ++watchSel; return;
                case VK_INSERT: addWatch(); return;
                case VK_DELETE: if (n) { S.watches.erase(S.watches.begin() + std::min(watchSel, n - 1)); watchSel = std::max(0, watchSel - 1); } return;
                case VK_RETURN: eatChar = true; editWatch(); return;
                case VK_ESCAPE: eatChar = true; watchFocus = false; return;
            }
            return;
        }
        editKey(k);
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (run.active() && !run.paused) {
            programChar(c);
            return;
        }
        if (userScreen || helpOn || !box.empty() || !pickList.empty()) return;
        if (menuChar(c)) return;
        if (watchFocus || c < 32) return;
        if (prefix) {
            prefixCmd(upc(c));
            return;
        }
        Editor& e = ed();
        if (e.hasSel() && !e.selSticky) e.deleteSel();
        e.typeChar(c);
        changed();
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (userScreen || (run.active() && !run.paused)) return;
        if (y == 0) {
            auto m = menus();
            for (int i = 0; i < (int)m.size(); ++i)
                if (x >= menuX(i) - 1 && x <= menuX(i) + (int)m[i].first.size()) {
                    openMenu(i);
                    return;
                }
            return;
        }
        if (menu >= 0) {
            menu = -1;
            return;
        }
        int watchH = zoom ? 0 : std::max(3, std::min(8, H / 5));
        int ey1 = H - 2 - watchH;
        if (y >= 3 && y < ey1) {
            watchFocus = false;
            ed().moveTo(posAt(ed(), 1, 3, x, y), false);
        } else if (y > ey1 && !zoom) watchFocus = true;
    }
    void onWheel(int lines) override {
        if (userScreen) return;
        if (lines > 0) ed().up(false, 3);
        else ed().down(false, 3);
    }

private:
    void changed() {
        statusErr.clear();
    }
    // keys for the running program
    void programKey(const Key& k) {
        run.lock();
        if (run.needLine) {
            if (k.vk == VK_RETURN) {
                eatChar = true;
                std::string line = S8(run.editing);
                run.unlock();
                run.write(line + "\n");
                run.lock();
                run.lines.push_back(line);
                run.editing.clear();
                run.editX = run.cx;
                run.editY = run.cy;
                run.unlock();
                SetEvent(run.hInput);
                return;
            }
            if (k.vk == VK_BACK) {
                eatChar = true;
                if (!run.editing.empty()) run.editing.pop_back();
            }
            run.unlock();
            return;
        }
        // ReadKey: Enter, Escape, Backspace come as characters; arrows as #0 + scan code
        int code = 0;
        switch (k.vk) {
            case VK_UP: code = 72; break;
            case VK_DOWN: code = 80; break;
            case VK_LEFT: code = 75; break;
            case VK_RIGHT: code = 77; break;
            case VK_HOME: code = 71; break;
            case VK_END: code = 79; break;
            case VK_PRIOR: code = 73; break;
            case VK_NEXT: code = 81; break;
        }
        if (code) {
            run.keys.push_back(0);
            run.keys.push_back(code);
        }
        run.unlock();
        if (code) SetEvent(run.hInput);
    }
    void programChar(char32_t c) {
        run.lock();
        if (run.needLine) {
            if (c >= 32) run.editing += c;
            run.unlock();
            return;
        }
        run.keys.push_back(c < 256 ? (int)c : '?');
        run.unlock();
        SetEvent(run.hInput);
    }

    // the editor: WordStar keys, as the Turbo editors have them
    void prefixCmd(char32_t c) {
        Editor& e = ed();
        int p = prefix;
        prefix = 0;
        if (p == 'K') {
            switch (c) {
                case U'B': e.bb = e.cur; e.bbSet = true; e.blockHidden = false; break;
                case U'K': e.bk = e.cur; e.bkSet = true; e.blockHidden = false; break;
                case U'H': e.blockHidden = !e.blockHidden; break;
                case U'C':
                case U'V': {
                    Pos a, b;
                    if (!e.getBlock(a, b)) break;
                    std::u32string t = e.doc->text(a, b);
                    if (c == U'V') {
                        e.moveTo(a, false);
                        e.moveTo(b, true);
                        e.deleteSel();
                    }
                    Pos at = e.cur;
                    e.insertText(t);
                    e.bb = at;
                    e.bk = e.cur;
                    e.bbSet = e.bkSet = true;
                    changed();
                    break;
                }
                case U'Y': {
                    Pos a, b;
                    if (!e.getBlock(a, b)) break;
                    e.moveTo(a, false);
                    e.moveTo(b, true);
                    e.deleteSel();
                    e.bbSet = e.bkSet = false;
                    changed();
                    break;
                }
                case U'S': saveFile(); break;
                case U'D': menu = -2; menuSel = 0; break;
            }
        } else if (p == 'Q') {
            switch (c) {
                case U'F':
                    ask(U("Find: "), e.find.text, [this](const std::u32string& v) {
                        if (!findText(v, false, false, false)) say(U("Search string not found"));
                    });
                    break;
                case U'A':
                    ask(U("Find: "), e.find.text, [this](const std::u32string& v) {
                        ask(U("Replace with: "), U"", [this, v](const std::u32string& r) {
                            Editor& e = ed();
                            e.find.text = v;
                            e.find.repl = r;
                            e.find.matchCase = false;
                            e.find.wholeWord = false;
                            e.find.backward = false;
                            replaceLoop([this](int n) { say(U8(std::to_string(n) + " replaced")); }, "Replace (Y/N/A)? ");
                        });
                    });
                    break;
                case U'Y': e.delToLineEnd(); changed(); break;
                case U'B': if (e.bbSet) e.moveTo(e.bb, false); break;
                case U'K': if (e.bkSet) e.moveTo(e.bk, false); break;
                case U'R': e.docHome(false); break;
                case U'C': e.docEnd(false); break;
                case U'S': e.lineHome(false); break;
                case U'D': e.lineEnd(false); break;
            }
        }
    }
    void editKey(const Key& k) {
        Editor& e = ed();
        int rows = std::max(1, H - 10);
        bool sh = k.shift;
        statusErr.clear();
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case 'K': prefix = 'K'; eatChar = true; say(U("^K")); return;
                case 'Q': prefix = 'Q'; eatChar = true; say(U("^Q")); return;
                case 'Y': eatChar = true; e.delLine(); changed(); return;
                case 'T': eatChar = true; e.delWordRight(); changed(); return;
                case 'L':
                    eatChar = true;
                    if (!e.find.text.empty() && !e.findNext()) say(U("Search string not found"));
                    return;
                case 'Z': eatChar = true; e.undo(); return;
                case VK_LEFT: e.wordLeft(sh); return;
                case VK_RIGHT: e.wordRight(sh); return;
                case VK_PRIOR: e.docHome(sh); return;
                case VK_NEXT: e.docEnd(sh); return;
                case VK_INSERT: A.copy(e); return;
            }
            eatChar = true;
            return;
        }
        if (sh && k.vk == VK_INSERT) {
            A.paste(e);
            changed();
            return;
        }
        if (sh && k.vk == VK_DELETE) {
            A.cut(e);
            changed();
            return;
        }
        switch (k.vk) {
            case VK_LEFT: e.left(sh); break;
            case VK_RIGHT: e.right(sh); break;
            case VK_UP: e.up(sh); break;
            case VK_DOWN: e.down(sh); break;
            case VK_HOME: e.lineHome(sh); break;
            case VK_END: e.lineEnd(sh); break;
            case VK_PRIOR: e.pageUp(rows, sh); break;
            case VK_NEXT: e.pageDown(rows, sh); break;
            case VK_RETURN: eatChar = true; e.newline(); changed(); break;
            case VK_BACK: eatChar = true; if (e.hasSel()) e.deleteSel(); else e.backspace(); changed(); break;
            case VK_DELETE: if (e.hasSel()) e.deleteSel(); else e.del(); changed(); break;
            case VK_INSERT: e.overwrite = !e.overwrite; break;
            case VK_TAB: eatChar = true; e.typeChar(U'\t'); changed(); break;
            case VK_ESCAPE: eatChar = true; e.endSel(); break;
        }
    }
};

}  // namespace

Theme* makeTurboPascalTheme(App& a) { return new TurboPascalTheme(a); }
