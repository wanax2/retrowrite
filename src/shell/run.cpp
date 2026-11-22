// run.cpp - compile / run commands, output capture and error messages (1.7)
//
//   App::runBuild(e, RUN_COMPILE | RUN_RUN | RUN_BUILDRUN)  start the command(s) for e's file
//   App::runStop()        kill the running command and everything it started (job object)
//   App::runGoto(i)       open run.msgs[i] at its line / column
//   App::runNext(+1/-1)   next / previous error or warning
//   App::runPump()        main thread (WM_APP+1): output from the reader thread -> run.output / run.msgs
//   App::openRunOutput()  Ctrl-Shift-B: commands, live output, messages
//
// Commands come from [Run] in RetroWrite.ini (<ext>.compile, <ext>.run, <ext>.console, console, make)
// or the defaults in run.h. The parsers are in run.h (platform independent, tests/test_run.cpp).
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include "app.h"
#include "run.h"
#include "util.h"

// main.cpp's iniPath() is in its anonymous namespace: the same file, found the same way
static std::wstring runIni() {
    static std::wstring ini;
    if (!ini.empty()) return ini;
    wchar_t buf[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) {
        std::wstring dir = std::wstring(buf) + L"\\RetroWrite";
        CreateDirectoryW(dir.c_str(), nullptr);
        ini = dir + L"\\RetroWrite.ini";
    } else ini = L"RetroWrite.ini";
    return ini;
}

namespace {

// ---------------------------------------------------------------- the running process
struct Proc {
    HANDLE proc = nullptr, job = nullptr, thread = nullptr, rd = nullptr;
    CRITICAL_SECTION cs;
    std::vector<std::u32string> lines;  // decoded, waiting for runPump
    bool eof = false;
    volatile LONG posted = 0;
    bool stopped = false;
    ULONGLONG start = 0;
    Proc() { InitializeCriticalSection(&cs); }
    ~Proc() { DeleteCriticalSection(&cs); }
};
Proc* gProc = nullptr;

struct Step {
    std::wstring cmd;
    bool console = false;
    bool compile = false;
};
std::vector<Step> gSteps;
size_t gStep = 0;
std::wstring gDir;               // working directory of the commands
runp::Parser gParser;
size_t gStepMsgs = 0;            // first message of the current step
std::vector<int8_t> gLineKind;   // per output line: -1 plain, 0 info, 1 warning, 2 error, 3 command / status
UINT_PTR gTimer = 0;
const size_t MAX_OUTPUT = 50000;
size_t gDropped = 0;

void post() {
    if (gApp && gApp->hwnd) PostMessageW((HWND)gApp->hwnd, WM_APP + 1, 0, 0);
}

void CALLBACK tickProc(HWND, UINT, UINT_PTR, DWORD) { post(); }  // elapsed time in the overlay

std::u32string decodeLine(const std::string& b) {
    bool ok = true;
    std::u32string u = fromUtf8(b, &ok);
    if (ok) return u;
    int n = MultiByteToWideChar(CP_OEMCP, 0, b.data(), (int)b.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    if (n > 0) MultiByteToWideChar(CP_OEMCP, 0, b.data(), (int)b.size(), &w[0], n);
    return fromW(w);
}

DWORD WINAPI readerThread(LPVOID arg) {
    Proc* p = (Proc*)arg;
    std::string part;
    char buf[4096];
    auto flushLine = [&](bool force) {
        if (part.empty() && !force) return;
        while (!part.empty() && part.back() == '\r') part.pop_back();
        std::u32string u = decodeLine(part);
        part.clear();
        EnterCriticalSection(&p->cs);
        p->lines.push_back(u);
        LeaveCriticalSection(&p->cs);
    };
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(p->rd, buf, sizeof buf, &got, nullptr) || got == 0) break;
        for (DWORD i = 0; i < got; ++i) {
            if (buf[i] == '\n') flushLine(true);
            else {
                part += buf[i];
                if (part.size() > 8000) flushLine(true);
            }
        }
        if (InterlockedExchange(&p->posted, 1) == 0) post();
    }
    if (!part.empty()) flushLine(true);
    EnterCriticalSection(&p->cs);
    p->eof = true;
    LeaveCriticalSection(&p->cs);
    post();
    return 0;
}

