// test_xfer.cpp - file transfer protocols against lrzsz (sz/rz/sx/rx/sb/rb) and gkermit, and
// against themselves over a noisy line; plus terminal emulator checks. Linux only.
#include <fcntl.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <pty.h>
#include <termios.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>
#include "terminal.h"
#include "xfer.h"

static int fails = 0, checks = 0;
#define CHECK(c, m)                                   \
    do {                                              \
        ++checks;                                     \
        if (!(c)) {                                   \
            ++fails;                                  \
            std::printf("FAIL: %s (line %d)\n", m, __LINE__); \
        }                                             \
    } while (0)

static std::string readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
static void writeFile(const std::string& p, const std::string& d) {
    std::ofstream f(p, std::ios::binary);
    f << d;
}
static std::string randomData(size_t n, unsigned seed) {
    std::mt19937 rng(seed);
    std::string s(n, '\0');
    for (auto& c : s) c = (char)(rng() & 0xFF);
    // plenty of the bytes protocols must escape
    for (size_t i = 0; i < n; i += 97) s[i] = "\x18\x11\x13\x10\x0d\x8d\x90\x91\x93\xff\x01\x7f"[i % 12];
    return s;
}
static long long nowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// run our transfer against a child process (its stdin/stdout are the line)
static bool runWithChild(Transfer& t, const std::vector<std::string>& argv, const std::string& cwd, int timeoutSec = 60,
                         bool usePty = false) {
    int toChild[2], fromChild[2];
    int master = -1, slave = -1;
    if (usePty) {
        if (openpty(&master, &slave, nullptr, nullptr, nullptr) != 0) return false;
        termios tio;
        tcgetattr(slave, &tio);
        cfmakeraw(&tio);
        tcsetattr(slave, TCSANOW, &tio);
        toChild[0] = slave;
        toChild[1] = master;
        fromChild[0] = dup(master);
        fromChild[1] = slave;
    } else if (pipe(toChild) || pipe(fromChild)) return false;
    pid_t pid = fork();
    if (pid == 0) {
        if (usePty) setsid();
        dup2(toChild[0], 0);
        dup2(fromChild[1], 1);
        int devnull = open("/dev/null", O_WRONLY);
        dup2(devnull, 2);
        close(toChild[1]);
        close(fromChild[0]);
        if (chdir(cwd.c_str()) != 0) _exit(127);
        std::vector<char*> a;
        for (auto& s : argv) a.push_back(const_cast<char*>(s.c_str()));
        a.push_back(nullptr);
        execvp(a[0], a.data());
        _exit(127);
    }
    if (usePty) close(slave);
    else {
        close(toChild[0]);
        close(fromChild[1]);
    }
    int wfd = toChild[1], rfd = fromChild[0];
    fcntl(rfd, F_SETFL, O_NONBLOCK);
    std::string outq;
    static bool dbg = getenv("XDEBUG") != nullptr;
    t.send = [&](const std::string& s) {
        if (dbg) std::printf(">> %s\n", s.substr(0, 120).c_str());
        outq += s;
    };
    t.start();
    long long last = nowMs(), t0 = last;
    bool childDone = false;
    while (!t.done) {
        if (nowMs() - t0 > timeoutSec * 1000) {
            std::printf("  (timeout)\n");
            break;
        }
        if (outq.size() < 65536 && t.wantsPump()) t.pump();
        fd_set rs, ws;
        FD_ZERO(&rs);
        FD_ZERO(&ws);
        FD_SET(rfd, &rs);
        if (!outq.empty()) FD_SET(wfd, &ws);
        timeval tv{0, 20000};
        select(std::max(rfd, wfd) + 1, &rs, &ws, nullptr, &tv);
        if (FD_ISSET(rfd, &rs)) {
            char buf[16384];
            ssize_t n = read(rfd, buf, sizeof buf);
            if (n > 0) {
                if (dbg) std::printf("<< %s\n", std::string(buf, std::min<ssize_t>(n, 120)).c_str());
                t.feed(buf, (size_t)n);
            } else if (n == 0) childDone = true;
        }
        if (!outq.empty() && FD_ISSET(wfd, &ws)) {
            ssize_t n = write(wfd, outq.data(), std::min<size_t>(outq.size(), 16384));
            if (n > 0) outq.erase(0, (size_t)n);
        }
        long long now = nowMs();
        t.tick((int)(now - last));
        last = now;
        if (childDone && !t.done) {
            // give the transfer a moment to notice
            static int grace = 0;
            if (++grace > 100) break;
        }
    }
    // flush the last bytes (ZFIN / OO / final ACK) to the child
    long long fl = nowMs();
    while (!outq.empty() && nowMs() - fl < 2000) {
        ssize_t n = write(wfd, outq.data(), outq.size());
        if (n > 0) outq.erase(0, (size_t)n);
        else usleep(1000);
    }
    close(wfd);
    int status = 0;
    long long w0 = nowMs();
    while (waitpid(pid, &status, WNOHANG) == 0) {
        // drain the child so it can finish
        char buf[4096];
        ssize_t n = read(rfd, buf, sizeof buf);
        (void)n;
        if (nowMs() - w0 > 5000) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            break;
        }
        usleep(2000);
    }
    close(rfd);
    return t.ok;
}

