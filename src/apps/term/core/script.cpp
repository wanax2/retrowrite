// script.cpp - see script.h
#include "script.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include "xfer.h"
#include "terminal.h"

static std::string upperS(std::string s) {
    for (auto& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

std::string scriptControls(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '^' && i + 1 < s.size()) {
            char n = s[i + 1];
            if (n == '^') {
                o += '^';
                ++i;
                continue;
            }
            unsigned char u = (unsigned char)std::toupper((unsigned char)n);
            if (u >= '@' && u <= '_') {
                o += (char)(u - '@');
                ++i;
                continue;
            }
            if (n == '?') {
                o += '\x7f';
                ++i;
                continue;
            }
        }
        if (c == '\\' && i + 1 < s.size()) {
            char n = s[++i];
            switch (n) {
                case 'r': o += '\r'; break;
                case 'n': o += '\n'; break;
                case 't': o += '\t'; break;
                case 'e': o += '\x1b'; break;
                default: o += n; break;
            }
            continue;
        }
        o += c;
    }
    return o;
}

std::string Script::expand(const std::string& s, const std::map<std::string, std::string>& vars) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%') {
            size_t j = s.find('%', i + 1);
            if (j == i + 1) {  // %% = a percent sign
                o += '%';
                i = j;
                continue;
            }
            if (j != std::string::npos) {
                std::string key = upperS(s.substr(i + 1, j - i - 1));
                bool ident = !key.empty() && std::all_of(key.begin(), key.end(), [](char c) {
                    return std::isalnum((unsigned char)c) || c == '_';
                });
                if (ident) {
                    if (key == "DATE" || key == "TIME") {
                        std::time_t t = std::time(nullptr);
                        std::tm* lt = std::localtime(&t);
                        char b[32];
                        if (lt) std::strftime(b, sizeof b, key == "DATE" ? "%m-%d-%Y" : "%H:%M:%S", lt);
                        else b[0] = 0;
                        o += b;
                    } else {
                        auto it = vars.find(key);
                        if (it != vars.end()) o += it->second;
                    }
                    i = j;
                    continue;
                }
            }
        }
        o += s[i];
    }
    return o;
}

bool Script::load(const std::string& text, const std::string& nm, std::string& err) {
    name = nm;
    lines.clear();
    labels.clear();
    int src = 0;
    size_t a = 0;
    while (a <= text.size()) {
        size_t b = text.find('\n', a);
        std::string raw = text.substr(a, b == std::string::npos ? std::string::npos : b - a);
        a = b == std::string::npos ? text.size() + 1 : b + 1;
        ++src;
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        // tokens
        Line l;
        l.src = src;
        size_t i = 0;
        std::vector<std::string> toks;
        std::vector<bool> q;
        while (i < raw.size()) {
            char c = raw[i];
            if (c == ' ' || c == '\t' || c == ',') {
                ++i;
                continue;
            }
            if (c == ';' ) break;  // comment
            if (c == '"') {
                std::string t;
                ++i;
                while (i < raw.size() && raw[i] != '"') {
                    if (raw[i] == '\\' && i + 1 < raw.size()) {
                        t += raw[i];
                        t += raw[i + 1];
                        i += 2;
                        continue;
                    }
                    t += raw[i++];
                }
                ++i;
                toks.push_back(t);
                q.push_back(true);
                continue;
            }
            std::string t;
            while (i < raw.size() && raw[i] != ' ' && raw[i] != '\t' && raw[i] != ',' && raw[i] != '"') t += raw[i++];
            toks.push_back(t);
            q.push_back(false);
        }
        if (toks.empty()) continue;
        if (!q[0] && toks[0][0] == ':') {
            labels[upperS(toks[0].substr(1))] = (int)lines.size();
            continue;
        }
        l.cmd = upperS(toks[0]);
        l.args.assign(toks.begin() + 1, toks.end());
        l.quoted.assign(q.begin() + 1, q.end());
        lines.push_back(l);
    }
    // check jumps
    for (const Line& l : lines) {
        std::string target;
        if (l.cmd == "GOTO" || l.cmd == "GOSUB") target = l.args.empty() ? "" : l.args[0];
        if (l.cmd == "IF") {
            for (size_t i = 0; i + 1 < l.args.size(); ++i)
                if (upperS(l.args[i]) == "GOTO" || upperS(l.args[i]) == "GOSUB") target = l.args[i + 1];
        }
        if (!target.empty() && target[0] == ':') target.erase(0, 1);
        if ((l.cmd == "GOTO" || l.cmd == "GOSUB" || l.cmd == "IF") && !labels.count(upperS(target))) {
            err = "Line " + std::to_string(l.src) + ": no label \"" + target + "\"";
            return false;
        }
    }
    return true;
}