// ---------------------------------------------------------------- commands
std::wstring iniGet(const std::wstring& key, bool& found) {
    std::vector<wchar_t> buf(4096);
    GetPrivateProfileStringW(L"Run", key.c_str(), L"\x01", buf.data(), (DWORD)buf.size(), runIni().c_str());
    found = buf[0] != 1;
    return found ? std::wstring(buf.data()) : std::wstring();
}
std::wstring a2w(const char* a) {
    std::wstring w;
    while (*a) w += (wchar_t)(unsigned char)*a++;
    return w;
}

struct Cmds {
    std::wstring key;               // "c", "py", "make" ...
    std::wstring compile, run;      // unexpanded
    std::wstring defCompile, defRun;
    bool console = false;
};

Cmds commandsFor(const std::wstring& path) {
    Cmds c;
    c.key = runp::extKey(path);
    if (const runp::LangCmds* d = runp::findDefaults(c.key)) {
        c.defCompile = a2w(d->compile);
        c.defRun = a2w(d->run);
    }
    bool f;
    std::wstring v = iniGet(c.key + L".compile", f);
    c.compile = f ? v : c.defCompile;
    v = iniGet(c.key + L".run", f);
    c.run = f ? v : c.defRun;
    v = iniGet(c.key + L".console", f);
    if (!f) v = iniGet(L"console", f);
    c.console = f && _wtoi(v.c_str()) != 0;
    return c;
}

std::wstring makeTool() {
    bool f;
    std::wstring v = iniGet(L"make", f);
    if (f && !v.empty()) return v;
    wchar_t buf[MAX_PATH];
    if (SearchPathW(nullptr, L"make.exe", nullptr, MAX_PATH, buf, nullptr)) return L"make";
    if (SearchPathW(nullptr, L"mingw32-make.exe", nullptr, MAX_PATH, buf, nullptr)) return L"mingw32-make";
    return L"make";
}

std::wstring trimW(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t"), b = s.find_last_not_of(L" \t");
    return a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
}

std::u32string winErr(DWORD e) {
    wchar_t* m = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0,
                   (LPWSTR)&m, 0, nullptr);
    std::wstring s = m ? m : L"error " + std::to_wstring(e);
    if (m) LocalFree(m);
    while (!s.empty() && (s.back() == L'\r' || s.back() == L'\n' || s.back() == L' ')) s.pop_back();
    return fromW(s);
}

// ---------------------------------------------------------------- output bookkeeping
void addLine(const std::u32string& l, int kind) {
    App::RunState& R = gApp->run;
    if (R.output.size() >= MAX_OUTPUT) {
        ++gDropped;
        return;
    }
    R.output.push_back(l);
    gLineKind.push_back((int8_t)kind);
    if (kind != 3) gParser.line(l, (int)R.output.size() - 1);
}

void syncMsgs() {
    App::RunState& R = gApp->run;
    R.msgs.resize(gParser.msgs.size());
    for (size_t i = 0; i < gParser.msgs.size(); ++i) {
        const runp::Msg& m = gParser.msgs[i];
        App::RunMsg& r = R.msgs[i];
        r.file = m.file;
        r.line = m.line;
        r.col = m.col;
        r.kind = m.kind;
        r.text = m.text;
    }
    // colour the lines (a kind may change after the fact: Python marks the error frame at the end)
    for (const runp::Msg& m : gParser.msgs)
        if (m.out >= 0 && m.out < (int)gLineKind.size() && gLineKind[m.out] != 3) gLineKind[m.out] = -1;
    for (const runp::Msg& m : gParser.msgs)
        if (m.out >= 0 && m.out < (int)gLineKind.size() && gLineKind[m.out] != 3)
            gLineKind[m.out] = (int8_t)std::max<int>(gLineKind[m.out], m.kind);
    ++R.seq;
}

std::u32string secs(ULONGLONG ms) {
    unsigned long long t = (ms + 50) / 100;
    return itou((long long)(t / 10)) + U(".") + itou((long long)(t % 10)) + U(" s");
}

std::u32string counts(size_t from) {
    int e = 0, w = 0;
    for (size_t i = from; i < gParser.msgs.size(); ++i) {
        if (gParser.msgs[i].kind == 2) ++e;
        else if (gParser.msgs[i].kind == 1) ++w;
    }
    std::u32string s;
    if (e) s += itou(e) + (e == 1 ? U(" error") : U(" errors"));
    if (w) s += (s.empty() ? U("") : U(", ")) + itou(w) + (w == 1 ? U(" warning") : U(" warnings"));
    return s;
}

void startStep();

void stopTimer() {
    if (gTimer) KillTimer(nullptr, gTimer);
    gTimer = 0;
}

