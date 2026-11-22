// phonebook.cpp - see phonebook.h
#include "phonebook.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include "xfer.h"

std::function<std::string(const std::string&)> Phonebook::protect, Phonebook::unprotect;

static std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}
static std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static bool readAll(const std::string& path, std::string& out) {
    FILE* f = xferOpen(path, "rb");
    if (!f) return false;
    char buf[8192];
    size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    if (out.size() >= 3 && (unsigned char)out[0] == 0xEF && (unsigned char)out[1] == 0xBB && (unsigned char)out[2] == 0xBF) out.erase(0, 3);
    return true;
}
static bool writeAll(const std::string& path, const std::string& data) {
    FILE* f = xferOpen(path, "wb");
    if (!f) return false;
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return std::fclose(f) == 0 && ok;
}

void Phonebook::parse(const std::string& text) {
    entries.clear();
    DialEntry* cur = nullptr;
    size_t a = 0;
    while (a < text.size()) {
        size_t b = text.find('\n', a);
        std::string line = trim(text.substr(a, b == std::string::npos ? std::string::npos : b - a));
        a = b == std::string::npos ? text.size() : b + 1;
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[' && line.back() == ']') {
            entries.push_back(DialEntry{});
            cur = &entries.back();
            cur->name = trim(line.substr(1, line.size() - 2));
            continue;
        }
        if (!cur) continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = lower(trim(line.substr(0, eq))), v = trim(line.substr(eq + 1));
        // a trailing "; comment" after the value
        size_t sc = v.find(" ;");
        if (sc != std::string::npos) v = trim(v.substr(0, sc));
        if (k == "address" || k == "number") cur->address = v;
        else if (k == "type") cur->type = v;
        else if (k == "emulation" || k == "terminal") cur->emulation = v;
        else if (k == "protocol") cur->protocol = v;
        else if (k == "script") cur->script = v;
        else if (k == "user" || k == "name") cur->user = v;
        else if (k == "password") {
            if (v.rfind("dpapi:", 0) == 0 && unprotect) cur->password = unprotect(v.substr(6));
            else cur->password = v;
        } else if (k == "notes") cur->notes = v;
        else if (k == "lastcall") cur->lastCall = v;
        else if (k == "calls") cur->calls = std::atoi(v.c_str());
        else if (k == "baud") cur->baud = std::atoi(v.c_str());
    }
}

std::string Phonebook::text() const {
    std::string o = "; QModem dialing directory (RetroWrite). One [Name] section per entry.\r\n"
                    "; Type = Telnet, Raw, Modem (Address = phone number) or Serial (Address = COM port)\r\n";
    for (const DialEntry& e : entries) {
        o += "\r\n[" + e.name + "]\r\n";
        o += "Address=" + e.address + "\r\n";
        o += "Type=" + e.type + "\r\n";
        o += "Emulation=" + e.emulation + "\r\n";
        o += "Protocol=" + e.protocol + "\r\n";
        if (!e.script.empty()) o += "Script=" + e.script + "\r\n";
        if (!e.user.empty()) o += "User=" + e.user + "\r\n";
        if (!e.password.empty()) {
            if (protect) o += "Password=dpapi:" + protect(e.password) + "\r\n";
            else o += "Password=" + e.password + "\r\n";
        }
        if (e.baud) o += "Baud=" + std::to_string(e.baud) + "\r\n";
        if (!e.notes.empty()) o += "Notes=" + e.notes + "\r\n";
        o += "Calls=" + std::to_string(e.calls) + "\r\n";
        if (!e.lastCall.empty()) o += "LastCall=" + e.lastCall + "\r\n";
    }
    return o;
}

bool Phonebook::load(const std::string& p, std::string& err) {
    path = p;
    std::string t;
    if (!readAll(p, t)) {
        entries.clear();
        return true;  // a new book
    }
    parse(t);
    err.clear();
    return true;
}

bool Phonebook::save(std::string& err) const {
    if (path.empty()) {
        err = "No file name";
        return false;
    }
    if (!writeAll(path, text())) {
        err = "Can't write " + path;
        return false;
    }
    return true;
}