void Script::start() {
    pc = 0;
    run = true;
    success = true;
    wait = W_NONE;
    stack.clear();
    whens.clear();
    recent.clear();
    error.clear();
    status = "Running " + name;
}

void Script::stop(const std::string& why) {
    if (!run) return;
    run = false;
    wait = W_NONE;
    waitAsk = false;
    status = why;
}

void Script::jump(const std::string& label0) {
    std::string label = label0;
    if (!label.empty() && label[0] == ':') label.erase(0, 1);
    auto it = labels.find(upperS(label));
    if (it == labels.end()) {
        error = "No label " + label;
        stop("Script error: " + error);
        return;
    }
    pc = it->second;
}

std::string Script::arg(const Line& l, size_t i) const {
    if (i >= l.args.size()) return "";
    return expand(l.args[i], vars);
}

bool Script::compare(const std::string& a, const std::string& op, const std::string& b) const {
    char* ea = nullptr;
    char* eb = nullptr;
    double x = std::strtod(a.c_str(), &ea), y = std::strtod(b.c_str(), &eb);
    bool num = !a.empty() && !b.empty() && ea && *ea == 0 && eb && *eb == 0;
    if (op == "=" || op == "==") return num ? x == y : upperS(a) == upperS(b);
    if (op == "<>" || op == "!=") return num ? x != y : upperS(a) != upperS(b);
    if (op == "<") return num ? x < y : upperS(a) < upperS(b);
    if (op == ">") return num ? x > y : upperS(a) > upperS(b);
    if (op == "<=") return num ? x <= y : upperS(a) <= upperS(b);
    if (op == ">=") return num ? x >= y : upperS(a) >= upperS(b);
    return false;
}

void Script::feed(const char* d, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)d[i];
        // drop ANSI sequences so colourful prompts still match
        if (escState == 1) {
            escState = c == '[' ? 2 : 0;
            continue;
        }
        if (escState == 2) {
            if (c >= 0x40 && c <= 0x7E) escState = 0;
            continue;
        }
        if (c == 0x1B) {
            escState = 1;
            continue;
        }
        if (c == 0) continue;
        char u = (char)std::toupper(c);
        recent += u;
        if (recent.size() > 512) recent.erase(0, recent.size() - 256);
        whenBuf += u;
        if (whenBuf.size() > 512) whenBuf.erase(0, whenBuf.size() - 256);
        for (const When& w : whens)
            if (!w.text.empty() && whenBuf.size() >= w.text.size() &&
                whenBuf.compare(whenBuf.size() - w.text.size(), w.text.size(), w.text) == 0) {
                host.scriptSend(w.reply);
                whenBuf.clear();
                break;
            }
    }
}

void Script::answer(const std::string& text) {
    if (!waitAsk) return;
    vars[askVar] = text;
    waitAsk = false;
    wait = W_NONE;
}