// two of our transfers talking to each other; noise flips one byte every `noiseEvery` bytes
static bool runPair(Transfer& a, Transfer& b, int noiseEvery, int timeoutSec = 60, size_t dropAt = 0) {
    std::string ab, ba;
    size_t sentAB = 0;
    std::mt19937 rng(7);
    a.send = [&](const std::string& s) { ab += s; };
    b.send = [&](const std::string& s) { ba += s; };
    a.start();
    b.start();
    long long t0 = nowMs();
    int sim = 0;
    while (!(a.done && b.done)) {
        if (nowMs() - t0 > timeoutSec * 1000) {
            std::printf("  (pair timeout: a %d b %d)\n", a.done, b.done);
            return false;
        }
        if (ab.size() < 65536 && a.wantsPump()) a.pump();
        if (ba.size() < 65536 && b.wantsPump()) b.pump();
        // deliver in chunks, with noise
        auto deliver = [&](std::string& q, Transfer& to, bool forward) {
            if (q.empty()) return;
            size_t n = std::min<size_t>(q.size(), 4096);
            std::string chunk = q.substr(0, n);
            q.erase(0, n);
            if (noiseEvery > 0)
                for (auto& c : chunk)
                    if ((int)(rng() % (unsigned)noiseEvery) == 0) c ^= (char)(1 << (rng() % 8));
            if (forward && dropAt && sentAB < dropAt && sentAB + n >= dropAt) chunk.resize(dropAt - sentAB);
            if (forward) sentAB += n;
            if (!to.done) to.feed(chunk.data(), chunk.size());
        };
        deliver(ab, b, true);
        deliver(ba, a, false);
        // simulated time: 10 ms per round, faster when idle
        sim += 10;
        a.tick(ab.empty() && ba.empty() ? 200 : 10);
        b.tick(ab.empty() && ba.empty() ? 200 : 10);
    }
    (void)sim;
    return a.ok && b.ok;
}

static std::string tmpDir(const char* name) {
    std::string d = std::string("/tmp/claude-0/xfer-") + name;
    std::string cmd = "rm -rf '" + d + "' && mkdir -p '" + d + "'";
    if (system(cmd.c_str()) != 0) std::printf("mkdir failed\n");
    return d;
}

static void testZmodemReceive() {
    std::printf("Zmodem receive from sz\n");
    std::string src = tmpDir("zr-src"), dst = tmpDir("zr-dst");
    std::string data = randomData(300000, 1), data2 = randomData(5000, 2);
    writeFile(src + "/alpha.bin", data);
    writeFile(src + "/beta.txt", data2);
    auto t = makeTransfer(XP_ZMODEM, false);
    t->dir = dst;
    bool ok = runWithChild(*t, {"sz", "-q", "alpha.bin", "beta.txt"}, src);
    CHECK(ok, "zmodem receive finished ok");
    CHECK(readFile(dst + "/alpha.bin") == data, "alpha.bin identical");
    CHECK(readFile(dst + "/beta.txt") == data2, "beta.txt identical");
    CHECK(t->received.size() == 2, "two files received");
}

static void testZmodemResume() {
    std::printf("Zmodem resume of a partial file\n");
    std::string src = tmpDir("zres-src"), dst = tmpDir("zres-dst");
    std::string data = randomData(200000, 3);
    writeFile(src + "/big.dat", data);
    writeFile(dst + "/big.dat", data.substr(0, 77777));
    auto t = makeTransfer(XP_ZMODEM, false);
    t->dir = dst;
    t->resume = true;
    bool ok = runWithChild(*t, {"sz", "-q", "big.dat"}, src);
    CHECK(ok, "resume finished ok");
    CHECK(readFile(dst + "/big.dat") == data, "resumed file identical");
    CHECK(t->st.start == 77777, "resumed at the partial size");
}