const std::vector<std::pair<std::string, std::string>>& TermConfig::defaults() {
    static const std::vector<std::pair<std::string, std::string>> d = {
        {"DownloadDir", ""},           {"UploadDir", ""},
        {"ModemPort", "COM1"},         {"ModemBaud", "57600"},
        {"InitString", "ATZ^M"},       {"DialPrefix", "ATDT"},
        {"DialSuffix", "^M"},          {"HangupString", "~~~+++~~~ATH0^M"},
        {"ConnectString", "CONNECT"},  {"FailStrings", "BUSY|NO CARRIER|NO DIALTONE|NO ANSWER|ERROR|VOICE"},
        {"DialTimeout", "45"},         {"RedialDelay", "15"},
        {"RedialTries", "10"},         {"Emulation", "ANSI"},
        {"Protocol", "Zmodem"},        {"AutoZmodem", "1"},
        {"ZmodemResume", "1"},         {"LocalEcho", "0"},
        {"LineWrap", "1"},             {"AnsiMusic", "1"},
        {"Beep", "1"},                 {"Scrollback", "2000"},
        {"CaptureFile", "QMODEM.CAP"}, {"LogFile", "QMODEM.LOG"},
        {"Log", "1"},                  {"CrLf", "0"},
        {"BackspaceDel", "0"},         {"HostPort", "2323"},
        {"HostPassword", ""},          {"HostDir", ""},
        {"HostModem", "0"},            {"AnswerString", "ATS0=1^M"},
        {"AsciiLineDelay", "0"},       {"AsciiCharDelay", "0"},
        {"IceColors", "0"},
    };
    return d;
}

TermConfig::TermConfig() {
    for (auto& kv : defaults()) v[kv.first] = kv.second;
}

bool TermConfig::load(const std::string& p) {
    path = p;
    std::string t;
    if (!readAll(p, t)) return false;
    size_t a = 0;
    while (a < t.size()) {
        size_t b = t.find('\n', a);
        std::string line = trim(t.substr(a, b == std::string::npos ? std::string::npos : b - a));
        a = b == std::string::npos ? t.size() : b + 1;
        if (line.empty() || line[0] == ';' || line[0] == '[') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq)), val = trim(line.substr(eq + 1));
        // keys are matched without regard to case
        for (auto& kv : defaults())
            if (lower(kv.first) == lower(k)) k = kv.first;
        if (k == "HostPassword" && val.rfind("dpapi:", 0) == 0 && Phonebook::unprotect) val = Phonebook::unprotect(val.substr(6));
        v[k] = val;
    }
    return true;
}

bool TermConfig::save() const {
    if (path.empty()) return false;
    std::string o = "; QModem settings (RetroWrite)\r\n[QModem]\r\n";
    for (auto& kv : defaults()) {
        std::string val = get(kv.first);
        if (kv.first == "HostPassword" && !val.empty() && Phonebook::protect) val = "dpapi:" + Phonebook::protect(val);
        o += kv.first + "=" + val + "\r\n";
    }
    return writeAll(path, o);
}

std::string TermConfig::get(const std::string& k) const {
    auto it = v.find(k);
    return it == v.end() ? "" : it->second;
}

int TermConfig::num(const std::string& k) const { return std::atoi(get(k).c_str()); }

bool splitAddress(const std::string& a0, std::string& host, int& port) {
    std::string a = trim(a0);
    for (const char* pre : {"telnet://", "tcp://", "raw://"})
        if (lower(a).rfind(pre, 0) == 0) a = a.substr(std::string(pre).size());
    while (!a.empty() && a.back() == '/') a.pop_back();
    port = 23;
    if (a.empty()) return false;
    if (a[0] == '[') {  // [IPv6]:port
        size_t e = a.find(']');
        if (e == std::string::npos) return false;
        host = a.substr(1, e - 1);
        if (e + 1 < a.size() && a[e + 1] == ':') port = std::atoi(a.c_str() + e + 2);
    } else {
        size_t c = a.rfind(':');
        if (c != std::string::npos && a.find(':') == c) {
            host = a.substr(0, c);
            port = std::atoi(a.c_str() + c + 1);
        } else if (a.find(' ') != std::string::npos) {  // "host port"
            size_t s = a.find(' ');
            host = a.substr(0, s);
            port = std::atoi(a.c_str() + s + 1);
        } else host = a;
    }
    return !host.empty() && port > 0 && port < 65536;
}
