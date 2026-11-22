// os2cmd.cpp - the OS/2 command processor (see os2cmd.h)
#include "os2cmd.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace os2cmd {

std::string upper(const std::string& s) {
    std::string o = s;
    for (char& c : o)
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    return o;
}

bool wild(const std::string& pat0, const std::string& name0) {
    std::string pat = upper(pat0), name = upper(name0);
    if (pat == "*.*") pat = "*";
    size_t p = 0, n = 0, star = std::string::npos, mark = 0;
    while (n < name.size()) {
        if (p < pat.size() && (pat[p] == '?' || pat[p] == name[n])) {
            ++p;
            ++n;
        } else if (p < pat.size() && pat[p] == '*') {
            star = p++;
            mark = n;
        } else if (star != std::string::npos) {
            p = star + 1;
            n = ++mark;
        } else return false;
    }
    while (p < pat.size() && (pat[p] == '*' || (pat[p] == '.' && p + 1 < pat.size() && pat[p + 1] == '*'))) ++p;
    if (p + 1 == pat.size() && pat[p] == '.' && name.find('.') == std::string::npos) return true;
    return p == pat.size();
}

std::vector<std::string> splitArgs(const std::string& s) {
    std::vector<std::string> v;
    std::string cur;
    bool q = false, any = false;
    for (char c : s) {
        if (c == '"') {
            q = !q;
            any = true;
        } else if ((c == ' ' || c == '\t') && !q) {
            if (any) v.push_back(cur);
            cur.clear();
            any = false;
        } else if (c == '/' && !q && any) {  // a switch right after a word: DIR/W, *.TXT/B
            v.push_back(cur);
            cur = "/";
            any = true;
        } else {
            cur += c;
            any = true;
        }
    }
    if (any) v.push_back(cur);
    return v;
}

std::string dateText(int d) {
    char b[16];
    snprintf(b, sizeof b, "%02d-%02d-%02d", d / 100 % 100, d % 100, d / 10000 % 100);
    return b;
}
std::string timeText(int t) {
    char b[16];
    int h = t / 60 % 24;
    snprintf(b, sizeof b, "%2d:%02d%c", h % 12 == 0 ? 12 : h % 12, t % 60, h < 12 ? 'a' : 'p');
    return b;
}

static std::string parentOf(const std::string& p) {
    size_t s = p.find_last_of('\\');
    if (s == std::string::npos) return p;
    if (s <= 2) return p.substr(0, 3);
    return p.substr(0, s);
}
static std::string leafOf(const std::string& p) {
    size_t s = p.find_last_of('\\');
    return s == std::string::npos ? p : p.substr(s + 1);
}
static std::string join(const std::string& dir, const std::string& name) {
    return dir.size() == 3 ? dir + name : dir + "\\" + name;
}

