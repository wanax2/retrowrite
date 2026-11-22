// conn_win.cpp - the Windows connections of the communications app (see conn.h):
//   TcpConn     Telnet (with option negotiation: BINARY, ECHO, SGA, TTYPE, NAWS) or raw TCP
//   SerialConn  a COM port: a modem (AT commands are sent by the session) or a direct line
//   ListenConn  host mode: waits on a TCP port for one caller (Telnet)
// Each runs a reader thread (and TCP a writer thread) and calls the factory's wake() when data
// arrives or the state changes; the main thread only takes what is buffered.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include "conn.h"

namespace {

bool wsaReady() {
    static bool ok = [] {
        WSADATA d;
        return WSAStartup(MAKEWORD(2, 2), &d) == 0;
    }();
    return ok;
}

std::string wsaText(int e) {
    switch (e) {
        case WSAECONNREFUSED: return "Connection refused";
        case WSAETIMEDOUT: return "No answer (timed out)";
        case WSAEHOSTUNREACH:
        case WSAENETUNREACH: return "Host unreachable";
        case WSAHOST_NOT_FOUND:
        case WSANO_DATA: return "Unknown host";
        case WSAECONNRESET: return "Connection reset";
        case WSAEADDRINUSE: return "Port already in use";
        default: return "Network error " + std::to_string(e);
    }
}

enum : unsigned char { SE = 240, NOP = 241, SB = 250, WILL = 251, WONT = 252, DO = 253, DONT = 254, IAC = 255 };
enum : unsigned char { OPT_BINARY = 0, OPT_ECHO = 1, OPT_SGA = 3, OPT_TTYPE = 24, OPT_NAWS = 31 };

// ======================================================================== TCP / Telnet
class TcpConn : public Conn {
public:
    TcpConn(const std::string& host, int port, bool telnet, std::function<void()> wake, SOCKET accepted = INVALID_SOCKET)
        : host_(host), port_(port), telnet_(telnet), wake_(std::move(wake)) {
        if (accepted != INVALID_SOCKET) {
            sock_ = accepted;
            st_ = C_OPEN;
            reader_ = std::thread([this] { readLoop(); });
            writer_ = std::thread([this] { writeLoop(); });
            if (telnet_) {
                std::string o;
                o += (char)IAC; o += (char)WILL; o += (char)OPT_ECHO;
                o += (char)IAC; o += (char)WILL; o += (char)OPT_SGA;
                o += (char)IAC; o += (char)DO; o += (char)OPT_SGA;
                o += (char)IAC; o += (char)WILL; o += (char)OPT_BINARY;
                o += (char)IAC; o += (char)DO; o += (char)OPT_BINARY;
                raw(o);
            }
            return;
        }
        reader_ = std::thread([this] { connectAndRead(); });
        writer_ = std::thread([this] { writeLoop(); });
    }
    ~TcpConn() override {
        close();
        if (reader_.joinable()) reader_.join();
        if (writer_.joinable()) writer_.join();
    }
    void write(const std::string& b) override {
        std::string o;
        o.reserve(b.size() + 8);
        for (size_t i = 0; i < b.size(); ++i) {
            unsigned char c = (unsigned char)b[i];
            if (telnet_ && c == IAC) o += (char)IAC;
            o += (char)c;
            // NVT: a CR not followed by LF goes out as CR NUL unless binary mode was agreed
            if (telnet_ && c == '\r' && !binOut_ && !xferMode_ && (i + 1 >= b.size() || b[i + 1] != '\n')) o += '\0';
        }
        raw(o);
    }
    std::string read() override {
        std::lock_guard<std::mutex> g(mu_);
        std::string r;
        r.swap(rx_);
        return r;
    }
    State state() override { return st_; }
    std::string error() override {
        std::lock_guard<std::mutex> g(mu_);
        return err_;
    }
    void close() override {
        bool was = closing_.exchange(true);
        if (!was) {
            SOCKET s = sock_;
            if (s != INVALID_SOCKET) {
                shutdown(s, SD_BOTH);
                closesocket(s);
            }
            if (st_ == C_OPEN || st_ == C_CONNECTING) st_ = C_CLOSED;
            cv_.notify_all();
        }
    }
    size_t pending() override {
        std::lock_guard<std::mutex> g(mu_);
        return txBytes_;
    }
    void sendBreak() override {
        if (!telnet_) return;
        std::string o;
        o += (char)IAC;
        o += (char)243;  // BRK
        raw(o);
    }
    void setWindowSize(int cols, int rows) override {
        cols_ = cols;
        rows_ = rows;
        if (nawsOn_) sendNaws();
    }
    void setTransferMode(bool on) override { xferMode_ = on; }
    void setTermType(const std::string& t) override {
        std::lock_guard<std::mutex> g(mu_);
        ttype_ = t;
    }
    std::string describe() override { return std::string(telnet_ ? "telnet " : "tcp ") + host_ + ":" + std::to_string(port_); }
    std::string peer() override { return host_; }

private:
    std::string host_;
    int port_;
    bool telnet_;
    std::function<void()> wake_;
    SOCKET sock_ = INVALID_SOCKET;
    std::atomic<State> st_{C_CONNECTING};
    std::atomic<bool> closing_{false};
    std::mutex mu_;
    std::condition_variable cv_;
    std::string rx_, err_, ttype_ = "ANSI";
    std::deque<std::string> tx_;
    size_t txBytes_ = 0;
    std::thread reader_, writer_;
    std::atomic<int> cols_{80}, rows_{24};
    std::atomic<bool> nawsOn_{false}, binOut_{false}, xferMode_{false};
    bool binIn_ = false;
    // telnet parser
    int ts_ = 0;  // 0 data, 1 IAC, 2 option verb, 3 SB, 4 SB IAC
    unsigned char verb_ = 0;
    std::string sb_;
    bool lastCR_ = false;
    bool sentWill_[256] = {}, sentDo_[256] = {};

