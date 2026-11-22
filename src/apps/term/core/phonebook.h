// phonebook.h - the dialing directory and the communications settings, kept as plain text files
// (QMODEM.FON, QMODEM.CFG) that can also be edited in the editor:
//
//   [The Example BBS]
//   Address=bbs.example.com:23
//   Type=Telnet            ; Telnet, Raw, Modem (Address = phone number) or Serial (Address = COM3)
//   Emulation=ANSI
//   Protocol=Zmodem
//   Script=EXAMPLE.SCR
//   User=...               Password=... (kept encrypted for this Windows user)
//   Calls=12               LastCall=10-18-2026 21:04
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

struct DialEntry {
    std::string name, address, type = "Telnet", emulation = "ANSI", protocol = "Zmodem";
    std::string script, user, password, notes, lastCall;
    int calls = 0, baud = 0;
    bool tagged = false;  // in the dialing queue (not saved)
};

struct Phonebook {
    std::vector<DialEntry> entries;
    std::string path;
    bool load(const std::string& path, std::string& err);  // a missing file = empty book
    bool save(std::string& err) const;
    std::string text() const;                               // the file contents
    void parse(const std::string& text);
    static std::function<std::string(const std::string&)> protect, unprotect;  // password hooks
};

// key=value settings with defaults
struct TermConfig {
    std::map<std::string, std::string> v;
    std::string path;
    TermConfig();
    bool load(const std::string& path);
    bool save() const;
    std::string get(const std::string& k) const;
    int num(const std::string& k) const;
    void set(const std::string& k, const std::string& val) { v[k] = val; }
    void set(const std::string& k, int n) { v[k] = std::to_string(n); }
    static const std::vector<std::pair<std::string, std::string>>& defaults();
};

// "host:port" / "host" (port 23) / "telnet://host:port"
bool splitAddress(const std::string& a, std::string& host, int& port);