// ================================================================ MemFs
MemFs::MemFs() { addDir("C:\\"); }
void MemFs::addDir(const std::string& p) {
    nodes[upper(p)].dir = true;
    names[upper(p)] = p;
}
void MemFs::addFile(const std::string& p, const std::string& data) {
    Node& n = nodes[upper(p)];
    n.dir = false;
    n.data = data;
    names[upper(p)] = p;
}
bool MemFs::list(const std::string& dir, std::vector<FsEntry>& out) {
    auto it = nodes.find(upper(dir));
    if (it == nodes.end() || !it->second.dir) return false;
    out.clear();
    std::string key = upper(dir);
    for (auto& kv : nodes) {
        if (kv.first == key || kv.first.size() <= 3) continue;
        if (parentOf(kv.first) != key) continue;
        FsEntry e;
        e.name = leafOf(names[kv.first]);
        e.dir = kv.second.dir;
        e.size = kv.second.data.size();
        e.date = kv.second.date;
        e.minutes = kv.second.minutes;
        out.push_back(e);
    }
    return true;
}
bool MemFs::stat(const std::string& p, FsEntry& e) {
    auto it = nodes.find(upper(p));
    if (it == nodes.end()) return false;
    e.name = leafOf(names[it->first]);
    e.dir = it->second.dir;
    e.size = it->second.data.size();
    e.date = it->second.date;
    e.minutes = it->second.minutes;
    return true;
}
bool MemFs::mkdir(const std::string& p) {
    if (nodes.count(upper(p))) return false;
    auto par = nodes.find(upper(parentOf(p)));
    if (par == nodes.end() || !par->second.dir) return false;
    addDir(p);
    return true;
}
bool MemFs::rmdir(const std::string& p) {
    std::vector<FsEntry> v;
    if (!list(p, v) || !v.empty() || upper(p).size() <= 3) return false;
    nodes.erase(upper(p));
    return true;
}
bool MemFs::remove(const std::string& p) {
    auto it = nodes.find(upper(p));
    if (it == nodes.end() || it->second.dir) return false;
    nodes.erase(it);
    return true;
}
bool MemFs::rename(const std::string& a, const std::string& b) {
    auto it = nodes.find(upper(a));
    if (it == nodes.end() || (nodes.count(upper(b)) && upper(a) != upper(b))) return false;
    auto par = nodes.find(upper(parentOf(b)));
    if (par == nodes.end() || !par->second.dir) return false;
    Node n = it->second;
    std::string ka = upper(a);
    // a directory takes its contents along
    std::vector<std::pair<std::string, Node>> moved;
    for (auto& kv : nodes)
        if (kv.first.size() > ka.size() && kv.first.compare(0, ka.size() + 1, ka + "\\") == 0) moved.push_back(kv);
    nodes.erase(ka);
    for (auto& m : moved) nodes.erase(m.first);
    nodes[upper(b)] = n;
    names[upper(b)] = b;
    for (auto& m : moved) {
        std::string nk = upper(b) + m.first.substr(ka.size());
        nodes[nk] = m.second;
        names[nk] = b + names[m.first].substr(ka.size());
    }
    return true;
}
bool MemFs::copy(const std::string& a, const std::string& b) {
    auto it = nodes.find(upper(a));
    if (it == nodes.end() || it->second.dir) return false;
    auto par = nodes.find(upper(parentOf(b)));
    if (par == nodes.end() || !par->second.dir) return false;
    auto t = nodes.find(upper(b));
    if (t != nodes.end() && t->second.dir) return false;
    Node n = it->second;
    nodes[upper(b)] = n;
    if (!names.count(upper(b))) names[upper(b)] = b;
    return true;
}
bool MemFs::read(const std::string& p, std::string& data) {
    auto it = nodes.find(upper(p));
    if (it == nodes.end() || it->second.dir) return false;
    data = it->second.data;
    return true;
}
bool MemFs::write(const std::string& p, const std::string& data, bool append) {
    auto par = nodes.find(upper(parentOf(p)));
    if (par == nodes.end() || !par->second.dir) return false;
    auto it = nodes.find(upper(p));
    if (it != nodes.end() && it->second.dir) return false;
    if (it == nodes.end() || !append) addFile(p, data);
    else it->second.data += data;
    return true;
}
bool MemFs::driveExists(char d) {
    std::string r = std::string(1, (char)toupper(d)) + ":\\";
    return nodes.count(r) > 0;
}

// ================================================================ Shell
Shell::Shell(Fs& f, bool dosSession) : fs(f), dos(dosSession) {
    for (char d = 'A'; d <= 'Z'; ++d) curDir[d] = "\\";
    env["COMSPEC"] = dos ? "C:\\OS2\\MDOS\\COMMAND.COM" : "C:\\OS2\\CMD.EXE";
    env["PROMPT"] = dos ? "$p$g" : "$i[$p]";
    env["PATH"] = dos ? "C:\\OS2;C:\\OS2\\MDOS;C:\\" : "C:\\OS2;C:\\OS2\\SYSTEM;C:\\OS2\\MDOS\\WINOS2;C:\\OS2\\INSTALL;C:\\;C:\\OS2\\MDOS;C:\\OS2\\APPS";
}

bool Shell::helpLine() const {
    auto it = env.find("PROMPT");
    return !dos && it != env.end() && upper(it->second).find("$I") != std::string::npos;
}

std::string Shell::cwd() const {
    auto it = curDir.find(drive);
    std::string d = it == curDir.end() ? "\\" : it->second;
    return std::string(1, drive) + ":" + d;
}