    void raw(const std::string& o) {
        if (o.empty()) return;
        {
            std::lock_guard<std::mutex> g(mu_);
            tx_.push_back(o);
            txBytes_ += o.size();
        }
        cv_.notify_all();
    }
    void fail(const std::string& e) {
        {
            std::lock_guard<std::mutex> g(mu_);
            if (err_.empty()) err_ = e;
        }
        st_ = C_FAILED;
        if (wake_) wake_();
    }
    void connectAndRead() {
        if (!wsaReady()) {
            fail("Winsock not available");
            return;
        }
        addrinfo hints = {}, *res = nullptr;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;
        std::string port = std::to_string(port_);
        int r = getaddrinfo(host_.c_str(), port.c_str(), &hints, &res);
        if (r != 0 || !res) {
            fail(wsaText(WSAHOST_NOT_FOUND));
            return;
        }
        int lastErr = 0;
        for (addrinfo* a = res; a && !closing_; a = a->ai_next) {
            SOCKET s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
            if (s == INVALID_SOCKET) continue;
            sock_ = s;
            if (connect(s, a->ai_addr, (int)a->ai_addrlen) == 0) break;
            lastErr = WSAGetLastError();
            closesocket(s);
            sock_ = INVALID_SOCKET;
        }
        freeaddrinfo(res);
        if (closing_) return;
        if (sock_ == INVALID_SOCKET) {
            fail(wsaText(lastErr ? lastErr : WSAECONNREFUSED));
            return;
        }
        BOOL nd = TRUE;
        setsockopt(sock_, IPPROTO_TCP, TCP_NODELAY, (const char*)&nd, sizeof nd);
        st_ = C_OPEN;
        cv_.notify_all();
        if (wake_) wake_();
        readLoop();
    }
    void readLoop() {
        char buf[16384];
        for (;;) {
            int n = recv(sock_, buf, sizeof buf, 0);
            if (n <= 0) {
                if (!closing_ && n < 0) {
                    int e = WSAGetLastError();
                    std::lock_guard<std::mutex> g(mu_);
                    if (err_.empty()) err_ = wsaText(e);
                }
                st_ = C_CLOSED;
                cv_.notify_all();
                if (wake_) wake_();
                return;
            }
            std::string data;
            if (telnet_) data = telnetIn((const unsigned char*)buf, n);
            else data.assign(buf, n);
            if (!data.empty()) {
                std::lock_guard<std::mutex> g(mu_);
                rx_ += data;
            }
            if (wake_) wake_();
        }
    }
    void writeLoop() {
        for (;;) {
            std::string chunk;
            {
                std::unique_lock<std::mutex> g(mu_);
                cv_.wait(g, [this] { return closing_ || st_ == C_CLOSED || st_ == C_FAILED || (!tx_.empty() && st_ == C_OPEN); });
                if (closing_ || st_ == C_CLOSED || st_ == C_FAILED) return;
                chunk = tx_.front();
                tx_.pop_front();
            }
            size_t off = 0;
            while (off < chunk.size()) {
                int n = send(sock_, chunk.data() + off, (int)std::min<size_t>(chunk.size() - off, 65536), 0);
                if (n <= 0) {
                    st_ = C_CLOSED;
                    if (wake_) wake_();
                    return;
                }
                off += (size_t)n;
            }
            {
                std::lock_guard<std::mutex> g(mu_);
                txBytes_ -= chunk.size();
            }
            if (wake_) wake_();
        }
    }
    void reply(unsigned char v, unsigned char opt) {
        std::string o;
        o += (char)IAC;
        o += (char)v;
        o += (char)opt;
        raw(o);
    }
    void sendNaws() {
        std::string o;
        o += (char)IAC; o += (char)SB; o += (char)OPT_NAWS;
        auto put16 = [&](int v) {
            unsigned char hi = (unsigned char)((v >> 8) & 255), lo = (unsigned char)(v & 255);
            o += (char)hi;
            if (hi == IAC) o += (char)IAC;
            o += (char)lo;
            if (lo == IAC) o += (char)IAC;
        };
        put16(cols_);
        put16(rows_);
        o += (char)IAC; o += (char)SE;
        raw(o);
    }
    std::string telnetIn(const unsigned char* d, int n) {
        std::string out;
        for (int i = 0; i < n; ++i) {
            unsigned char c = d[i];
            switch (ts_) {
                case 0:
                    if (c == IAC) {
                        ts_ = 1;
                        break;
                    }
                    if (lastCR_ && c == 0 && !binIn_ && !xferMode_) {  // CR NUL
                        lastCR_ = false;
                        break;
                    }
                    lastCR_ = c == '\r';
                    out += (char)c;
                    break;
                case 1:
                    if (c == IAC) {
                        out += (char)IAC;
                        ts_ = 0;
                    } else if (c == WILL || c == WONT || c == DO || c == DONT) {
                        verb_ = c;
                        ts_ = 2;
                    } else if (c == SB) {
                        sb_.clear();
                        ts_ = 3;
                    } else {
                        ts_ = 0;  // NOP, GA, ...
                    }
                    break;
                case 2:
                    option(verb_, c);
                    ts_ = 0;
                    break;
                case 3:
                    if (c == IAC) ts_ = 4;
                    else if (sb_.size() < 512) sb_ += (char)c;
                    break;
                case 4:
                    if (c == SE) {
                        subneg();
                        ts_ = 0;
                    } else {
                        if (c == IAC && sb_.size() < 512) sb_ += (char)IAC;
                        ts_ = 3;
                    }
                    break;
            }
        }
        return out;
    }
    void option(unsigned char v, unsigned char opt) {
        switch (v) {
            case DO:
                if (opt == OPT_BINARY || opt == OPT_SGA || opt == OPT_TTYPE || opt == OPT_NAWS) {
                    if (!sentWill_[opt]) reply(WILL, opt);
                    sentWill_[opt] = true;
                    if (opt == OPT_NAWS) {
                        nawsOn_ = true;
                        sendNaws();
                    }
                    if (opt == OPT_BINARY) binOut_ = true;
                } else {
                    reply(WONT, opt);
                }
                break;
            case DONT:
                if (sentWill_[opt]) reply(WONT, opt);
                sentWill_[opt] = false;
                if (opt == OPT_NAWS) nawsOn_ = false;
                if (opt == OPT_BINARY) binOut_ = false;
                break;
            case WILL:
                if (opt == OPT_ECHO || opt == OPT_SGA || opt == OPT_BINARY) {
                    if (!sentDo_[opt]) reply(DO, opt);
                    sentDo_[opt] = true;
                    if (opt == OPT_BINARY) binIn_ = true;
                } else {
                    reply(DONT, opt);
                }
                break;
            case WONT:
                if (sentDo_[opt]) reply(DONT, opt);
                sentDo_[opt] = false;
                if (opt == OPT_BINARY) binIn_ = false;
                break;
        }
    }
    void subneg() {
        if (sb_.size() >= 2 && (unsigned char)sb_[0] == OPT_TTYPE && sb_[1] == 1) {  // SEND
            std::string t;
            {
                std::lock_guard<std::mutex> g(mu_);
                t = ttype_;
            }
            std::string o;
            o += (char)IAC; o += (char)SB; o += (char)OPT_TTYPE; o += (char)0;
            o += t;
            o += (char)IAC; o += (char)SE;
            raw(o);
        }
    }
};

// ======================================================================== host mode
class ListenConn : public Conn {
public:
    ListenConn(int port, std::function<void()> wake) : port_(port), wake_(std::move(wake)) {
        th_ = std::thread([this] { run(); });
    }
    ~ListenConn() override {
        close();
        if (th_.joinable()) th_.join();
    }
    void write(const std::string& b) override {
        if (auto c = cur()) c->write(b);
    }
    std::string read() override {
        auto c = cur();
        return c ? c->read() : std::string();
    }
    State state() override {
        if (failed_) return C_FAILED;
        if (closed_) return C_CLOSED;
        auto c = cur();
        if (!c) return C_CONNECTING;
        return c->state();
    }
    std::string error() override { return err_; }
    void close() override {
        if (closed_.exchange(true)) return;
        if (ls_ != INVALID_SOCKET) closesocket(ls_);
        if (auto c = cur()) c->close();
    }
    size_t pending() override {
        auto c = cur();
        return c ? c->pending() : 0;
    }
    std::string describe() override { return "host mode, port " + std::to_string(port_); }
    void setTransferMode(bool on) override {
        if (auto c = cur()) c->setTransferMode(on);
    }
    bool isListener() const override { return true; }
    std::string peer() override { return peer_; }

private:
    int port_;
    std::function<void()> wake_;
    SOCKET ls_ = INVALID_SOCKET;
    std::thread th_;
    std::atomic<bool> closed_{false}, failed_{false};
    std::string err_, peer_;
    std::mutex mu_;
    std::shared_ptr<TcpConn> conn_;
    std::shared_ptr<TcpConn> cur() {
        std::lock_guard<std::mutex> g(mu_);
        return conn_;
    }
    void run() {
        if (!wsaReady()) {
            err_ = "Winsock not available";
            failed_ = true;
            if (wake_) wake_();
            return;
        }
        ls_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a = {};
        a.sin_family = AF_INET;
        a.sin_port = htons((u_short)port_);
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (ls_ == INVALID_SOCKET || bind(ls_, (sockaddr*)&a, sizeof a) != 0 || listen(ls_, 1) != 0) {
            err_ = wsaText(WSAGetLastError());
            failed_ = true;
            if (wake_) wake_();
            return;
        }
        sockaddr_in from = {};
#ifdef RW_LINUX
        socklen_t fl = sizeof from;
#else
        int fl = sizeof from;
#endif
        SOCKET s = accept(ls_, (sockaddr*)&from, &fl);
        closesocket(ls_);
        ls_ = INVALID_SOCKET;
        if (s == INVALID_SOCKET || closed_) {
            if (s != INVALID_SOCKET) closesocket(s);
            return;
        }
        char ip[64] = {};
        inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
        peer_ = ip;
        auto c = std::make_shared<TcpConn>(peer_, port_, true, wake_, s);
        {
            std::lock_guard<std::mutex> g(mu_);
            conn_ = c;
        }
        if (wake_) wake_();
    }
};

// ======================================================================== COM ports
class SerialConn : public Conn {
public:
    SerialConn(const std::string& port, int baud, std::function<void()> wake) : port_(port), baud_(baud), wake_(std::move(wake)) {
        std::string dev = "\\\\.\\" + port;
        h_ = CreateFileA(dev.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h_ == INVALID_HANDLE_VALUE) {
            err_ = port + " is not available";
            st_ = C_FAILED;
            return;
        }
        configure();
        COMMTIMEOUTS t = {};
        t.ReadIntervalTimeout = MAXDWORD;
        t.ReadTotalTimeoutMultiplier = MAXDWORD;
        t.ReadTotalTimeoutConstant = 50;
        t.WriteTotalTimeoutConstant = 5000;
        SetCommTimeouts(h_, &t);
        EscapeCommFunction(h_, SETDTR);
        EscapeCommFunction(h_, SETRTS);
        st_ = C_OPEN;
        reader_ = std::thread([this] { readLoop(); });
    }
    ~SerialConn() override {
        close();
        if (reader_.joinable()) reader_.join();
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
    }
    void write(const std::string& b) override {
        if (st_ != C_OPEN || b.empty()) return;
        DWORD n = 0;
        WriteFile(h_, b.data(), (DWORD)b.size(), &n, nullptr);
    }
    std::string read() override {
        std::lock_guard<std::mutex> g(mu_);
        std::string r;
        r.swap(rx_);
        return r;
    }
    State state() override { return st_; }
    std::string error() override { return err_; }
    void close() override {
        if (closing_.exchange(true)) return;
        if (st_ == C_OPEN) st_ = C_CLOSED;
    }
    bool carrier() override {
        DWORD s = 0;
        if (h_ == INVALID_HANDLE_VALUE || !GetCommModemStatus(h_, &s)) return false;
        return (s & MS_RLSD_ON) != 0;
    }
    void dropDtr() override {
        if (h_ == INVALID_HANDLE_VALUE) return;
        EscapeCommFunction(h_, CLRDTR);
        Sleep(600);
        EscapeCommFunction(h_, SETDTR);
    }
    void sendBreak() override {
        if (h_ == INVALID_HANDLE_VALUE) return;
        SetCommBreak(h_);
        Sleep(250);
        ClearCommBreak(h_);
    }
    void setBaud(int baud) override {
        baud_ = baud;
        configure();
    }
    std::string describe() override { return port_ + " " + std::to_string(baud_); }
    bool isSerial() const override { return true; }

private:
    std::string port_;
    int baud_;
    std::function<void()> wake_;
    HANDLE h_ = INVALID_HANDLE_VALUE;
    std::atomic<State> st_{C_CONNECTING};
    std::atomic<bool> closing_{false};
    std::mutex mu_;
    std::string rx_, err_;
    std::thread reader_;
    void configure() {
        if (h_ == INVALID_HANDLE_VALUE) return;
        DCB d = {};
        d.DCBlength = sizeof d;
        GetCommState(h_, &d);
        d.BaudRate = (DWORD)baud_;
        d.ByteSize = 8;
        d.Parity = NOPARITY;
        d.StopBits = ONESTOPBIT;
        d.fBinary = TRUE;
        d.fOutxCtsFlow = TRUE;  // RTS/CTS, as modems want
        d.fRtsControl = RTS_CONTROL_HANDSHAKE;
        d.fDtrControl = DTR_CONTROL_ENABLE;
        d.fOutX = d.fInX = FALSE;
        SetCommState(h_, &d);
    }
    void readLoop() {
        char buf[4096];
        while (!closing_) {
            DWORD n = 0;
            if (!ReadFile(h_, buf, sizeof buf, &n, nullptr)) {
                err_ = port_ + " read error";
                st_ = C_CLOSED;
                if (wake_) wake_();
                return;
            }
            if (n) {
                {
                    std::lock_guard<std::mutex> g(mu_);
                    rx_.append(buf, n);
                }
                if (wake_) wake_();
            }
        }
    }
};

}  // namespace

ConnFactory makeWinConnFactory(std::function<void()> wake) {
    ConnFactory f;
    f.wake = wake;
    f.tcp = [wake](const std::string& host, int port, bool telnet) -> Conn* { return new TcpConn(host, port, telnet, wake); };
    f.serial = [wake](const std::string& port, int baud) -> Conn* { return new SerialConn(port, baud, wake); };
    f.listen = [wake](int port) -> Conn* { return new ListenConn(port, wake); };
    return f;
}

std::vector<std::string> listComPorts() {
    std::vector<std::string> r;
    char buf[65536];
    for (int i = 1; i <= 64; ++i) {
        std::string n = "COM" + std::to_string(i);
        if (QueryDosDeviceA(n.c_str(), buf, sizeof buf)) r.push_back(n);
    }
    return r;
}