static void testZmodemSend() {
    std::printf("Zmodem send to rz\n");
    std::string src = tmpDir("zs-src"), dst = tmpDir("zs-dst");
    std::string data = randomData(250000, 4), data2 = randomData(10, 5);
    writeFile(src + "/one.bin", data);
    writeFile(src + "/two.bin", data2);
    auto t = makeTransfer(XP_ZMODEM, true);
    t->files = {src + "/one.bin", src + "/two.bin"};
    bool ok = runWithChild(*t, {"rz", "-q", "-y"}, dst);
    CHECK(ok, "zmodem send finished ok");
    CHECK(readFile(dst + "/one.bin") == data, "one.bin arrived intact");
    CHECK(readFile(dst + "/two.bin") == data2, "two.bin arrived intact");
}

static void testZmodemSendWindowed() {
    std::printf("Zmodem send to rz with a small receive buffer (ZCRCW mode)\n");
    std::string src = tmpDir("zw-src"), dst = tmpDir("zw-dst");
    std::string data = randomData(40000, 6);
    writeFile(src + "/w.bin", data);
    auto t = makeTransfer(XP_ZMODEM, true);
    t->files = {src + "/w.bin"};
    bool ok = runWithChild(*t, {"rz", "-q", "-y", "-B", "2048"}, dst);
    CHECK(ok, "windowed send finished ok");
    CHECK(readFile(dst + "/w.bin") == data, "w.bin arrived intact");
}

static void testXmodem() {
    std::printf("Xmodem-CRC receive from sx, Xmodem-1K send to rx\n");
    std::string src = tmpDir("x-src"), dst = tmpDir("x-dst");
    std::string data = randomData(30000, 7);
    writeFile(src + "/x.bin", data);
    auto r = makeTransfer(XP_XMODEM_CRC, false);
    r->dir = dst;
    r->rxName = "x.bin";
    bool ok = runWithChild(*r, {"sx", "-q", "x.bin"}, src);
    CHECK(ok, "xmodem receive ok");
    std::string got = readFile(dst + "/x.bin");
    CHECK(got.size() >= data.size() && got.compare(0, data.size(), data) == 0, "xmodem data identical (plus padding)");
    // send
    std::string dst2 = tmpDir("x-dst2");
    auto s = makeTransfer(XP_XMODEM_1K, true);
    s->files = {src + "/x.bin"};
    ok = runWithChild(*s, {"rx", "-q", "-c", "x.bin"}, dst2);
    CHECK(ok, "xmodem-1k send ok");
    got = readFile(dst2 + "/x.bin");
    CHECK(got.size() >= data.size() && got.compare(0, data.size(), data) == 0, "rx got the data");
    // checksum Xmodem send: rx without -c uses checksum NAK
    std::string dst3 = tmpDir("x-dst3");
    auto s2 = makeTransfer(XP_XMODEM, true);
    s2->files = {src + "/x.bin"};
    ok = runWithChild(*s2, {"rx", "-q", "x.bin"}, dst3);
    CHECK(ok, "xmodem checksum send ok");
    got = readFile(dst3 + "/x.bin");
    CHECK(got.size() >= data.size() && got.compare(0, data.size(), data) == 0, "rx (checksum) got the data");
}

static void testYmodem() {
    std::printf("Ymodem batch receive from sb, send to rb\n");
    std::string src = tmpDir("y-src"), dst = tmpDir("y-dst");
    std::string d1 = randomData(50000, 8), d2 = randomData(1500, 9);
    writeFile(src + "/y1.bin", d1);
    writeFile(src + "/y2.bin", d2);
    auto r = makeTransfer(XP_YMODEM, false);
    r->dir = dst;
    bool ok = runWithChild(*r, {"sb", "-q", "y1.bin", "y2.bin"}, src);
    CHECK(ok, "ymodem receive ok");
    CHECK(readFile(dst + "/y1.bin") == d1, "y1 exact (size from the header)");
    CHECK(readFile(dst + "/y2.bin") == d2, "y2 exact");
    std::string dst2 = tmpDir("y-dst2");
    auto s = makeTransfer(XP_YMODEM, true);
    s->files = {src + "/y1.bin", src + "/y2.bin"};
    ok = runWithChild(*s, {"rb", "-q", "-y"}, dst2);
    CHECK(ok, "ymodem send ok");
    CHECK(readFile(dst2 + "/y1.bin") == d1, "rb y1 exact");
    CHECK(readFile(dst2 + "/y2.bin") == d2, "rb y2 exact");
}