std::string Shell::resolve(const std::string& p0) const {
    std::string p = p0;
    p.erase(std::remove(p.begin(), p.end(), '"'), p.end());
    for (char& c : p)
        if (c == '/') c = '\\';
    char d = drive;
    if (p.size() >= 2 && p[1] == ':' && isalpha((unsigned char)p[0])) {
        d = (char)toupper(p[0]);
        p = p.substr(2);
    }
    std::string base;
    if (!p.empty() && p[0] == '\\') base = p;
    else {
        auto it = curDir.find(d);
        base = (it == curDir.end() ? std::string("\\") : it->second) + "\\" + p;
    }
    std::vector<std::string> parts;
    size_t a = 0;
    while (a <= base.size()) {
        size_t e = base.find('\\', a);
        std::string seg = base.substr(a, e == std::string::npos ? std::string::npos : e - a);
        if (seg == "..") {
            if (!parts.empty()) parts.pop_back();
        } else if (!seg.empty() && seg != ".") parts.push_back(seg);
        if (e == std::string::npos) break;
        a = e + 1;
    }
    std::string r = std::string(1, d) + ":\\";
    for (size_t i = 0; i < parts.size(); ++i) r += (i ? "\\" : "") + parts[i];
    return r;
}

std::string Shell::promptText() const {
    if (!echo) return "";
    auto it = env.find("PROMPT");
    std::string pr = it == env.end() ? "" : it->second, o;
    int date = 0, mins = 0, secs = 0;
    if (clock) clock(date, mins, secs);
    for (size_t i = 0; i < pr.size(); ++i) {
        if (pr[i] != '$' || i + 1 >= pr.size()) {
            o += pr[i];
            continue;
        }
        char c = (char)toupper(pr[++i]);
        char b[32];
        switch (c) {
            case 'P': o += cwd(); break;
            case 'G': o += '>'; break;
            case 'L': o += '<'; break;
            case 'B': o += '|'; break;
            case 'Q': o += '='; break;
            case 'N': o += drive; break;
            case '$': o += '$'; break;
            case '_': o += '\n'; break;
            case 'V': o += "The Operating System/2 Version is 2.10"; break;
            case 'D':
                snprintf(b, sizeof b, "%02d-%02d-%04d", date / 100 % 100, date % 100, date / 10000);
                o += b;
                break;
            case 'T':
                snprintf(b, sizeof b, "%2d:%02d:%02d.00", mins / 60, mins % 60, secs);
                o += b;
                break;
            case 'I': case 'E': case 'H': default: break;  // $i: the help line at the top of the window
        }
    }
    return o;
}

void Shell::print(const std::string& s) {
    if (capturing) capture += s;
    else if (out) out(s);
}

void Shell::sys(int code, const std::string& msg) {
    if (msdos) {  // COMMAND.COM says it plainly
        if (out) out((code == 1041 ? std::string("Bad command or file name") : code == 2 ? std::string("File not found") : msg) + "\n");
        return;
    }
    char b[16];
    snprintf(b, sizeof b, "SYS%04d: ", code);
    if (out) out(std::string(b) + msg + "\n");  // errors are not redirected
}

void Shell::reply(bool yes) {
    auto f = answer;
    asking.clear();
    answer = nullptr;
    if (out) out(yes ? "Y\n" : "N\n");
    if (f) f(yes);
}

std::vector<FsEntry> Shell::matches(const std::string& abs, std::string& dirOut) {
    std::vector<FsEntry> v, all;
    FsEntry e;
    std::string dir, pat;
    if (fs.stat(abs, e) && e.dir) {
        dir = abs;
        pat = "*";
    } else {
        dir = parentOf(abs);
        pat = leafOf(abs);
    }
    dirOut = dir;
    if (!fs.list(dir, all)) return v;
    for (const FsEntry& x : all)
        if (wild(pat, x.name)) v.push_back(x);
    std::sort(v.begin(), v.end(), [](const FsEntry& a, const FsEntry& b) { return upper(a.name) < upper(b.name); });
    return v;
}

