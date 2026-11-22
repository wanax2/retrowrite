// os2cmd.h - the OS/2 2.1 command processor (CMD.EXE) of an "OS/2 Window", and COMMAND.COM of a
// "DOS Window": the prompt ([C:\] with the help line, or C:\>), per-drive current directories,
// and the built-in commands - CD, DIR, COPY, MOVE, DEL, REN, MD, RD, TYPE, VOL, VER, DATE, TIME,
// ECHO, SET, PATH, PROMPT, CLS, HELP, EXIT, START, E and EPM - with OS/2's messages. Output of a
// built-in can be redirected (> and >>). Anything else is handed to `external` (the look runs it
// through the real command interpreter and shows its output).
//
// The files are reached through Fs, so the shell can be tested on a made-up disk; the look gives it
// one on the real Windows drives. Paths look like C:\DIR\FILE.TXT. Strings are UTF-8.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace os2cmd {

struct FsEntry {
    std::string name;
    bool dir = false;
    uint64_t size = 0;
    int date = 0;      // yyyymmdd
    int minutes = 0;   // time of day
};

class Fs {
public:
    virtual ~Fs() {}
    virtual bool list(const std::string& dir, std::vector<FsEntry>& out) = 0;  // false: no such directory
    virtual bool stat(const std::string& path, FsEntry& e) = 0;                // false: nothing there
    virtual bool mkdir(const std::string& path) = 0;
    virtual bool rmdir(const std::string& path) = 0;  // only an empty directory
    virtual bool remove(const std::string& path) = 0;
    virtual bool rename(const std::string& from, const std::string& to) = 0;
    virtual bool copy(const std::string& from, const std::string& to) = 0;
    virtual bool read(const std::string& path, std::string& data) = 0;
    virtual bool write(const std::string& path, const std::string& data, bool append) = 0;
    virtual bool driveExists(char d) = 0;
    virtual uint64_t freeBytes(char d) = 0;
    virtual std::string label(char d) = 0;
    virtual uint32_t serial(char d) = 0;
};

// an in-memory disk (tests)
class MemFs : public Fs {
public:
    struct Node {
        bool dir = false;
        std::string data;
        int date = 19930317, minutes = 12 * 60;
    };
    std::map<std::string, Node> nodes;   // key: upper-case full path ("C:\\OS2\\CMD.EXE"); "C:\\" is a root
    std::map<std::string, std::string> names;  // key -> the path as created (its case)
    MemFs();
    void addDir(const std::string& path);
    void addFile(const std::string& path, const std::string& data);
    bool list(const std::string& dir, std::vector<FsEntry>& out) override;
    bool stat(const std::string& path, FsEntry& e) override;
    bool mkdir(const std::string& path) override;
    bool rmdir(const std::string& path) override;
    bool remove(const std::string& path) override;
    bool rename(const std::string& from, const std::string& to) override;
    bool copy(const std::string& from, const std::string& to) override;
    bool read(const std::string& path, std::string& data) override;
    bool write(const std::string& path, const std::string& data, bool append) override;
    bool driveExists(char d) override;
    uint64_t freeBytes(char d) override { return 104857600; }
    std::string label(char d) override { return d == 'C' ? "OS2" : ""; }
    uint32_t serial(char d) override { return 0x1A2B3C4D; }
};

std::string upper(const std::string& s);
bool wild(const std::string& pattern, const std::string& name);   // * and ?, case-insensitive
std::vector<std::string> splitArgs(const std::string& s);         // spaces separate; "quoted" kept whole

class Shell {
public:
    explicit Shell(Fs& fs, bool dosSession = false);
    Fs& fs;
    bool dos;
    bool msdos = false;                          // plain MS-DOS (DESQview's Big DOS): its messages and VER
    char drive = 'C';
    std::map<char, std::string> curDir;          // per drive: "\" or "\DIR\SUB"
    std::map<std::string, std::string> env;      // upper-case names
    bool echo = true;
    bool exitRequested = false;
    bool helpLine() const;                       // PROMPT has $i: the window shows the help line

    std::function<void(const std::string& text)> out;           // what the commands print
    std::function<void()> cls;
    std::function<bool(const std::string& line)> external;      // run by the system; false: not found
    std::function<void(const std::string& prog, const std::string& args)> launch;  // E, EPM, START
    std::function<void(int& date, int& minutes, int& seconds)> clock;

    // a question that waits for Y or N (DEL *.*): answer(yes) carries on
    std::string asking;
    std::function<void(bool yes)> answer;
    void reply(bool yes);

    void exec(const std::string& line);
    std::string promptText() const;
    std::string cwd() const;                     // "C:\DIR"
    std::string resolve(const std::string& p) const;  // absolute, normalized ("C:\A\B")

private:
    std::string capture;                         // output while redirected
    bool capturing = false;
    void print(const std::string& s);
    void sys(int code, const std::string& msg);
    void builtin(const std::string& cmd, const std::string& rest, const std::vector<std::string>& args);
    void dir(const std::vector<std::string>& args);
    void copyCmd(const std::vector<std::string>& args, bool move);
    void del(const std::vector<std::string>& args);
    void help(const std::vector<std::string>& args);
    std::vector<FsEntry> matches(const std::string& absPattern, std::string& dirOut);
};

std::string dateText(int yyyymmdd);   // "10-21-26"
std::string timeText(int minutes);    // " 9:30a"

}  // namespace os2cmd
