// session.cpp - see session.h
#include "session.h"
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>
#include <thread>
#include <wincrypt.h>

namespace {

unsigned long long nowMs() { return GetTickCount64(); }

std::wstring W(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, 0);
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    return w;
}
std::string N(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, 0);
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr);
    return s;
}
std::string upper(std::string s) {
    for (auto& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}
bool isDirU(const std::string& p) {
    DWORD a = GetFileAttributesW(W(p).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// ------------------------------------------------------------ passwords (DPAPI, this Windows user)
std::string hexOf(const unsigned char* d, size_t n) {
    static const char* h = "0123456789abcdef";
    std::string o;
    for (size_t i = 0; i < n; ++i) {
        o += h[d[i] >> 4];
        o += h[d[i] & 15];
    }
    return o;
}
std::string protect(const std::string& s) {
    DATA_BLOB in{(DWORD)s.size(), (BYTE*)s.data()}, out{};
    if (!CryptProtectData(&in, L"RetroWrite", nullptr, nullptr, nullptr, 0, &out)) return "";
    std::string r = hexOf(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return r;
}
std::string unprotect(const std::string& hex) {
    std::string b;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) b += (char)std::stoi(hex.substr(i, 2), nullptr, 16);
    DATA_BLOB in{(DWORD)b.size(), (BYTE*)b.data()}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &out)) return "";
    std::string r((const char*)out.pbData, out.cbData);
    LocalFree(out.pbData);
    return r;
}

// ------------------------------------------------------------ ANSI music (BASIC PLAY strings)
class Music {
public:
    ~Music() {
        {
            std::lock_guard<std::mutex> g(mu);
            quit = true;
        }
        cv.notify_all();
        if (th.joinable()) th.join();
    }
    void play(const std::string& mml) {
        {
            std::lock_guard<std::mutex> g(mu);
            if (q.size() < 16) q.push_back(mml);
            if (!th.joinable()) th = std::thread([this] { run(); });
        }
        cv.notify_all();
    }
    void stop() {
        std::lock_guard<std::mutex> g(mu);
        q.clear();
        abort = true;
    }

private:
    std::mutex mu;
    std::condition_variable cv;
    std::deque<std::string> q;
    std::thread th;
    bool quit = false;
    std::atomic<bool> abort{false};
    void run() {
        for (;;) {
            std::string s;
            {
                std::unique_lock<std::mutex> g(mu);
                cv.wait(g, [this] { return quit || !q.empty(); });
                if (quit) return;
                s = q.front();
                q.pop_front();
                abort = false;
            }
            playOne(s);
        }
    }
    void playOne(const std::string& s0) {
        std::string s = upper(s0);
        int tempo = 120, len = 4, oct = 4, style = 0;  // style 0 normal 7/8, 1 legato, 2 staccato 3/4
        size_t i = 0;
        auto num = [&](int def) {
            if (i >= s.size() || !std::isdigit((unsigned char)s[i])) return def;
            int v = 0;
            while (i < s.size() && std::isdigit((unsigned char)s[i])) v = v * 10 + (s[i++] - '0');
            return v;
        };
        auto tone = [&](int idx, int l, bool dotted) {  // idx: semitones from C0; -1 rest
            if (l <= 0) l = 1;
            double ms = 240000.0 / (tempo * l);
            if (dotted) ms *= 1.5;
            int on = idx < 0 ? 0 : (int)(style == 1 ? ms : style == 2 ? ms * 0.75 : ms * 0.875);
            if (on > 0) {
                double f = 440.0 * std::pow(2.0, (idx - 57) / 12.0);
                if (f >= 37 && f <= 32767 && !abort) Beep((DWORD)f, (DWORD)on);
            }
            int rest = (int)ms - on;
            if (rest > 0 && !abort) Sleep((DWORD)rest);
        };
        static const int semi[7] = {9, 11, 0, 2, 4, 5, 7};  // A B C D E F G
        while (i < s.size() && !abort) {
            char c = s[i++];
            if (c >= 'A' && c <= 'G') {
                int idx = oct * 12 + semi[c - 'A'];
                if (i < s.size() && (s[i] == '#' || s[i] == '+')) { ++idx; ++i; }
                else if (i < s.size() && s[i] == '-') { --idx; ++i; }
                int l = num(len);
                bool dot = false;
                while (i < s.size() && s[i] == '.') { dot = true; ++i; }
                tone(idx, l, dot);
            } else if (c == 'P' || c == 'R') {
                int l = num(len);
                bool dot = false;
                while (i < s.size() && s[i] == '.') { dot = true; ++i; }
                tone(-1, l, dot);
            } else if (c == 'N') {
                int n = num(0);
                tone(n == 0 ? -1 : n - 1, len, false);
            } else if (c == 'O') {
                oct = std::clamp(num(4), 0, 6);
            } else if (c == '<') {
                oct = std::max(0, oct - 1);
            } else if (c == '>') {
                oct = std::min(6, oct + 1);
            } else if (c == 'L') {
                len = std::clamp(num(4), 1, 64);
            } else if (c == 'T') {
                tempo = std::clamp(num(120), 32, 255);
            } else if (c == 'M' && i < s.size()) {
                char m = s[i++];
                if (m == 'N') style = 0;
                else if (m == 'L') style = 1;
                else if (m == 'S') style = 2;
            }
        }
    }
};
Music& music() {
    static Music m;
    return m;
}

// ------------------------------------------------------------ the wake-up ticker
std::atomic<bool> gTickerOn{false};
std::atomic<void*> gWnd{nullptr};
void tickerLoop() {
    for (;;) {
        Sleep(50);
        if (gTickerOn) {
            HWND h = (HWND)gWnd.load();
            if (h) InvalidateRect(h, nullptr, FALSE);
        }
    }
}

std::string knownDir(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::string r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = N(p);
    if (p) CoTaskMemFree(p);
    return r;
}

const char* kDefaultFon =
    "; QModem dialing directory (RetroWrite). One [Name] section per entry.\r\n"
    "; Type = Telnet, Raw, Modem (Address = phone number) or Serial (Address = COM port)\r\n"
    "; These are public Telnet BBSes and systems that were up when this list was made;\r\n"
    "; addresses change - edit or delete entries with E and Del in the dialing directory.\r\n"
    "\r\n"
    "[Vertrauen (Synchronet home BBS)]\r\nAddress=vert.synchro.net:23\r\nType=Telnet\r\nEmulation=ANSI\r\nProtocol=Zmodem\r\n\r\n"
    "[Level 29]\r\nAddress=bbs.fozztexx.com:23\r\nType=Telnet\r\nEmulation=ANSI\r\nProtocol=Zmodem\r\n\r\n"
    "[Telehack]\r\nAddress=telehack.com:23\r\nType=Telnet\r\nEmulation=VT100\r\nProtocol=Zmodem\r\n\r\n"
    "[Black Flag (ACiD)]\r\nAddress=blackflag.acid.org:23\r\nType=Telnet\r\nEmulation=ANSI\r\nProtocol=Zmodem\r\n\r\n"
    "[Local modem (example)]\r\nAddress=555-1212\r\nType=Modem\r\nEmulation=ANSI\r\nProtocol=Zmodem\r\n";
// RetroWrite's own boards, when they answer by Telnet (C at the WFC / Call Waiting); open the board
// in one DESQview window and a terminal in another to call it
const char* kLocalBoards =
    "\r\n[This PC: the WWIV board]\r\nAddress=localhost:2323\r\nType=Telnet\r\nEmulation=ANSI\r\nProtocol=Zmodem\r\n"
    "\r\n[This PC: the PCBoard board]\r\nAddress=localhost:2324\r\nType=Telnet\r\nEmulation=ANSI\r\nProtocol=Zmodem\r\n";

}  // namespace