void Shell::exec(const std::string& line0) {
    std::string line = line0;
    while (!line.empty() && (line.back() == ' ' || line.back() == '\r' || line.back() == '\n')) line.pop_back();
    size_t a = line.find_first_not_of(" \t@");
    if (a == std::string::npos) return;
    line = line.substr(a);
    // a pipe or input redirection: the whole line goes to the system's command processor
    {
        bool q = false;
        for (char c : line) {
            if (c == '"') q = !q;
            if ((c == '|' || c == '<') && !q && external && external(line)) return;
        }
    }
    // a drive by itself: D:
    if (line.size() == 2 && line[1] == ':' && isalpha((unsigned char)line[0])) {
        char d = (char)toupper(line[0]);
        if (!fs.driveExists(d)) sys(15, "The system cannot find the drive specified.");
        else drive = d;
        return;
    }
    // the command word: letters (and digits), so CD.. and CD\ work
    size_t e = 0;
    while (e < line.size() && (isalnum((unsigned char)line[e]) || line[e] == '_' || line[e] == '-')) ++e;
    std::string cmd = upper(line.substr(0, e));
    std::string rest = line.substr(e);
    static const char* builtins[] = {"CD", "CHDIR", "CLS", "COPY", "DATE", "DEL", "ERASE", "DIR", "ECHO", "EXIT", "HELP", "MD",
                                     "MKDIR", "MOVE", "PATH", "PROMPT", "RD", "RMDIR", "REN", "RENAME", "REM", "SET", "TIME", "TYPE",
                                     "VER", "VOL", "START", "E", "EPM", "EDIT"};
    bool isBuiltin = false;
    for (const char* b : builtins) isBuiltin = isBuiltin || cmd == b;
    if (cmd == "EDIT" && !dos) isBuiltin = false;
    if (cmd == "EPM" && dos) isBuiltin = false;
    bool sep = rest.empty() || rest[0] == ' ' || rest[0] == '\t' || rest[0] == '.' || rest[0] == '\\' || rest[0] == '/';
    if (!isBuiltin || !sep || (!rest.empty() && rest[0] == '.' && cmd != "CD" && cmd != "CHDIR" && cmd != "ECHO")) {
        if (external && external(line)) return;
        std::string word = line.substr(0, line.find(' '));
        sys(1041, "The name " + word + " is not recognized as an internal or external command, operable program or batch file.");
        return;
    }
    // redirection of a built-in's output: > file, >> file
    std::string target;
    bool append = false;
    if (cmd != "ECHO" || rest.find('>') != std::string::npos) {
        bool q = false;
        for (size_t i = 0; i < rest.size(); ++i) {
            if (rest[i] == '"') q = !q;
            if (rest[i] == '>' && !q) {
                append = i + 1 < rest.size() && rest[i + 1] == '>';
                target = rest.substr(i + (append ? 2 : 1));
                rest = rest.substr(0, i);
                while (!rest.empty() && rest.back() == ' ') rest.pop_back();
                size_t t0 = target.find_first_not_of(' ');
                target = t0 == std::string::npos ? "" : target.substr(t0);
                while (!target.empty() && target.back() == ' ') target.pop_back();
                break;
            }
        }
    }
    if (!target.empty()) {
        capturing = true;
        capture.clear();
    }
    builtin(cmd, rest, splitArgs(rest));
    if (!target.empty()) {
        capturing = false;
        if (!fs.write(resolve(target), capture, append)) sys(5, "Access is denied.");
    }
}