void endAll() {
    gApp->run.running = false;
    gSteps.clear();
    gStep = 0;
    stopTimer();
}

// the process of the current step ended (exit code) -> status line, next step
void finishStep(DWORD code, bool stopped, ULONGLONG ms, bool startFailed = false) {
    App& A = *gApp;
    gParser.finish();
    syncMsgs();
    if (!startFailed) {
        std::u32string l = stopped ? U("Stopped") : U("Exit code ") + itou((long long)(int)code);
        l += U(" (") + secs(ms) + U(")");
        std::u32string c = counts(gStepMsgs);
        if (!c.empty()) l += U(" - ") + c;
        if (gDropped) l += U(" [") + itou((long long)gDropped) + U(" lines not kept]");
        A.run.output.push_back(l);
        gLineKind.push_back(3);
    }
    A.run.exitCode = stopped ? -1 : (int)code;
    ++A.run.seq;
    bool more = !stopped && !startFailed && code == 0 && gStep + 1 < gSteps.size();
    if (more) {
        ++gStep;
        startStep();
        return;
    }
    const Step& st = gSteps[std::min(gStep, gSteps.size() - 1)];
    std::u32string c = counts(0);
    if (stopped) A.notice = U("Stopped");
    else if (startFailed) A.notice = U("Couldn't start the command");
    else if (st.compile && code == 0) A.notice = U("Compiled") + (c.empty() ? U("") : U(": ") + c);
    else if (code != 0 && !c.empty()) A.notice = (st.compile ? U("Compile failed: ") : U("Exit code ") + itou((long long)(int)code) + U(": ")) + c;
    else A.notice = U("Exit code ") + itou((long long)(int)code);
    endAll();
}

void startStep() {
    App& A = *gApp;
    const Step& st = gSteps[gStep];
    gParser.reset();
    gStepMsgs = gParser.msgs.size();
    A.run.cmd = st.cmd;
    A.run.running = true;
    if (st.console) {
        addLine(U("> ") + fromW(st.cmd) + U("   (in a console window)"), 3);
        A.setCwd(gDir);
        A.runCommand(L"\"" + st.cmd + L"\"");  // cmd /k "..." strips the outer quotes again
        A.run.exitCode = 0;
        A.notice = U("Running in a console window");
        ++A.run.seq;
        endAll();
        return;
    }
    addLine(U("> ") + fromW(st.cmd), 3);
    ++A.run.seq;

    static bool envSet = false;
    if (!envSet) {  // unbuffered UTF-8 Python output, so lines arrive as they are printed
        SetEnvironmentVariableW(L"PYTHONUNBUFFERED", L"1");
        SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
        envSet = true;
    }
    SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    ULONGLONG t0 = GetTickCount64();
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        addLine(U("Can't create a pipe: ") + winErr(GetLastError()), 3);
        finishStep(1, false, 0, true);
        return;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nul;  // programs that read the keyboard get end-of-file (console=1 runs them in a window)
    si.hStdOutput = wr;
    si.hStdError = wr;
    wchar_t comspec[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"ComSpec", comspec, MAX_PATH);
    std::wstring shell = (n && n < MAX_PATH) ? comspec : L"cmd.exe";
    std::wstring line = L"\"" + shell + L"\" /d /s /c \"" + st.cmd + L"\"";
    std::vector<wchar_t> cl(line.begin(), line.end());
    cl.push_back(0);
    PROCESS_INFORMATION pi = {};
    BOOL ok = CreateProcessW(shell.c_str(), cl.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                             gDir.c_str(), &si, &pi);
    DWORD err = GetLastError();
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        CloseHandle(rd);
        addLine(U("Can't start ") + fromW(shell) + U(": ") + winErr(err), 3);
        finishStep(1, false, 0, true);
        return;
    }
    Proc* p = new Proc;
    p->proc = pi.hProcess;
    p->rd = rd;
    p->start = t0;
    p->job = CreateJobObjectW(nullptr, nullptr);
    if (p->job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(p->job, JobObjectExtendedLimitInformation, &li, sizeof li);
        if (!AssignProcessToJobObject(p->job, pi.hProcess)) {
            CloseHandle(p->job);
            p->job = nullptr;
        }
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    gProc = p;
    p->thread = CreateThread(nullptr, 0, readerThread, p, 0, nullptr);
    if (!gTimer) gTimer = SetTimer(nullptr, 0, 500, tickProc);
}