static void testKermit() {
    std::printf("Kermit receive from gkermit, send to gkermit\n");
    std::string src = tmpDir("k-src"), dst = tmpDir("k-dst");
    std::string d1 = randomData(60000, 10), d2 = std::string(3000, 'A') + "repeat test" + std::string(500, '\0');
    writeFile(src + "/k1.bin", d1);
    writeFile(src + "/k2.txt", d2);
    auto r = makeTransfer(XP_KERMIT, false);
    r->dir = dst;
    bool ok = runWithChild(*r, {"gkermit", "-q", "-i", "-s", "k1.bin", "k2.txt"}, src, 120, true);
    CHECK(ok, "kermit receive ok");
    CHECK(readFile(dst + "/K1.BIN") == d1, "k1 identical (Kermit sends names in capitals)");
    CHECK(readFile(dst + "/K2.TXT") == d2, "k2 identical");
    std::string dst2 = tmpDir("k-dst2");
    auto s = makeTransfer(XP_KERMIT, true);
    s->files = {src + "/k1.bin", src + "/k2.txt"};
    ok = runWithChild(*s, {"gkermit", "-q", "-i", "-r"}, dst2, 120, true);
    CHECK(ok, "kermit send ok");
    CHECK(readFile(dst2 + "/k1.bin") == d1, "gkermit got k1");
    CHECK(readFile(dst2 + "/k2.txt") == d2, "gkermit got k2");
}

static void testPairs() {
    struct P {
        int proto;
        int noise;
        const char* name;
    } ps[] = {
        {XP_ZMODEM, 0, "Zmodem clean"},      {XP_ZMODEM, 20000, "Zmodem noisy"},  {XP_XMODEM_CRC, 0, "Xmodem-CRC"},
        {XP_XMODEM_1K, 20000, "Xmodem-1K noisy"}, {XP_XMODEM_1KG, 0, "Xmodem-1K-G"}, {XP_YMODEM, 20000, "Ymodem noisy"},
        {XP_YMODEM_G, 0, "Ymodem-G"},        {XP_KERMIT, 0, "Kermit clean"},      {XP_KERMIT, 5000, "Kermit noisy"},
    };
    for (auto& p : ps) {
        std::printf("loopback %s\n", p.name);
        std::string src = tmpDir("p-src"), dst = tmpDir("p-dst");
        std::string d1 = randomData(120000, 11 + p.proto), d2 = randomData(777, 3);
        writeFile(src + "/a.bin", d1);
        writeFile(src + "/b.bin", d2);
        auto s = makeTransfer(p.proto, true);
        auto r = makeTransfer(p.proto, false);
        bool batch = protoBatch(p.proto);
        s->files = batch ? std::vector<std::string>{src + "/a.bin", src + "/b.bin"} : std::vector<std::string>{src + "/a.bin"};
        r->dir = dst;
        r->rxName = "a.bin";
        bool ok = runPair(*s, *r, p.noise, 120);
        CHECK(ok, p.name);
        std::string got = readFile(dst + "/a.bin");
        bool exact = batch;
        if (exact) CHECK(got == d1, "a.bin identical");
        else CHECK(got.size() >= d1.size() && got.compare(0, d1.size(), d1) == 0, "a.bin data identical");
        if (batch) CHECK(readFile(dst + "/b.bin") == d2, "b.bin identical");
        if (!ok) std::printf("  sender: %s / receiver: %s\n", s->st.message.c_str(), r->st.message.c_str());
        if (p.noise) std::printf("  errors recovered: %d / %d\n", s->st.errors, r->st.errors);
    }
}

static void testAutoDetect() {
    ZAutoDetect z;
    std::string s = "hello **\x18" "B00000000000000\r\n";
    int r = 0;
    for (char c : s)
        if (int v = z.feed((unsigned char)c)) r = v;
    CHECK(r == 1, "ZRQINIT detected");
    std::string s2 = "rz waiting ***\x18" "B0100000023be50\r\n";
    r = 0;
    for (char c : s2)
        if (int v = z.feed((unsigned char)c)) r = v;
    CHECK(r == 2, "ZRINIT detected");
}