void Shell::builtin(const std::string& cmd, const std::string& rest0, const std::vector<std::string>& args) {
    std::string rest = rest0;
    size_t r0 = rest.find_first_not_of(" \t");
    std::string text = r0 == std::string::npos ? "" : rest.substr(r0);
    if (cmd == "REM") return;
    if (cmd == "CLS") {
        if (cls) cls();
        return;
    }
    if (cmd == "EXIT") {
        exitRequested = true;
        return;
    }
    if (cmd == "VER") {
        print(msdos ? "\nMS-DOS Version 5.00\n\n" : "\nThe Operating System/2 Version is 2.10\n\n");
        return;
    }
    if (cmd == "ECHO") {
        std::string u = upper(text);
        if (!rest.empty() && rest[0] == '.') print(rest.substr(1) + "\n");
        else if (u == "ON") echo = true;
        else if (u == "OFF") echo = false;
        else if (text.empty()) print(std::string("ECHO is ") + (echo ? "on" : "off") + ".\n");
        else print(text + "\n");
        return;
    }
    if (cmd == "CD" || cmd == "CHDIR") {
        std::string p = text;
        if (p.empty()) {
            print(cwd() + "\n");
            return;
        }
        if (p.size() == 2 && p[1] == ':') {
            char d = (char)toupper(p[0]);
            if (!fs.driveExists(d)) sys(15, "The system cannot find the drive specified.");
            else print(std::string(1, d) + ":" + curDir[d] + "\n");
            return;
        }
        std::string abs = resolve(p);
        FsEntry e;
        if (!fs.stat(abs, e) || !e.dir) {
            sys(3, "The system cannot find the path specified.");
            return;
        }
        curDir[abs[0]] = abs.substr(2);
        return;
    }
    if (cmd == "MD" || cmd == "MKDIR") {
        if (args.empty()) return sys(1003, "The syntax of the command is incorrect.");
        for (const std::string& a : args) {
            FsEntry e;
            std::string abs = resolve(a);
            if (fs.stat(abs, e)) sys(183, "A subdirectory or file " + a + " already exists.");
            else if (!fs.mkdir(abs)) sys(3, "The system cannot find the path specified.");
        }
        return;
    }
    if (cmd == "RD" || cmd == "RMDIR") {
        if (args.empty()) return sys(1003, "The syntax of the command is incorrect.");
        for (const std::string& a : args) {
            std::string abs = resolve(a);
            FsEntry e;
            std::vector<FsEntry> v;
            if (!fs.stat(abs, e) || !e.dir) sys(3, "The system cannot find the path specified.");
            else if (upper(abs) == upper(cwd())) sys(16, "The directory cannot be removed.");
            else if (fs.list(abs, v) && !v.empty()) sys(145, "The directory is not empty.");
            else if (!fs.rmdir(abs)) sys(5, "Access is denied.");
        }
        return;
    }
    if (cmd == "DIR") return dir(args);
    if (cmd == "COPY") return copyCmd(args, false);
    if (cmd == "MOVE") return copyCmd(args, true);
    if (cmd == "DEL" || cmd == "ERASE") return del(args);
    if (cmd == "REN" || cmd == "RENAME") {
        if (args.size() != 2) return sys(1003, "The syntax of the command is incorrect.");
        std::string dirp;
        std::string abs = resolve(args[0]);
        std::vector<FsEntry> m = matches(abs, dirp);
        FsEntry st;
        if (fs.stat(abs, st)) m = {st}, dirp = parentOf(abs);
        if (m.empty()) return sys(2, "The system cannot find the file specified.");
        for (const FsEntry& f : m) {
            // the new name may use ? and * to keep parts of the old one (REN *.TXT *.BAK)
            std::string nn = args[1], o = f.name, res;
            if (nn.find_first_of("*?") != std::string::npos) {
                std::string ob = o.substr(0, o.rfind('.') == std::string::npos ? o.size() : o.rfind('.'));
                std::string oe = o.rfind('.') == std::string::npos ? "" : o.substr(o.rfind('.') + 1);
                std::string nb = nn.substr(0, nn.rfind('.') == std::string::npos ? nn.size() : nn.rfind('.'));
                std::string ne = nn.rfind('.') == std::string::npos ? "" : nn.substr(nn.rfind('.') + 1);
                auto part = [](const std::string& pat, const std::string& old) {
                    if (pat == "*") return old;
                    std::string r;
                    for (size_t i = 0; i < pat.size(); ++i) r += pat[i] == '?' ? (i < old.size() ? old[i] : '\0') : pat[i];
                    r.erase(std::remove(r.begin(), r.end(), '\0'), r.end());
                    return r;
                };
                res = part(nb, ob);
                std::string ext = part(ne, oe);
                if (!ext.empty()) res += "." + ext;
            } else res = nn;
            if (res.find_first_of("\\:") != std::string::npos) return sys(1003, "The syntax of the command is incorrect.");
            FsEntry ex;
            std::string to = join(dirp, res);
            if (fs.stat(to, ex) && upper(to) != upper(join(dirp, f.name))) sys(5, "A duplicate file name exists, or the file cannot be found.");
            else if (!fs.rename(join(dirp, f.name), to)) sys(5, "Access is denied.");
        }
        return;
    }
    if (cmd == "TYPE") {
        if (args.empty()) return sys(1003, "The syntax of the command is incorrect.");
        for (const std::string& a : args) {
            std::string dirp;
            std::vector<FsEntry> m = matches(resolve(a), dirp);
            m.erase(std::remove_if(m.begin(), m.end(), [](const FsEntry& f) { return f.dir; }), m.end());
            if (m.empty()) {
                sys(2, "The system cannot find the file specified.");
                continue;
            }
            for (const FsEntry& f : m) {
                std::string data;
                if (!fs.read(join(dirp, f.name), data)) {
                    sys(5, "Access is denied.");
                    continue;
                }
                if (m.size() > 1 || args.size() > 1) print("\n" + join(dirp, f.name) + "\n\n");
                size_t z = data.find('\x1A');
                if (z != std::string::npos) data.resize(z);
                std::string o;
                for (char c : data)
                    if (c != '\r') o += c;
                print(o);
                if (!o.empty() && o.back() != '\n') print("\n");
            }
        }
        return;
    }
    if (cmd == "VOL") {
        char d = drive;
        if (!args.empty() && args[0].size() >= 2 && args[0][1] == ':') d = (char)toupper(args[0][0]);
        if (!fs.driveExists(d)) return sys(15, "The system cannot find the drive specified.");
        std::string lb = fs.label(d);
        char b[96];
        print("\n");
        if (lb.empty()) print(std::string(" The disk in drive ") + d + " has no volume label.\n");
        else print(std::string(" The volume label in drive ") + d + " is " + lb + ".\n");
        uint32_t s = fs.serial(d);
        snprintf(b, sizeof b, " The Volume Serial Number is %04X-%04X\n\n", (unsigned)(s >> 16), (unsigned)(s & 0xFFFF));
        print(b);
        return;
    }
    if (cmd == "DATE" || cmd == "TIME") {
        int date = 0, mins = 0, secs = 0;
        if (clock) clock(date, mins, secs);
        char b[96];
        if (cmd == "DATE") {
            static const char* wd[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
            int y = date / 10000, m = date / 100 % 100, d = date % 100;
            // the weekday (Sakamoto)
            static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
            int yy = m < 3 ? y - 1 : y;
            int w = (yy + yy / 4 - yy / 100 + yy / 400 + t[(m + 11) % 12] + d) % 7;
            snprintf(b, sizeof b, "The current date is: %s %02d-%02d-%04d\n", wd[w], m, d, y);
        } else snprintf(b, sizeof b, "The current time is: %2d:%02d:%02d.00\n", mins / 60, mins % 60, secs);
        print(b);
        if (!text.empty()) sys(5, "The date and time can be changed only in Windows.");
        return;
    }
    if (cmd == "SET") {
        if (text.empty()) {
            for (auto& kv : env) print(kv.first + "=" + kv.second + "\n");
            return;
        }
        size_t eq = text.find('=');
        if (eq == std::string::npos) {
            std::string k = upper(text);
            bool any = false;
            for (auto& kv : env)
                if (kv.first.compare(0, k.size(), k) == 0) {
                    print(kv.first + "=" + kv.second + "\n");
                    any = true;
                }
            if (!any) sys(1003, "The syntax of the command is incorrect.");
            return;
        }
        std::string k = upper(text.substr(0, eq)), v = text.substr(eq + 1);
        if (v.empty()) env.erase(k);
        else env[k] = v;
        return;
    }
    if (cmd == "PATH") {
        if (text.empty()) print("PATH=" + env["PATH"] + "\n");
        else if (text == ";") env.erase("PATH");
        else env["PATH"] = text;
        return;
    }
    if (cmd == "PROMPT") {
        env["PROMPT"] = text.empty() ? (dos ? "$p$g" : "$i[$p]") : text;
        return;
    }
    if (cmd == "HELP") return help(args);
    if (cmd == "START" || cmd == "E" || cmd == "EPM" || cmd == "EDIT") {
        if (launch) launch(cmd, text);
        return;
    }
}

void Shell::dir(const std::vector<std::string>& args) {
    bool wide = false, bare = false;
    std::vector<std::string> paths;
    for (const std::string& a : args) {
        std::string u = upper(a);
        if (u == "/W") wide = true;
        else if (u == "/B") bare = true;
        else if (!u.empty() && u[0] == '/') continue;  // /P /O /A ...: accepted
        else paths.push_back(a);
    }
    if (paths.empty()) paths.push_back(".");
    for (const std::string& p : paths) {
        std::string abs = resolve(p), dirp;
        char d = abs[0];
        if (!fs.driveExists(d)) {
            sys(15, "The system cannot find the drive specified.");
            continue;
        }
        std::vector<FsEntry> m = matches(abs, dirp);
        FsEntry st;
        if (!fs.stat(dirp, st) && dirp.size() > 3) {
            sys(3, "The system cannot find the path specified.");
            continue;
        }
        bool all = upper(dirp) == upper(abs) || leafOf(abs) == "*" || leafOf(abs) == "*.*";
        if (all && dirp.size() > 3) {  // . and .. as OS/2 shows them
            FsEntry dot = st, dd = st;
            dot.name = ".";
            dd.name = "..";
            dot.dir = dd.dir = true;
            m.insert(m.begin(), dd);
            m.insert(m.begin(), dot);
        }
        if (bare) {
            for (const FsEntry& f : m)
                if (f.name != "." && f.name != "..") print(f.name + "\n");
            if (m.empty()) sys(2, "The system cannot find the file specified.");
            continue;
        }
        std::string lb = fs.label(d);
        char b[160];
        print("\n");
        if (lb.empty()) print(std::string(" The disk in drive ") + d + " has no volume label.\n");
        else print(std::string(" The volume label in drive ") + d + " is " + lb + ".\n");
        uint32_t s = fs.serial(d);
        snprintf(b, sizeof b, " The Volume Serial Number is %04X-%04X\n", (unsigned)(s >> 16), (unsigned)(s & 0xFFFF));
        print(b);
        print(" Directory of " + dirp + "\n\n");
        if (m.empty()) {
            sys(2, "The system cannot find the file specified.");
            continue;
        }
        uint64_t used = 0;
        int n = 0;
        std::string row;
        for (const FsEntry& f : m) {
            ++n;
            used += f.dir ? 0 : f.size;
            if (wide) {
                std::string nm = f.dir ? "[" + f.name + "]" : f.name;
                if (nm.size() > 15) nm = nm.substr(0, 14) + "~";
                row += nm + std::string(16 - nm.size(), ' ');
                if (row.size() >= 80) {
                    print(row.substr(0, 79) + "\n");
                    row.clear();
                }
                continue;
            }
            if (f.dir) snprintf(b, sizeof b, "%s %s     <DIR>      0  %s\n", dateText(f.date).c_str(), timeText(f.minutes).c_str(), f.name.c_str());
            else
                snprintf(b, sizeof b, "%s %s %9llu      0  %s\n", dateText(f.date).c_str(), timeText(f.minutes).c_str(),
                         (unsigned long long)f.size, f.name.c_str());
            print(b);
        }
        if (!row.empty()) print(row + "\n");
        snprintf(b, sizeof b, "%9d file(s) %10llu bytes used\n%30llu bytes free\n", n, (unsigned long long)used,
                 (unsigned long long)fs.freeBytes(d));
        print(b);
    }
}

void Shell::copyCmd(const std::vector<std::string>& args0, bool move) {
    std::vector<std::string> args;
    for (const std::string& a : args0)
        if (a.empty() || a[0] != '/') args.push_back(a);
    if (args.empty() || args.size() > 2) return sys(1003, "The syntax of the command is incorrect.");
    std::string dirp;
    std::string src = resolve(args[0]);
    std::vector<FsEntry> m = matches(src, dirp);
    m.erase(std::remove_if(m.begin(), m.end(), [](const FsEntry& f) { return f.dir; }), m.end());
    if (m.empty()) return sys(2, "The system cannot find the file specified.");
    std::string dst = args.size() > 1 ? resolve(args[1]) : cwd();
    FsEntry de;
    bool toDir = fs.stat(dst, de) && de.dir;
    if (!toDir && m.size() > 1 && leafOf(dst).find_first_of("*?") == std::string::npos)
        return sys(1003, "The syntax of the command is incorrect.");
    int n = 0;
    for (const FsEntry& f : m) {
        std::string from = join(dirp, f.name);
        std::string to = toDir ? join(dst, f.name) : dst;
        if (!toDir && leafOf(dst).find_first_of("*?") != std::string::npos) to = join(parentOf(dst), f.name);
        if (upper(from) == upper(to)) {
            sys(32, "The file cannot be copied onto itself.");
            continue;
        }
        if (!toDir || m.size() > 1) print(from + "\n");
        bool ok = move ? fs.rename(from, to) : fs.copy(from, to);
        if (ok) ++n;
        else sys(5, "Access is denied.");
    }
    char b[64];
    snprintf(b, sizeof b, "%9d file(s) %s.\n", n, move ? "moved" : "copied");
    print(b);
}

void Shell::del(const std::vector<std::string>& args0) {
    std::vector<std::string> args;
    for (const std::string& a : args0)
        if (a.empty() || a[0] != '/') args.push_back(a);
    if (args.empty()) return sys(1003, "The syntax of the command is incorrect.");
    for (const std::string& a : args) {
        std::string abs = resolve(a), dirp;
        FsEntry st;
        bool isDir = fs.stat(abs, st) && st.dir;
        std::vector<FsEntry> m = matches(abs, dirp);
        m.erase(std::remove_if(m.begin(), m.end(), [](const FsEntry& f) { return f.dir; }), m.end());
        if (m.empty()) {
            sys(2, "The system cannot find the file specified.");
            continue;
        }
        std::string leaf = leafOf(abs);
        auto doIt = [this, m, dirp]() {
            for (const FsEntry& f : m)
                if (!fs.remove(join(dirp, f.name))) sys(5, "Access is denied.");
        };
        if (isDir || leaf == "*" || leaf == "*.*") {
            asking = "Are you sure (Y/N)? ";
            if (out) out(asking);
            answer = [doIt](bool yes) {
                if (yes) doIt();
            };
            return;  // the rest waits for the answer
        }
        doIt();
    }
}

void Shell::help(const std::vector<std::string>& args) {
    static const std::vector<std::pair<const char*, const char*>> syntax = {
        {"CD", "CD [drive:][path]          shows or changes the current directory"},
        {"CLS", "CLS                        clears the screen"},
        {"COPY", "COPY source [target]       copies files (wildcards * and ? work)"},
        {"DATE", "DATE                       shows the date"},
        {"DEL", "DEL [drive:][path]name     deletes files (ERASE is the same)"},
        {"DIR", "DIR [path] [/W] [/B]       lists a directory (/W wide, /B names only)"},
        {"ECHO", "ECHO [ON | OFF | text]     shows text, or turns the prompt on or off"},
        {"EXIT", "EXIT                       closes the window"},
        {"MD", "MD [drive:]path            makes a directory (MKDIR)"},
        {"MOVE", "MOVE source target         moves files to another directory"},
        {"PATH", "PATH [path;path...]        shows or sets where programs are found"},
        {"PROMPT", "PROMPT [text]              sets the prompt ($p directory, $i help line)"},
        {"RD", "RD [drive:]path            removes an empty directory (RMDIR)"},
        {"REN", "REN name newname           renames files (RENAME)"},
        {"SET", "SET [name=[value]]         shows or sets environment variables"},
        {"START", "START program [arguments]  starts a program in its own window"},
        {"TIME", "TIME                       shows the time"},
        {"TYPE", "TYPE file...               shows what is in text files"},
        {"VER", "VER                        shows the OS/2 version"},
        {"VOL", "VOL [drive:]               shows a disk's label and serial number"},
        {"E", "E [file]                   edits the file in the OS/2 System Editor"},
        {"EPM", "EPM [file]                 edits the file in the Enhanced Editor"},
        {"EDIT", "EDIT [file]                edits the file in the MS-DOS Editor (DOS window)"},
    };
    if (args.empty()) {
        print("\nThese commands are built into the command processor. Type HELP and a\n"
              "command name for its syntax. Other commands are run by Windows' own\n"
              "command processor and show their output here.\n\n");
        for (auto& s : syntax) {
            if ((std::string(s.first) == "EPM" && dos) || (std::string(s.first) == "EDIT" && !dos)) continue;
            print("  " + std::string(s.second) + "\n");
        }
        if (!dos) print("\n  HELP ON / HELP OFF         shows or hides the help line at the top\n");
        print("\n");
        return;
    }
    std::string u = upper(args[0]);
    if (u == "ON" || u == "OFF") {
        std::string p = env["PROMPT"];
        std::string up = upper(p);
        size_t at = up.find("$I");
        if (u == "ON" && at == std::string::npos) env["PROMPT"] = "$i" + p;
        if (u == "OFF" && at != std::string::npos) env["PROMPT"] = p.erase(at, 2);
        return;
    }
    if (u == "CHDIR") u = "CD";
    if (u == "ERASE") u = "DEL";
    if (u == "MKDIR") u = "MD";
    if (u == "RMDIR") u = "RD";
    if (u == "RENAME") u = "REN";
    for (auto& s : syntax)
        if (u == s.first) {
            print(std::string(s.second) + "\n");
            return;
        }
    print("HELP: " + args[0] + " is not a built-in command. Try " + args[0] + " /? for Windows' own help.\n");
}

}  // namespace os2cmd