// ---------------------------------------------------------------- overlay
const uint8_t cFrame = AT(WHITE, BLUE), cText = AT(LIGHTGRAY, BLUE), cHi = AT(BLUE, LIGHTGRAY), cDim = AT(LIGHTCYAN, BLUE);
const uint8_t cInput = AT(BLACK, CYAN), cHot = AT(YELLOW, BLUE), cErr = AT(LIGHTRED, BLUE), cWarn = AT(YELLOW, BLUE);
const uint8_t cNote = AT(LIGHTGREEN, BLUE), cCmd = AT(WHITE, BLUE);

bool gActive = false;
bool gEditing = false;
int gSel = 0, gTop = 0, gLeft = 0;
bool gFollow = true;
size_t gSeenLines = 0;

struct Field {
    std::u32string v;
    int cur = 0;
};
Field fComp, fRun;
bool eConsole = false;
int eFocus = 0;  // 0 compile, 1 run, 2 console, 3 save
bool eTyping = false;
std::wstring eKey;
Cmds eCmds;

void frame(Screen& s, int x, int y, int w, int h, const char* title) {
    s.fill(x, y, w, h, U' ', cText);
    s.box(x, y, w, h, cFrame, true);
    std::u32string t = U(" ") + U(title) + U(" ");
    s.text(x + (w - (int)t.size()) / 2, y, t, cFrame);
    for (int j = y + 1; j <= y + h && j < s.h; ++j)
        for (int i = x + w; i < x + w + 2 && i < s.w; ++i) s.attr(i, j, AT(DARKGRAY, BLACK));
    for (int i = x + 2; i < x + w && i < s.w; ++i)
        if (y + h < s.h) s.attr(i, y + h, AT(DARKGRAY, BLACK));
}

std::u32string expandTabs(const std::u32string& t) {
    std::u32string o;
    for (char32_t c : t) {
        if (c == U'\t') {
            do o += U' ';
            while (o.size() % 8);
        } else o += c < 32 ? U' ' : c;
    }
    return o;
}

int msgAtLine(int line) {  // the message of an output line (the most important one)
    const auto& M = gApp->run.msgs;
    int best = -1;
    for (int i = 0; i < (int)M.size(); ++i)
        if (gParser.msgs.size() > (size_t)i && gParser.msgs[i].out == line && !M[i].file.empty())
            if (best < 0 || M[i].kind > M[best].kind) best = i;
    return best;
}

std::u32string curFileLabel(Cmds* out) {
    Editor& e = gApp->ed();
    if (e.doc->path.empty()) return U("(untitled - save the file first)");
    if (out) *out = commandsFor(e.doc->path);
    return fromW(e.doc->path);
}

void drawEdit(Screen& s) {
    int w = std::min(s.w - 4, 76), h = 12;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    std::string title = "Commands for ." + wToUtf8(eKey) + " files";
    if (eKey == L"make") title = "Commands for makefiles";
    if (eKey == L"none") title = "Commands for files without an extension";
    frame(s, x, y, w, h, title.c_str());
    s.curOn = false;
    auto field = [&](int row, const char* label, Field& f, int idx) {
        s.text(x + 2, y + row, label, eFocus == idx ? cHot : cText);
        int fx = x + 12, fw = w - 14;
        s.fill(fx, y + row, fw, 1, U' ', cInput);
        int scroll = std::max(0, f.cur - fw + 1);
        s.text(fx, y + row, f.v.substr(std::min((size_t)scroll, f.v.size())), cInput, fw);
        if (eFocus == idx) {
            s.curX = fx + f.cur - scroll;
            s.curY = y + row;
            s.curOn = true;
            s.curBlock = false;
        }
    };
    field(2, "Compile", fComp, 0);
    field(4, "Run", fRun, 1);
    s.text(x + 2, y + 6, std::u32string(U(eConsole ? "[X]" : "[ ]")) + U(" Run in a console window (programs that read the keyboard)"),
           eFocus == 2 ? cHi : cText, w - 4);
    s.text(x + 2, y + 8, "$(FILE) $(DIR) $(NAME) $(EXT) $(EXE) $(MAKE); empty = none", cDim, w - 4);
    std::u32string b = U("[ Save ]");
    s.text(x + (w - (int)b.size()) / 2, y + 9, b, eFocus == 3 ? cHi : cText);
    s.text(x + 2, y + h - 1, " Tab next  Enter saves  Esc cancels  Ctrl-D default ", cFrame);
}