void Script::tick(int ms) {
    if (!run) return;
    switch (wait) {
        case W_FOR: {
            for (size_t i = 0; i < waitFor.size(); ++i)
                if (recent.find(waitFor[i]) != std::string::npos) {
                    vars["MATCH"] = std::to_string(i + 1);
                    success = true;
                    wait = W_NONE;
                    recent.clear();
                    break;
                }
            if (wait == W_NONE) break;
            waitMs += ms;
            if (waitLimit > 0 && waitMs >= waitLimit) {
                success = false;
                vars["MATCH"] = "0";
                wait = W_NONE;
                break;
            }
            if (!host.scriptConnected()) {
                success = false;
                wait = W_NONE;
                break;
            }
            return;
        }
        case W_PAUSE:
            waitMs += ms;
            if (waitMs < waitLimit) return;
            wait = W_NONE;
            break;
        case W_DIAL: {
            int s = host.scriptDialState();
            if (s == 0) return;
            success = s > 0;
            wait = W_NONE;
            break;
        }
        case W_XFER: {
            int s = host.scriptTransferState();
            if (s == 0) return;
            success = s > 0;
            wait = W_NONE;
            break;
        }
        case W_ASK:
            if (waitAsk) return;
            wait = W_NONE;
            break;
        default: break;
    }
    for (int n = 0; n < 2000 && run && wait == W_NONE; ++n)
        if (!step()) break;
    if (run && wait == W_NONE && pc >= (int)lines.size()) stop("Script finished");
}

