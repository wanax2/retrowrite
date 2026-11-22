// conn.h - a connection of the communications app: Telnet / raw TCP, a COM port (modem or
// direct serial), or a listening socket for host mode. The Windows implementations are in
// conn_win.cpp; tests use their own. All calls come from the main thread; implementations do
// their I/O on threads and call Conn::wake() when data arrives or the state changes.
#pragma once
#include <functional>
#include <memory>
#include <string>

class Conn {
public:
    enum State { C_CONNECTING, C_OPEN, C_CLOSED, C_FAILED };
    virtual ~Conn() {}
    virtual void write(const std::string& bytes) = 0;  // data (Telnet: IAC is escaped for us)
    virtual std::string read() = 0;                     // everything received since the last call
    virtual State state() = 0;
    virtual std::string error() { return ""; }
    virtual void close() = 0;
    virtual size_t pending() { return 0; }              // bytes written but not yet sent
    virtual bool carrier() { return state() == C_OPEN; }// modem: DCD
    virtual void dropDtr() {}                           // modem hang-up
    virtual void sendBreak() {}
    virtual void setWindowSize(int cols, int rows) {}   // Telnet NAWS
    virtual void setTermType(const std::string& t) {}   // Telnet TTYPE
    virtual void setBaud(int baud) {}
    virtual void setTransferMode(bool on) {}           // Telnet: no CR NUL handling while a file transfer runs
    virtual std::string describe() = 0;                 // "telnet bbs.example.com:23", "COM3 57600"
    virtual bool isSerial() const { return false; }
    virtual bool isListener() const { return false; }   // host mode: state C_CONNECTING until a caller arrives
    virtual std::string peer() { return ""; }           // host mode: the caller's address
};

struct ConnFactory {
    // telnet = false: raw TCP
    std::function<Conn*(const std::string& host, int port, bool telnet)> tcp;
    std::function<Conn*(const std::string& port, int baud)> serial;
    std::function<Conn*(int port)> listen;
    std::function<void()> wake;  // ask the main thread to call Session::poll soon
};

// conn_win.cpp: the real connections (Winsock and COM ports)
ConnFactory makeWinConnFactory(std::function<void()> wake);
#include <vector>
std::vector<std::string> listComPorts();   // "COM1", "COM3" ... present on this PC