void rDrawImpl(Screen& s) {
    App& A = *gApp;
    App::RunState& R = A.run;
    int x = 1, y = 1, w = std::max(30, s.w - 2), h = std::max(12, s.h - 2);
    if (x + w > s.w) x = 0, w = s.w;
    if (y + h > s.h) y = 0, h = s.h;
    frame(s, x, y, w, h, "Compile / Run");
    Cmds c;
    std::u32string file = curFileLabel(&c);
    s.text(x + 2, y + 1, U("File   ") + file, cDim, w - 4);
    auto cmdRow = [&](int row, const char* key, const char* label, const std::wstring& cmd, bool console) {
        s.text(x + 2, y + row, key, cHot);
        s.text(x + 4, y + row, label, cText);
        std::u32string v = cmd.empty() ? U("(none)") : fromW(trimW(cmd));
        if (console && !cmd.empty()) v += U("   [console window]");
        s.text(x + 13, y + row, v, cmd.empty() ? cDim : cText, w - 15);
    };
    cmdRow(2, "C", "Compile", c.compile, false);
    cmdRow(3, "R", "Run", c.run, c.console);
    // status
    std::u32string st;
    uint8_t sa = cText;
    if (R.running && gProc) {
        st = U("Running ") + secs(GetTickCount64() - gProc->start) + U("   (S stops)");
        sa = cHot;
    } else if (R.output.empty()) st = U("Ready");
    else {
        st = R.output.back();
        sa = R.exitCode == 0 ? cNote : cErr;
    }
    s.text(x + 2, y + 4, st, sa, w - 4);
    // separator
    s.put(x, y + 5, 0x255F, cFrame);
    for (int i = x + 1; i < x + w - 1; ++i) s.put(i, y + 5, 0x2500, cFrame);
    s.put(x + w - 1, y + 5, 0x2562, cFrame);
    // output pane
    int top = y + 6, rows = h - 7, pw = w - 4;
    int n = (int)R.output.size();
    if (R.output.size() != gSeenLines) {
        if (gFollow) gSel = std::max(0, n - 1);
        gSeenLines = R.output.size();
    }
    if (gSel >= n) gSel = std::max(0, n - 1);
    if (gSel < gTop) gTop = gSel;
    if (gSel >= gTop + rows) gTop = gSel - rows + 1;
    if (gTop < 0) gTop = 0;
    int curOut = (R.cur >= 0 && R.cur < (int)gParser.msgs.size()) ? gParser.msgs[R.cur].out : -1;
    for (int r = 0; r < rows && gTop + r < n; ++r) {
        int li = gTop + r;
        int k = li < (int)gLineKind.size() ? gLineKind[li] : -1;
        uint8_t a = k == 2 ? cErr : k == 1 ? cWarn : k == 0 ? cNote : k == 3 ? cCmd : cText;
        bool sel = li == gSel;
        if (sel) a = k == 2 ? AT(RED, LIGHTGRAY) : cHi;
        std::u32string t = expandTabs(R.output[li]);
        t = gLeft < (int)t.size() ? t.substr(gLeft) : U("");
        s.fill(x + 1, top + r, w - 2, 1, U' ', sel ? a : cText);
        s.text(x + 2, top + r, t, a, pw);
        if (li == curOut) s.put(x + 1, top + r, 0x25BA, sel ? a : cHot);
    }
    if (n == 0) s.text(x + 2, top, "C compiles, R runs, B builds and runs the current file.", cDim, pw);
    if (n > rows) {  // scroll position
        int pos = top + (int)((long long)gTop * (rows - 1) / std::max(1, n - rows));
        s.put(x + w - 1, std::min(pos, top + rows - 1), 0x2592, cFrame);
    }
    s.text(x + 2, y + h - 1, " C compile  R run  B build+run  S stop  E edit  Enter go to  N/P next/prev  Esc ", cFrame, w - 4);
    s.curOn = false;
    if (gEditing) drawEdit(s);
}

void selectMsgLine(int m) {
    if (m >= 0 && m < (int)gParser.msgs.size() && gParser.msgs[m].out >= 0) {
        gSel = gParser.msgs[m].out;
        gFollow = gSel >= (int)gApp->run.output.size() - 1;
    }
}