bool Script::step() {
    if (pc >= (int)lines.size()) {
        stop("Script finished");
        return false;
    }
    const Line& l = lines[pc++];
    const std::string& c = l.cmd;
    auto toAll = [&](size_t from) {
        std::string s;
        for (size_t i = from; i < l.args.size(); ++i) s += arg(l, i);
        return s;
    };
    if (c == "SEND" || c == "TRANSMIT") {
        host.scriptSend(scriptControls(toAll(0)));
    } else if (c == "WAITFOR" || c == "WAIT") {
        waitFor.clear();
        int secs = timeoutSecs;
        for (size_t i = 0; i < l.args.size(); ++i) {
            if (l.quoted[i]) waitFor.push_back(upperS(scriptControls(arg(l, i))));
            else secs = std::atoi(arg(l, i).c_str());
        }
        if (waitFor.empty()) return true;
        waitLimit = secs * 1000;
        waitMs = 0;
        wait = W_FOR;
        status = "Waiting for \"" + (l.args.empty() ? std::string() : arg(l, 0)) + "\"";
        // already arrived?
        tick(0);
        return wait == W_NONE;
    } else if (c == "TIMEOUT") {
        timeoutSecs = std::max(0, std::atoi(arg(l, 0).c_str()));
    } else if (c == "PAUSE" || c == "DELAY") {
        waitLimit = (int)(std::atof(arg(l, 0).c_str()) * 1000);
        waitMs = 0;
        wait = W_PAUSE;
        status = "Pausing";
        return false;
    } else if (c == "GOTO") {
        jump(arg(l, 0));
    } else if (c == "GOSUB") {
        stack.push_back(pc);
        jump(arg(l, 0));
    } else if (c == "RETURN") {
        if (stack.empty()) {
            stop("Script finished");
            return false;
        }
        pc = stack.back();
        stack.pop_back();
    } else if (c == "IF") {
        // IF [NOT] SUCCESS|FAILURE|MATCH n|CONNECTED|a op b  GOTO|GOSUB label
        size_t i = 0;
        bool neg = false;
        if (i < l.args.size() && upperS(l.args[i]) == "NOT") {
            neg = true;
            ++i;
        }
        bool cond = false;
        std::string w = i < l.args.size() ? upperS(l.args[i]) : "";
        bool word = i < l.quoted.size() && !l.quoted[i];
        if (word && w == "SUCCESS") cond = success, ++i;
        else if (word && w == "FAILURE") cond = !success, ++i;
        else if (word && w == "CONNECTED") cond = host.scriptConnected(), ++i;
        else if (word && w == "MATCH") {
            cond = vars["MATCH"] == arg(l, i + 1);
            i += 2;
        } else if (i + 2 < l.args.size()) {
            cond = compare(arg(l, i), l.args[i + 1], arg(l, i + 2));
            i += 3;
        }
        if (neg) cond = !cond;
        if (cond && i + 1 < l.args.size()) {
            std::string how = upperS(l.args[i]);
            if (how == "GOSUB") stack.push_back(pc);
            jump(l.args[i + 1]);
        }
    } else if (c == "SET" || c == "ASSIGN") {
        std::string v = upperS(l.args.empty() ? "" : l.args[0]);
        size_t from = l.args.size() > 1 && l.args[1] == "=" ? 2 : 1;
        vars[v] = toAll(from);
    } else if (c == "INC" || c == "DEC") {
        std::string v = upperS(l.args.empty() ? "" : l.args[0]);
        long n = std::atol(vars[v].c_str()) + (c == "INC" ? 1 : -1);
        vars[v] = std::to_string(n);
    } else if (c == "ASK" || c == "INPUT") {
        askVar = upperS(l.args.empty() ? "ANSWER" : l.args[0]);
        bool pw = l.args.size() > 2 && upperS(l.args[2]) == "PASSWORD";
        waitAsk = true;
        wait = W_ASK;
        status = "Waiting for your answer";
        host.scriptAsk(scriptControls(arg(l, 1)), pw);
        return false;
    } else if (c == "DISPLAY" || c == "ECHO" || c == "PRINT") {
        host.scriptDisplay(scriptControls(toAll(0)));
    } else if (c == "MESSAGE") {
        host.scriptMessage(scriptControls(toAll(0)));
    } else if (c == "BEEP") {
        host.scriptBeep();
    } else if (c == "CLEAR" || c == "CLS") {
        host.scriptClear();
    } else if (c == "DIAL" || c == "CONNECT") {
        if (!host.scriptDial(arg(l, 0))) {
            success = false;
            return true;
        }
        wait = W_DIAL;
        status = "Dialing " + arg(l, 0);
        return false;
    } else if (c == "HANGUP") {
        host.scriptHangup();
    } else if (c == "EMULATION" || c == "TERMINAL") {
        int e = emuByName(arg(l, 0));
        if (e >= 0) host.scriptEmulation(e);
    } else if (c == "DOWNLOAD" || c == "UPLOAD" || c == "RECEIVE" || c == "SENDFILE") {
        bool up = c == "UPLOAD" || c == "SENDFILE";
        std::string p = upperS(arg(l, 0));
        int proto = p.size() == 1 ? protoByKey(p[0]) : -1;
        if (proto < 0) {
            static const char* names[] = {"XMODEM", "XMODEM-CRC", "XMODEM-1K", "XMODEM-1K-G", "YMODEM", "YMODEM-G", "ZMODEM", "KERMIT", "ASCII"};
            for (int k = 0; k < XP_COUNT; ++k)
                if (p == names[k]) proto = k;
        }
        if (proto < 0) proto = XP_ZMODEM;
        std::vector<std::string> files;
        for (size_t i = 1; i < l.args.size(); ++i) files.push_back(arg(l, i));
        if (!host.scriptTransfer(proto, up, files)) {
            success = false;
            return true;
        }
        wait = W_XFER;
        status = std::string(up ? "Uploading" : "Downloading") + " (" + protoName(proto) + ")";
        return false;
    } else if (c == "CAPTURE") {
        std::string w = upperS(arg(l, 0));
        host.scriptCapture(w != "OFF", arg(l, 1));
    } else if (c == "LOG") {
        host.scriptLog(scriptControls(toAll(0)));
    } else if (c == "WHEN") {
        if (!l.args.empty() && !l.quoted[0] && upperS(l.args[0]) == "CLEAR") whens.clear();
        else if (l.args.size() >= 2) whens.push_back({upperS(scriptControls(arg(l, 0))), scriptControls(arg(l, 1))});
    } else if (c == "EXECUTE" || c == "CHAIN" || c == "RUN") {
        bool ok = false;
        std::string text = host.scriptLoad(arg(l, 0), ok);
        std::string err;
        if (!ok) {
            error = "Can't read " + arg(l, 0);
            stop("Script error: " + error);
            return false;
        }
        auto keep = vars;
        if (!load(text, arg(l, 0), err)) {
            error = err;
            stop("Script error: " + err);
            return false;
        }
        start();
        vars = keep;
    } else if (c == "EXIT" || c == "QUIT" || c == "END") {
        stop("Script finished");
        return false;
    } else {
        error = "Line " + std::to_string(l.src) + ": unknown command " + l.cmd;
        stop("Script error: " + error);
        return false;
    }
    return true;
}