std::string sessionNow() {
    std::time_t t = std::time(nullptr);
    std::tm* lt = std::localtime(&t);
    char b[32] = "";
    if (lt) std::strftime(b, sizeof b, "%m-%d-%Y %H:%M", lt);
    return b;
}

Session& Session::get() {
    static Session s;
    return s;
}

Session::Session() {}
Session::~Session() {
    if (cap) std::fclose(cap);
}

void Session::init(void* hwnd) {
    gWnd = hwnd;
    hwnd_ = hwnd;
    if (inited_) return;
    inited_ = true;
    static std::thread ticker(tickerLoop);
    ticker.detach();
    Phonebook::protect = protect;
    Phonebook::unprotect = unprotect;
    std::string app = knownDir(FOLDERID_RoamingAppData);
    baseDir = app + "\\RetroWrite\\Comm";
    CreateDirectoryW(W(app + "\\RetroWrite").c_str(), nullptr);
    CreateDirectoryW(W(baseDir).c_str(), nullptr);
    scriptDir = baseDir;
    if (!cfg.load(cfgPath())) {
        cfg.path = cfgPath();
        cfg.save();
    }
    std::string err;
    if (!xferExists(fonPath())) {
        FILE* f = xferOpen(fonPath(), "wb");
        if (f) {
            std::fwrite(kDefaultFon, 1, std::strlen(kDefaultFon), f);
            std::fclose(f);
        }
    }
    {   // once: the local boards join the directory (a new one, or one made by an older RetroWrite)
        std::string marker = fonPath() + ".local";
        if (!xferExists(marker)) {
            std::string have;
            if (FILE* f = xferOpen(fonPath(), "rb")) {
                char b[4096];
                size_t n;
                while ((n = std::fread(b, 1, sizeof b, f)) > 0) have.append(b, n);
                std::fclose(f);
            }
            if (have.find("localhost:2323") == std::string::npos) {
                if (FILE* f = xferOpen(fonPath(), "ab")) {
                    std::fwrite(kLocalBoards, 1, std::strlen(kLocalBoards), f);
                    std::fclose(f);
                }
            }
            if (FILE* f = xferOpen(marker, "wb")) std::fclose(f);
        }
    }
    book.load(fonPath(), err);
    std::string ex = scriptDir + "\\EXAMPLE.SCR";
    if (!xferExists(ex)) {
        static const char* kExample =
            "; EXAMPLE.SCR - a log-in script. Put its name in a dialing-directory entry (Script=)\r\n"
            "; and fill in User and Password there; Alt-G runs a script by hand.\r\n"
            "TIMEOUT 30\r\n"
            "WAITFOR \"name\" \"login\" \"handle\"\r\n"
            "IF FAILURE GOTO done\r\n"
            "SEND \"%USER%^M\"\r\n"
            "WAITFOR \"password\"\r\n"
            "IF FAILURE GOTO done\r\n"
            "SEND \"%PASSWORD%^M\"\r\n"
            "MESSAGE \"Logged in to %NAME%\"\r\n"
            ":done\r\n"
            "EXIT\r\n";
        FILE* f = xferOpen(ex, "wb");
        if (f) {
            std::fwrite(kExample, 1, std::strlen(kExample), f);
            std::fclose(f);
        }
    }
    std::string slt = scriptDir + "\\LOGIN.SLT";
    if (!xferExists(slt)) {
        static const char* kSalt =
            "// LOGIN.SLT - a Telix SALT log-in script. Put it in a dialing-directory\r\n"
            "// entry's Script field and fill in User and Password there.\r\n"
            "// Alt-G runs a script by hand. _entry_name, _entry_user and _entry_pass\r\n"
            "// come from the entry being called.\r\n"
            "\r\n"
            "int tries = 3;\r\n"
            "\r\n"
            "main()\r\n"
            "{\r\n"
            "    int t;\r\n"
            "    t = track(\"NO CARRIER\", 0);\r\n"
            "    while (tries > 0) {\r\n"
            "        if (waitfor(\"name\", 30) || waitfor(\"login\", 5)) break;\r\n"
            "        cputs(\"^M\");                 // wake the board up\r\n"
            "        tries = tries - 1;\r\n"
            "    }\r\n"
            "    if (tries == 0) { status_wind(\"No log-in prompt\", 20); return; }\r\n"
            "    cputs(_entry_user); cputs(\"^M\");\r\n"
            "    if (!waitfor(\"password\", 30)) return;\r\n"
            "    cputs(_entry_pass); cputs(\"^M\");\r\n"
            "    if (track_hit(t)) { alarm(1); return; }\r\n"
            "    prints(\"\");\r\n"
            "    printsc(\"*** Logged in to \"); printsc(_entry_name); prints(\" ***\");\r\n"
            "    track_free(t);\r\n"
            "}\r\n";
        FILE* f = xferOpen(slt, "wb");
        if (f) {
            std::fwrite(kSalt, 1, std::strlen(kSalt), f);
            std::fclose(f);
        }
    }
    fac_ = makeWinConnFactory([] {
        HWND h = (HWND)gWnd.load();
        if (h) InvalidateRect(h, nullptr, FALSE);
    });
    term.send = [this](const std::string& s) {
        if (conn && conn->state() == Conn::C_OPEN) conn->write(s);
    };
    term.onText = [this](char32_t c) {
        if (textHook) textHook(c);
        if (!cap) return;
        if (c == U'\n') {
            std::fputs("\r\n", cap);
            return;
        }
        char b[5];
        int n = 0;
        if (c < 0x80) b[n++] = (char)c;
        else if (c < 0x800) { b[n++] = (char)(0xC0 | (c >> 6)); b[n++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { b[n++] = (char)(0xE0 | (c >> 12)); b[n++] = (char)(0x80 | ((c >> 6) & 63)); b[n++] = (char)(0x80 | (c & 63)); }
        else { b[n++] = (char)(0xF0 | (c >> 18)); b[n++] = (char)(0x80 | ((c >> 12) & 63)); b[n++] = (char)(0x80 | ((c >> 6) & 63)); b[n++] = (char)(0x80 | (c & 63)); }
        std::fwrite(b, 1, n, cap);
    };
    term.onMusic = [this](const std::string& m) {
        if (cfg.num("AnsiMusic")) music().play(m);
    };
    term.onBell = [this] {
        if (cfg.num("Beep")) MessageBeep(MB_OK);
    };
    applyConfig();
    term.reset();
    const char* hello = "\x1b[0;1;36mRetroWrite communications\x1b[0m - Alt-D dialing directory, Alt-Z commands\r\n\r\n";
    term.feed(hello);
}

std::string Session::downloadDir() const {
    std::string d = cfg.get("DownloadDir");
    if (d.empty() || !isDirU(d)) d = knownDir(FOLDERID_Downloads);
    if (d.empty()) d = baseDir;
    return d;
}
std::string Session::uploadDir() const {
    std::string d = cfg.get("UploadDir");
    if (d.empty() || !isDirU(d)) d = downloadDir();
    return d;
}

void Session::applyConfig() {
    int e = emuByName(cfg.get("Emulation"));
    if (phase != ONLINE && e >= 0) term.setEmu(e);
    term.lineWrap = cfg.num("LineWrap") != 0;
    term.music = cfg.num("AnsiMusic") != 0;
    term.iceColors = cfg.num("IceColors") != 0;
    term.backspaceDel = cfg.num("BackspaceDel") != 0;
    term.newlineMode = cfg.num("CrLf") != 0;
    term.maxBack = (size_t)std::max(100, cfg.num("Scrollback"));
    localEcho = cfg.num("LocalEcho") != 0;
    autoZ = cfg.num("AutoZmodem") != 0;
}
void Session::saveConfig() {
    cfg.path = cfgPath();
    cfg.save();
}
void Session::savePhonebook() {
    std::string err;
    book.path = fonPath();
    if (!book.save(err)) say(err);
}

void Session::say(const std::string& m) {
    status = m;
    statusAt = nowMs();
}

void Session::log(const std::string& m) {
    if (!cfg.num("Log")) return;
    std::string p = cfg.get("LogFile");
    if (p.empty()) return;
    if (p.find('\\') == std::string::npos && p.find(':') == std::string::npos) p = baseDir + "\\" + p;
    FILE* f = xferOpen(p, "ab");
    if (!f) return;
    std::string line = sessionNow() + "  " + m + "\r\n";
    std::fwrite(line.data(), 1, line.size(), f);
    std::fclose(f);
}

std::string Session::elapsed() const {
    if (phase != ONLINE) return "00:00:00";
    unsigned long long s = (nowMs() - onlineSince) / 1000;
    char b[16];
    std::snprintf(b, sizeof b, "%02llu:%02llu:%02llu", s / 3600, s / 60 % 60, s % 60);
    return b;
}

int Session::cps() const {
    if (!xfer) return 0;
    unsigned long long ms = nowMs() - xferStart;
    if (ms < 500) return 0;
    uint64_t b = xfer->st.bytes > xfer->st.start ? xfer->st.bytes - xfer->st.start : 0;
    return (int)(b * 1000 / ms);
}

void Session::resize(int cols, int rows) {
    if (cols == term.cols && rows == term.rows) return;
    term.resize(cols, rows);
    if (conn) conn->setWindowSize(cols, rows);
}

void Session::setEmulation(int emu) {
    term.setEmu(emu);
    if (conn) conn->setTermType(emu == EM_ANSI ? "ANSI" : emu == EM_TTY ? "DUMB" : emuName(emu));
}

// ------------------------------------------------------------ dialing
bool Session::dial(int i) {
    if (i < 0 || i >= (int)book.entries.size()) return false;
    if (phase != OFFLINE) hangup();
    entry = i;
    const DialEntry& e = book.entries[i];
    connName = e.name;
    connAddr = e.address;
    connType = e.type;
    attempt = 0;
    maxAttempts = std::max(1, cfg.num("RedialTries"));
    int em = emuByName(e.emulation);
    if (em >= 0) setEmulation(em);
    startAttempt();
    return true;
}

bool Session::dialAddress(const std::string& a, const std::string& type) {
    if (a.empty()) return false;
    if (phase != OFFLINE) hangup();
    entry = -1;
    connName = a;
    connAddr = a;
    connType = type;
    attempt = 0;
    maxAttempts = 1;
    startAttempt();
    return true;
}

bool Session::dialQueue() {
    queue.clear();
    for (int i = 0; i < (int)book.entries.size(); ++i)
        if (book.entries[i].tagged) queue.push_back(i);
    if (queue.empty()) return false;
    int first = queue.front();
    queue.erase(queue.begin());
    dial(first);
    maxAttempts = std::max(1, cfg.num("RedialTries"));
    return true;
}

void Session::startAttempt() {
    ++attempt;
    lastError.clear();
    modemBuf.clear();
    modemConnect.clear();
    dialState_ = 0;
    conn.reset();
    std::string t = upper(connType);
    phaseSince = nowMs();
    if (t == "MODEM") {
        int baud = entry >= 0 && book.entries[entry].baud ? book.entries[entry].baud : std::max(300, cfg.num("ModemBaud"));
        conn.reset(fac_.serial(cfg.get("ModemPort"), baud));
        if (conn->state() == Conn::C_FAILED) {
            dialFailed(conn->error());
            return;
        }
        phase = MODEM_INIT;
        modemSay(cfg.get("InitString"));
        say("Initializing modem on " + cfg.get("ModemPort"));
    } else if (t == "SERIAL") {
        int baud = entry >= 0 && book.entries[entry].baud ? book.entries[entry].baud : std::max(300, cfg.num("ModemBaud"));
        conn.reset(fac_.serial(connAddr.empty() ? cfg.get("ModemPort") : connAddr, baud));
        if (conn->state() == Conn::C_FAILED) {
            dialFailed(conn->error());
            return;
        }
        connected();
    } else {
        std::string host;
        int port = 23;
        if (!splitAddress(connAddr, host, port)) {
            dialFailed("Bad address: " + connAddr);
            return;
        }
        conn.reset(fac_.tcp(host, port, t != "RAW"));
        conn->setWindowSize(term.cols, term.rows);
        conn->setTermType(term.emu == EM_ANSI ? "ANSI" : term.emu == EM_TTY ? "DUMB" : emuName(term.emu));
        phase = CONNECTING;
        say("Connecting to " + host + (port != 23 ? ":" + std::to_string(port) : std::string()));
    }
    startTicker();
}

void Session::modemSay(const std::string& s) {
    if (!conn) return;
    std::string c = scriptControls(s);
    std::string out;
    for (char ch : c) {
        if (ch == '~') {
            if (!out.empty()) conn->write(out);
            out.clear();
            Sleep(500);
        } else {
            out += ch;
        }
    }
    if (!out.empty()) conn->write(out);
}

void Session::connected() {
    phase = ONLINE;
    onlineSince = nowMs();
    dialState_ = 1;
    queue.clear();
    if (entry >= 0) {
        DialEntry& e = book.entries[entry];
        ++e.calls;
        e.lastCall = sessionNow();
        e.tagged = false;
        savePhonebook();
    }
    say("Connected to " + connName + (modemConnect.empty() ? "" : " (" + modemConnect + ")"));
    log("Connected to " + connName + " (" + connAddr + ")");
    zdet.reset();
    if (entry >= 0 && !book.entries[entry].script.empty() && !scriptRunning()) {
        std::string err;
        std::string p = book.entries[entry].script;
        if (p.find('\\') == std::string::npos && p.find(':') == std::string::npos) p = scriptDir + "\\" + p;
        if (!runScript(p, err)) say(err);
    }
}

void Session::dialFailed(const std::string& why) {
    lastError = why;
    log("Call to " + connName + " failed: " + why);
    if (conn) conn->close();
    conn.reset();
    if (attempt < maxAttempts || !queue.empty()) {
        phase = REDIAL_WAIT;
        phaseSince = nowMs();
        say(why + " - redialing in " + cfg.get("RedialDelay") + "s (Esc stops)");
        return;
    }
    phase = OFFLINE;
    dialState_ = -1;
    say(why);
}

void Session::cancelDial() {
    if (!dialing()) return;
    queue.clear();
    if (conn) {
        if (phase == MODEM_DIAL) conn->write("\r");
        conn->close();
    }
    conn.reset();
    phase = OFFLINE;
    dialState_ = -1;
    say("Dialing cancelled");
}

void Session::disconnected(const std::string& why) {
    bool was = phase == ONLINE || phase == HOST_WAIT;
    if (xfer && !xfer->done) xfer->cancel();
    if (conn) conn->close();
    conn.reset();
    if (was) {
        log("Disconnected from " + connName + " after " + elapsed());
        term.feed("\r\n\x1b[0;1;33m*** " + why + " ***\x1b[0m\r\n");
    }
    phase = OFFLINE;
    music().stop();
    scriptStop("Disconnected");
    say(why);
}

void Session::hangup() {
    if (dialing()) {
        cancelDial();
        return;
    }
    if (!conn) {
        phase = OFFLINE;
        return;
    }
    if (conn->isSerial() && upper(connType) == "MODEM") {
        conn->dropDtr();
        if (conn->carrier()) modemSay(cfg.get("HangupString"));
    }
    disconnected("Disconnected");
}

bool Session::hostMode() {
    if (phase != OFFLINE) hangup();
    int port = std::max(1, cfg.num("HostPort"));
    conn.reset(fac_.listen(port));
    entry = -1;
    connName = "Host mode";
    connAddr = "port " + std::to_string(port);
    connType = "Host";
    phase = HOST_WAIT;
    phaseSince = nowMs();
    say("Host mode: waiting for a caller on port " + std::to_string(port) + " (Esc ends)");
    startTicker();
    return true;
}

void Session::startTicker() { gTickerOn = true; }

// ------------------------------------------------------------ data
void Session::send(const std::string& b) {
    if (!conn || conn->state() != Conn::C_OPEN || b.empty()) return;
    if (xfer && !xfer->done) return;  // the transfer owns the line
    conn->write(b);
    if (localEcho) term.feed(b == "\r" ? std::string("\r\n") : b);
}

void Session::typeChar(char32_t c) { send(term.charBytes(c)); }

bool Session::key(int vk, bool shift, bool ctrl, bool alt) {
    std::string b = term.keyBytes(vk, shift, ctrl, alt);
    if (b.empty()) return false;
    send(b);
    return true;
}

void Session::feedIn(const std::string& data) {
    if (data.empty()) return;
    if (xfer && !xfer->done) {
        xfer->feed(data.data(), data.size());
        return;
    }
    if (phase == MODEM_INIT || phase == MODEM_DIAL) {
        modemBuf += data;
        term.feed(data);  // the modem's answers show on the screen, as they did
        std::string u = upper(modemBuf);
        if (phase == MODEM_INIT && u.find("OK") != std::string::npos) {
            modemBuf.clear();
            phase = MODEM_DIAL;
            phaseSince = nowMs();
            modemSay(cfg.get("DialPrefix") + connAddr + cfg.get("DialSuffix"));
            say("Dialing " + connName + " (" + connAddr + ")  attempt " + std::to_string(attempt));
            return;
        }
        if (phase == MODEM_DIAL) {
            std::string cs = upper(cfg.get("ConnectString"));
            size_t at = cs.empty() ? std::string::npos : u.find(cs);
            if (at != std::string::npos) {
                size_t e = u.find_first_of("\r\n", at);
                if (e != std::string::npos) {
                    modemConnect = trimRight(modemBuf.substr(at, e - at));
                    connected();
                }
                return;
            }
            std::string fails = upper(cfg.get("FailStrings"));
            size_t s = 0;
            while (s <= fails.size()) {
                size_t e = fails.find('|', s);
                if (e == std::string::npos) e = fails.size();
                std::string f = fails.substr(s, e - s);
                if (!f.empty() && u.find(f) != std::string::npos) {
                    dialFailed(f);
                    return;
                }
                s = e + 1;
            }
        }
        return;
    }
    // Zmodem auto start
    if (autoZ) {
        for (char c : data) {
            int z = zdet.feed((unsigned char)c);
            if (z == 1) {
                term.feed(data);
                std::string err;
                if (download(XP_ZMODEM, "", err)) say("Zmodem download started");
                return;
            }
            if (z == 2) zmodemUploadAsked = true;
        }
    }
    term.feed(data);
    if (script.running()) script.feed(data.data(), data.size());
    if (salt.running()) salt.feed(data.data(), data.size());
    for (char c : data) {
        if (c == '\n') rxLine.clear();
        else if (rxLine.size() < 512) rxLine += c;
    }
}

std::string Session::trimRight(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
    return s;
}

void Session::poll() {
    unsigned long long now = nowMs();
    int ms = lastPoll_ ? (int)std::min<unsigned long long>(now - lastPoll_, 1000) : 0;
    lastPoll_ = now;
    if (conn) {
        std::string data = conn->read();
        if (!data.empty()) feedIn(data);
        Conn::State st = conn ? conn->state() : Conn::C_CLOSED;
        if (phase == CONNECTING) {
            if (st == Conn::C_OPEN) connected();
            else if (st == Conn::C_FAILED || st == Conn::C_CLOSED) dialFailed(conn->error().empty() ? "No connection" : conn->error());
        } else if (phase == HOST_WAIT) {
            if (st == Conn::C_OPEN) {
                connName = "Caller " + conn->peer();
                connAddr = conn->peer();
                connected();
                std::string greet = "\r\nRetroWrite host mode. Connected " + sessionNow() + "\r\n";
                conn->write(greet);
            } else if (st == Conn::C_FAILED) {
                phase = OFFLINE;
                say("Host mode: " + conn->error());
                conn.reset();
            }
        } else if (phase == MODEM_INIT && now - phaseSince > 4000) {
            // no OK: dial anyway
            phase = MODEM_DIAL;
            phaseSince = now;
            modemSay(cfg.get("DialPrefix") + connAddr + cfg.get("DialSuffix"));
            say("Dialing " + connName + " (" + connAddr + ")  attempt " + std::to_string(attempt));
        } else if (phase == MODEM_DIAL && now - phaseSince > (unsigned long long)std::max(10, cfg.num("DialTimeout")) * 1000) {
            conn->write("\r");  // stop the modem
            dialFailed("No answer");
        } else if (phase == ONLINE) {
            if (st == Conn::C_CLOSED || st == Conn::C_FAILED) disconnected("NO CARRIER");
            else if (conn->isSerial() && upper(connType) == "MODEM" && !conn->carrier() && now - onlineSince > 3000)
                disconnected("NO CARRIER");
        }
    }
    if (phase == REDIAL_WAIT && now - phaseSince > (unsigned long long)std::max(1, cfg.num("RedialDelay")) * 1000) {
        if (attempt >= maxAttempts && !queue.empty()) {
            int next = queue.front();
            queue.erase(queue.begin());
            int keepMax = maxAttempts;
            dial(next);
            maxAttempts = keepMax;
        } else {
            startAttempt();
        }
    }
    // transfers
    if (xfer) {
        if (!xfer->done) {
            xfer->tick(ms);
            for (int i = 0; i < 64 && !xfer->done && xfer->wantsPump() && conn && conn->pending() < 262144; ++i) xfer->pump();
        }
        if (xfer->done && xferState_ == 0) endXfer();
    }
    if (script.running()) script.tick(ms);
    salt.tick(ms);
    if (script.waitingForAnswer() && !askPending) {
        // ASK came through scriptAsk
    }
    gTickerOn = phase != OFFLINE || (xfer && !xfer->done) || scriptRunning();
}

// ------------------------------------------------------------ transfers
bool Session::upload(int proto, const std::vector<std::string>& files, std::string& err) {
    if (!conn || conn->state() != Conn::C_OPEN) {
        err = "Not connected";
        return false;
    }
    if (files.empty()) {
        err = "No files";
        return false;
    }
    for (const std::string& f : files)
        if (!xferExists(f)) {
            err = "File not found: " + f;
            return false;
        }
    xfer = makeTransfer(proto, true);
    xfer->files = files;
    xfer->asciiLineDelay = cfg.num("AsciiLineDelay");
    xfer->asciiCharDelay = cfg.num("AsciiCharDelay");
    xfer->send = [this](const std::string& s) {
        if (conn) conn->write(s);
    };
    xferStart = nowMs();
    xferShow = true;
    xferState_ = 0;
    zmodemUploadAsked = false;
    conn->setTransferMode(true);
    xfer->start();
    log(std::string("Upload (") + protoName(proto) + ") " + files.front() + (files.size() > 1 ? " and more" : ""));
    startTicker();
    return true;
}

bool Session::download(int proto, const std::string& name, std::string& err) {
    if (!conn || conn->state() != Conn::C_OPEN) {
        err = "Not connected";
        return false;
    }
    xfer = makeTransfer(proto, false);
    xfer->dir = downloadDir();
    xfer->rxName = name;
    xfer->resume = cfg.num("ZmodemResume") != 0;
    xfer->send = [this](const std::string& s) {
        if (conn) conn->write(s);
    };
    xferStart = nowMs();
    xferShow = true;
    xferState_ = 0;
    conn->setTransferMode(true);
    xfer->start();
    log(std::string("Download (") + protoName(proto) + ")" + (name.empty() ? "" : " " + name));
    startTicker();
    return true;
}

void Session::endXfer() {
    xferState_ = xfer->ok ? 1 : -1;
    if (conn) conn->setTransferMode(false);
    std::string what = xfer->sending ? "Upload" : "Download";
    if (xfer->ok) {
        std::string files;
        if (!xfer->sending)
            for (const std::string& r : xfer->received) files += " " + xferBaseName(r);
        say(what + " complete" + files);
        log(what + " complete" + files);
    } else {
        say(what + " failed: " + xfer->st.message);
        log(what + " failed: " + xfer->st.message);
    }
    MessageBeep(xfer->ok ? MB_OK : MB_ICONEXCLAMATION);
    zdet.reset();
}

void Session::cancelXfer() {
    if (xfer && !xfer->done) xfer->cancel();
}

// ------------------------------------------------------------ capture, scripts
bool Session::captureOn(const std::string& p0, std::string& err) {
    captureOff();
    std::string p = p0.empty() ? cfg.get("CaptureFile") : p0;
    if (p.find('\\') == std::string::npos && p.find(':') == std::string::npos) p = downloadDir() + "\\" + p;
    cap = xferOpen(p, "ab");
    if (!cap) {
        err = "Cannot open " + p;
        return false;
    }
    capPath = p;
    say("Capture on: " + p);
    return true;
}
void Session::captureOff() {
    if (!cap) return;
    std::fclose(cap);
    cap = nullptr;
    say("Capture closed: " + capPath);
}

bool Session::runScript(const std::string& p0, std::string& err) {
    std::string p = p0;
    if (p.find('\\') == std::string::npos && p.find(':') == std::string::npos) p = scriptDir + "\\" + p;
    if (xferBaseName(p).find('.') == std::string::npos) p += xferExists(p + ".SLT") && !xferExists(p + ".SCR") ? ".SLT" : ".SCR";
    FILE* f = xferOpen(p, "rb");
    if (!f) {
        err = "Script not found: " + p;
        return false;
    }
    std::string text;
    char buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);
    scriptStop("Stopped");
    std::string ext = p.size() > 4 ? upper(p.substr(p.size() - 4)) : "";
    if (ext == ".SLT") {
        // Telix's SALT: the dialing-directory entry as Telix's system variables
        if (!salt.load(text, xferBaseName(p), err)) return false;
        salt.vars.clear();
        salt.vars["_entry_name"] = entry >= 0 ? book.entries[entry].name : connName;
        salt.vars["_entry_num"] = entry >= 0 ? std::to_string(entry + 1) : "";
        salt.vars["_entry_user"] = entry >= 0 ? book.entries[entry].user : "";
        salt.vars["_entry_pass"] = entry >= 0 ? book.entries[entry].password : "";
        salt.vars["_entry_addr"] = connAddr;
        salt.start(rxLine);
        startTicker();
        return true;
    }
    if (!script.load(text, xferBaseName(p), err)) return false;
    script.vars["ADDRESS"] = connAddr;
    if (entry >= 0) {
        script.vars["NAME"] = book.entries[entry].name;
        script.vars["USER"] = book.entries[entry].user;
        script.vars["PASSWORD"] = book.entries[entry].password;
    }
    script.start();
    startTicker();
    return true;
}

// ------------------------------------------------------------ ScriptHost
void Session::scriptSend(const std::string& b) {
    if (conn && conn->state() == Conn::C_OPEN) conn->write(b);
}
void Session::scriptDisplay(const std::string& t) { term.feed(t); }
void Session::scriptMessage(const std::string& t) { say(t); }
bool Session::scriptDial(const std::string& what) {
    // a dialing-directory entry by number (SALT's dial("3"))
    if (!what.empty() && what.find_first_not_of("0123456789") == std::string::npos) {
        int n = std::atoi(what.c_str());
        if (n >= 1 && n <= (int)book.entries.size()) return dial(n - 1);
    }
    for (int i = 0; i < (int)book.entries.size(); ++i)
        if (upper(book.entries[i].name) == upper(what)) return dial(i);
    return dialAddress(what);
}
int Session::scriptDialState() { return dialState_; }
void Session::scriptHangup() { hangup(); }
bool Session::scriptTransfer(int proto, bool up, const std::vector<std::string>& files) {
    std::string err;
    std::vector<std::string> full;
    for (std::string f : files) {
        if (f.find('\\') == std::string::npos && f.find(':') == std::string::npos) f = uploadDir() + "\\" + f;
        full.push_back(f);
    }
    bool ok = up ? upload(proto, full, err) : download(proto, files.empty() ? "" : files[0], err);
    if (!ok) say(err);
    return ok;
}
int Session::scriptTransferState() { return xfer && !xfer->done ? 0 : xferState_; }
void Session::scriptCapture(bool on, const std::string& file) {
    std::string err;
    if (on) {
        if (!captureOn(file, err)) say(err);
    } else {
        captureOff();
    }
}
void Session::scriptEmulation(int emu) { setEmulation(emu); }
void Session::scriptBeep() { MessageBeep(MB_OK); }
void Session::scriptClear() { term.clear(); }
void Session::scriptAsk(const std::string& prompt, bool pw) {
    askPending = true;
    askPrompt = prompt;
    askPassword = pw;
}
void Session::scriptLog(const std::string& t) { log(t); }
bool Session::scriptConnected() { return phase == ONLINE; }
std::string Session::scriptLoad(const std::string& name, bool& ok) {
    std::string p = name;
    if (p.find('.') == std::string::npos) p += ".SCR";
    if (p.find('\\') == std::string::npos && p.find(':') == std::string::npos) p = scriptDir + "\\" + p;
    FILE* f = xferOpen(p, "rb");
    ok = f != nullptr;
    std::string text;
    if (!f) return text;
    char buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);
    return text;
}