void startEdit() {
    Editor& e = gApp->ed();
    std::wstring path = e.doc->path.empty() ? L"untitled.txt" : e.doc->path;
    if (e.doc->path.empty()) {
        gApp->notice = U("Save the file first");
        gApp->beep();
        return;
    }
    eCmds = commandsFor(path);
    eKey = eCmds.key;
    fComp.v = fromW(eCmds.compile);
    fComp.cur = (int)fComp.v.size();
    fRun.v = fromW(eCmds.run);
    fRun.cur = (int)fRun.v.size();
    eConsole = eCmds.console;
    eFocus = 0;
    gEditing = true;
}

void saveEdit() {
    std::wstring ini = runIni();
    auto put = [&](const std::wstring& k, const std::wstring& v, const std::wstring& def) {
        if (v == def) WritePrivateProfileStringW(L"Run", k.c_str(), nullptr, ini.c_str());
        else {
            // GetPrivateProfileString drops one pair of quotes around a value: protect "prog" "arg"
            std::wstring w = v.size() >= 2 && v.front() == L'"' && v.back() == L'"' ? L"\"" + v + L"\"" : v;
            WritePrivateProfileStringW(L"Run", k.c_str(), w.c_str(), ini.c_str());
        }
    };
    put(eKey + L".compile", toW(fComp.v), eCmds.defCompile);
    put(eKey + L".run", toW(fRun.v), eCmds.defRun);
    bool f;
    std::wstring g = iniGet(L"console", f);
    bool global = f && _wtoi(g.c_str()) != 0;
    put(eKey + L".console", eConsole ? L"1" : L"0", global ? L"1" : L"0");
    gEditing = false;
    gApp->notice = U("Commands saved");
}

bool editField(Field& f, const Key& k) {
    switch (k.vk) {
        case VK_LEFT: if (f.cur > 0) --f.cur; return true;
        case VK_RIGHT: if (f.cur < (int)f.v.size()) ++f.cur; return true;
        case VK_HOME: f.cur = 0; return true;
        case VK_END: f.cur = (int)f.v.size(); return true;
        case VK_BACK: if (f.cur > 0) f.v.erase(--f.cur, 1); return true;
        case VK_DELETE: if (f.cur < (int)f.v.size()) f.v.erase(f.cur, 1); return true;
        default: break;
    }
    if ((k.ctrl && k.vk == 'V') || (k.shift && k.vk == VK_INSERT)) {
        std::u32string t = gApp->clipboardText();
        size_t nl = t.find_first_of(U"\r\n");
        if (nl != std::u32string::npos) t.resize(nl);
        f.v.insert(f.cur, t);
        f.cur += (int)t.size();
        return true;
    }
    if (k.ctrl && k.vk == 'Y') {
        f.v.clear();
        f.cur = 0;
        return true;
    }
    return false;
}

int editKey(const Key& k) {
    eTyping = false;
    if (k.vk == VK_ESCAPE) {
        gEditing = false;
        return 1;
    }
    if (k.vk == VK_TAB || k.vk == VK_DOWN || k.vk == VK_UP) {
        int d = (k.vk == VK_UP || (k.vk == VK_TAB && k.shift)) ? -1 : 1;
        eFocus = (eFocus + d + 4) % 4;
        return 1;
    }
    if (k.vk == VK_RETURN) {
        saveEdit();
        return 1;
    }
    if (k.ctrl && k.vk == 'D') {  // back to the defaults
        fComp.v = fromW(eCmds.defCompile);
        fComp.cur = (int)fComp.v.size();
        fRun.v = fromW(eCmds.defRun);
        fRun.cur = (int)fRun.v.size();
        return 1;
    }
    Field* f = eFocus == 0 ? &fComp : eFocus == 1 ? &fRun : nullptr;
    if (f) {
        if (editField(*f, k)) return 1;
        if (k.ctrl || k.alt) return 1;
        eTyping = true;
        return 2;  // its character comes through rChar
    }
    if (k.vk == VK_SPACE) {
        if (eFocus == 2) eConsole = !eConsole;
        if (eFocus == 3) saveEdit();
    }
    return 1;
}

static bool rActive() { return gActive; }