static void testTerminal() {
    Terminal t;
    t.resize(80, 25);
    std::string answer;
    t.send = [&](const std::string& s) { answer += s; };
    t.feed("\x1b[2J\x1b[1;1HHello");
    CHECK(t.lineText(0) == U"Hello", "text at home");
    t.feed("\x1b[1;31mR\x1b[0m");
    CHECK(t.at(5, 0).ch == U'R' && t.at(5, 0).at == 0x0C, "bright red (VGA 12)");
    t.feed("\x1b[10;20HX");
    CHECK(t.at(19, 9).ch == U'X', "CUP");
    t.feed("\x1b[6n");
    CHECK(answer == "\x1b[10;21R", "DSR cursor report");
    t.feed("\x1b[2J");
    CHECK(t.cx == 0 && t.cy == 0, "ANSI.SYS ED2 homes the cursor");
    // CP437 box drawing
    t.feed("\xc9\xcd\xbb");
    CHECK(t.at(0, 0).ch == 0x2554 && t.at(1, 0).ch == 0x2550 && t.at(2, 0).ch == 0x2557, "CP437 box characters");
    // deferred wrap: 80 chars then CRLF gives one line, not two
    t.feed("\x1b[H");
    t.feed(std::string(80, 'w') + "\r\nnext");
    CHECK(t.lineText(1) == U"next", "no blank line after an 80-column line");
    // ANSI music
    std::string mus;
    t.onMusic = [&](const std::string& m) { mus = m; };
    t.feed("\x1b[MFT120 L8 CDE\x0e");
    CHECK(mus == "FT120 L8 CDE", "ANSI music string");
    // VT102: scroll region and DEC line drawing, UTF-8
    t.setEmu(EM_VT102);
    t.reset();
    t.feed("\x1b(0lqk\x1b(B");
    CHECK(t.at(0, 0).ch == 0x250C && t.at(1, 0).ch == 0x2500 && t.at(2, 0).ch == 0x2510, "DEC special graphics");
    t.feed("\x1b[2;4r\x1b[4;1Ha\nb");
    CHECK(t.at(0, 2).ch == U'a' && t.at(1, 3).ch == U'b', "scroll inside a region");
    t.feed("\x1b[r\x1b[10;1H\xc3\xa9t\xc3\xa9");
    CHECK(t.lineText(9) == U"été", "UTF-8");
    answer.clear();
    t.feed("\x1b[c");
    CHECK(answer == "\x1b[?6c", "VT102 device attributes");
    // Avatar
    t.setEmu(EM_AVATAR);
    t.feed("\x0c");
    t.feed("\x16\x01\x1e" "A\x19" "B\x05");
    CHECK(t.at(0, 0).ch == U'A' && t.at(0, 0).at == 0x1E, "Avatar attribute");
    CHECK(t.lineText(0) == U"ABBBBB", "Avatar repeat");
    t.feed("\x16\x08\x05\x0a" "Z");
    CHECK(t.at(9, 4).ch == U'Z', "Avatar goto");
    // scrollback
    t.setEmu(EM_ANSI);
    t.reset();
    t.back.clear();
    for (int i = 0; i < 40; ++i) t.feed("line " + std::to_string(i) + "\r\n");
    CHECK(t.back.size() == 16, "scrolled lines kept");
    // keys
    CHECK(t.keyBytes(0x26, false, false, false) == "\x1b[A", "up arrow");
    t.setEmu(EM_VT100);
    t.feed("\x1b[?1h");
    CHECK(t.keyBytes(0x26, false, false, false) == "\x1bOA", "application cursor keys");
}

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    bool quick = argc > 1 && std::strcmp(argv[1], "quick") == 0;
    if (argc > 1 && std::strcmp(argv[1], "kermit") == 0) {
        testKermit();
        std::printf("%d checks, %d failed\n", checks, fails);
        return fails ? 1 : 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "pairs") == 0) {
        testPairs();
        std::printf("%d checks, %d failed\n", checks, fails);
        return fails ? 1 : 0;
    }
    testTerminal();
    testAutoDetect();
    testZmodemReceive();
    testZmodemSend();
    testZmodemResume();
    testZmodemSendWindowed();
    testXmodem();
    testYmodem();
    testKermit();
    if (!quick) testPairs();
    std::printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