static int rKey(const Key& k) {
    App& A = *gApp;
    bool hot = k.ctrl && k.shift && !k.alt && k.vk == 'B';
    if (!gActive) {
        if (hot) {
            A.openRunOutput();
            return 1;
        }
        return 0;
    }
    if (gEditing) return editKey(k);
    if (hot || k.vk == VK_ESCAPE) {
        gActive = false;
        return 1;
    }
    int n = (int)A.run.output.size();
    int page = std::max(1, A.rows - 10);
    auto moveSel = [&](int to) {
        gSel = std::max(0, std::min(std::max(0, n - 1), to));
        gFollow = gSel >= n - 1;
    };
    if (k.ctrl || k.alt) return 1;
    switch (k.vk) {
        case VK_UP: moveSel(gSel - 1); break;
        case VK_DOWN: moveSel(gSel + 1); break;
        case VK_PRIOR: moveSel(gSel - page); break;
        case VK_NEXT: moveSel(gSel + page); break;
        case VK_HOME: moveSel(0); break;
        case VK_END: moveSel(n - 1); break;
        case VK_LEFT: gLeft = std::max(0, gLeft - 8); break;
        case VK_RIGHT: gLeft = std::min(4000, gLeft + 8); break;
        case VK_RETURN: {
            int m = msgAtLine(gSel);
            // a line without a location (source excerpt, caret, Python's exception line): the message just above
            for (int up = 1; m < 0 && up <= 5 && gSel - up >= 0; ++up) {
                if (gSel - up < (int)gLineKind.size() && gLineKind[gSel - up] == 3) break;
                m = msgAtLine(gSel - up);
            }
            if (m < 0) {
                A.beep();
                break;
            }
            if (A.runGoto(m)) gActive = false;
            break;
        }
        case VK_F4:
        case 'N':
        case 'P': {
            int dir = (k.vk == 'P' || (k.vk == VK_F4 && k.shift)) ? -1 : 1;
            // continue from the selected line when it is not the current message's
            int m = msgAtLine(gSel);
            if (m >= 0 && m != A.run.cur) A.run.cur = m - dir;
            int r = A.runNext(dir);
            if (r >= 0) selectMsgLine(r);
            else A.beep();
            break;
        }
        case 'C': A.runBuild(A.ed(), App::RUN_COMPILE); gFollow = true; break;
        case 'R': A.runBuild(A.ed(), App::RUN_RUN); gFollow = true; break;
        case 'B': A.runBuild(A.ed(), App::RUN_BUILDRUN); gFollow = true; break;
        case 'S': A.runStop(); break;
        case 'E': startEdit(); break;
        default: break;
    }
    return 1;
}

static bool rChar(char32_t c) {
    if (gEditing && eTyping && c >= 32) {
        Field* f = eFocus == 0 ? &fComp : eFocus == 1 ? &fRun : nullptr;
        if (f) {
            f->v.insert(f->v.begin() + f->cur, c);
            ++f->cur;
        }
    }
    eTyping = false;
    return true;
}

static void rDraw(Screen& s) { rDrawImpl(s); }

static OverlayReg reg({rActive, rKey, rChar, rDraw});

}  // namespace

// ---------------------------------------------------------------- App
bool App::runBuild(Editor& e, int what) {
    if (run.running) {
        notice = U("A command is still running (Ctrl-Shift-B, S stops it)");
        return false;
    }
    if (e.doc->path.empty()) {
        notice = U("Save the file first");
        return false;
    }
    if (e.doc->dirty) {
        std::wstring err;
        if (!save(e, e.doc->path, err)) {
            notice = U("Can't save: ") + fromW(err);
            return false;
        }
    }
    std::wstring path = e.doc->path;
    Cmds c = commandsFor(path);
    std::wstring make = c.compile.find(L"$(MAKE)") != std::wstring::npos || c.run.find(L"$(MAKE)") != std::wstring::npos
                            ? makeTool() : L"make";
    std::wstring comp = trimW(runp::expand(c.compile, path, make)), runc = trimW(runp::expand(c.run, path, make));
    std::vector<Step> steps;
    if ((what == RUN_COMPILE || what == RUN_BUILDRUN) && !comp.empty()) steps.push_back({comp, false, true});
    if ((what == RUN_RUN || what == RUN_BUILDRUN) && !runc.empty()) steps.push_back({runc, c.console, false});
    if (steps.empty()) {
        std::u32string kind = what == RUN_COMPILE ? U("compile") : what == RUN_RUN ? U("run") : U("compile or run");
        std::u32string ext = c.key == L"make" ? U("makefiles") : c.key == L"none" ? U("this file") : U(".") + fromW(c.key) + U(" files");
        notice = U("No ") + kind + U(" command for ") + ext + U(" (Ctrl-Shift-B, E sets one)");
        return false;
    }
    gSteps = steps;
    gStep = 0;
    gDir = dirOf(path);
    if (gDir.empty()) gDir = cwd();
    run.output.clear();
    run.msgs.clear();
    run.cur = -1;
    run.exitCode = 0;
    gLineKind.clear();
    gDropped = 0;
    gParser.clear();
    gParser.dir = gDir;
    gSeenLines = 0;
    gFollow = true;
    gLeft = 0;
    startStep();
    return true;
}

void App::runStop() {
    if (!run.running || !gProc) {
        gSteps.resize(std::min(gSteps.size(), gStep + 1));
        return;
    }
    gSteps.resize(gStep + 1);  // no further steps
    gProc->stopped = true;
    if (gProc->job) TerminateJobObject(gProc->job, 1);
    TerminateProcess(gProc->proc, 1);
    // a grandchild outside the job may still hold the pipe: unblock the reader
    if (gProc->thread) {
        if (WaitForSingleObject(gProc->thread, 300) == WAIT_TIMEOUT) CancelSynchronousIo(gProc->thread);
    }
    notice = U("Stopping ...");
}

void App::runPump() {
    Proc* p = gProc;
    if (!p) {
        ++run.seq;
        return;
    }
    std::vector<std::u32string> lines;
    bool eof;
    EnterCriticalSection(&p->cs);
    lines.swap(p->lines);
    eof = p->eof;
    LeaveCriticalSection(&p->cs);
    InterlockedExchange(&p->posted, 0);
    for (auto& l : lines) addLine(l, -1);
    syncMsgs();
    if (!eof) return;
    if (p->thread) {
        WaitForSingleObject(p->thread, 2000);
        CloseHandle(p->thread);
    }
    DWORD code = 1;
    if (WaitForSingleObject(p->proc, p->stopped ? 2000 : 10000) == WAIT_OBJECT_0) GetExitCodeProcess(p->proc, &code);
    ULONGLONG ms = GetTickCount64() - p->start;
    bool stopped = p->stopped;
    CloseHandle(p->proc);
    CloseHandle(p->rd);
    if (p->job) CloseHandle(p->job);  // kills what is left (KILL_ON_JOB_CLOSE)
    gProc = nullptr;
    delete p;
    finishStep(code, stopped, ms);
}

bool App::runGoto(int i) {
    if (i < 0 || i >= (int)run.msgs.size()) return false;
    RunMsg m = run.msgs[i];
    if (m.file.empty()) return false;
    if (GetFileAttributesW(m.file.c_str()) == INVALID_FILE_ATTRIBUTES) {  // App::open would start a new file
        notice = U("File not found: ") + fromW(m.file);
        return false;
    }
    std::wstring err;
    Editor* e = open(m.file, m.line, err);
    if (!e) {
        notice = U("Can't open ") + fromW(m.file) + (err.empty() ? U("") : U(": ") + fromW(err));
        return false;
    }
    e->endSel();
    if (m.line > 0) e->moveTo(e->doc->clamp(Pos{m.line - 1, std::max(0, m.col - 1)}), false);
    run.cur = i;
    std::u32string t = m.text;
    if (t.size() > 200) t = t.substr(0, 200);
    notice = t;
    theme->onActivate();
    return true;
}

int App::runNext(int dir) {
    int n = (int)run.msgs.size();
    if (n == 0) {
        notice = U("No messages");
        return -1;
    }
    bool important = false;  // skip notes / traceback frames when there are errors or warnings
    for (const RunMsg& m : run.msgs)
        if (!m.file.empty() && m.kind >= 1) important = true;
    dir = dir < 0 ? -1 : 1;
    int i = run.cur;
    if (i < -1) i = -1;
    if (i >= n) i = n;
    if (i < 0 && dir < 0) i = n;
    for (int k = 0; k <= n; ++k) {
        i += dir;
        if (i < 0 || i >= n) break;
        if (!run.msgs[i].file.empty() && (!important || run.msgs[i].kind >= 1)) {
            if (runGoto(i)) return i;
        }
    }
    notice = dir > 0 ? U("No more messages") : U("No previous message");
    return -1;
}

void App::openRunOutput() {
    gActive = true;
    gEditing = false;
    int n = (int)run.output.size();
    gSeenLines = run.output.size();
    if (run.cur >= 0 && run.cur < (int)gParser.msgs.size() && gParser.msgs[run.cur].out >= 0) {
        gSel = gParser.msgs[run.cur].out;
        gFollow = gSel >= n - 1;
    } else {
        gSel = std::max(0, n - 1);
        gFollow = true;
    }
}
