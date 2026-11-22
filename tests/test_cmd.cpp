// test_cmd.cpp - the OS/2 command processor (apps/cmd/core) on a made-up disk, native
#include <cstdio>
#include "os2cmd.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace os2cmd;

static std::string outText;
static std::string run(Shell& s, const std::string& line) {
    outText.clear();
    s.exec(line);
    return outText;
}
static bool has(const std::string& s, const std::string& t) { return s.find(t) != std::string::npos; }

int main() {
    MemFs fs;
    fs.addDir("C:\\OS2");
    fs.addFile("C:\\OS2\\CMD.EXE", std::string(90234, 'x'));
    fs.addFile("C:\\CONFIG.SYS", "PROTSHELL=C:\\OS2\\PMSHELL.EXE\r\nSET PATH=C:\\OS2\r\n");
    fs.addDir("C:\\Docs");
    fs.addFile("C:\\Docs\\Letter.txt", "Dear Chris,\r\nHello.\r\n");
    fs.addFile("C:\\Docs\\notes.txt", "notes");
    fs.addDir("D:\\");
    fs.addDir("D:\\DATA");
    Shell s(fs);
    s.out = [](const std::string& t) { outText += t; };
    s.clock = [](int& d, int& m, int& sec) { d = 20261021; m = 9 * 60 + 30; sec = 15; };
    std::string extLine;
    s.external = [&](const std::string& l) {
        extLine = l;
        return l.compare(0, 7, "ATTRIB ") == 0;
    };
    std::string launched;
    s.launch = [&](const std::string& p, const std::string& a) { launched = p + "|" + a; };

    // prompt and paths
    CHECK(s.promptText() == "[C:\\]" && s.helpLine());
    CHECK(s.resolve("docs\\..\\os2\\.\\cmd.exe") == "C:\\os2\\cmd.exe");
    CHECK(s.resolve("D:data") == "D:\\data");
    run(s, "cd docs");
    CHECK(s.cwd() == "C:\\docs" && s.promptText() == "[C:\\docs]");  // as typed, like CMD
    run(s, "cd..");
    CHECK(s.cwd() == "C:\\");
    CHECK(has(run(s, "cd nowhere"), "SYS0003"));
    run(s, "d:");
    CHECK(s.cwd() == "D:\\");
    run(s, "cd data");
    run(s, "c:");
    CHECK(s.cwd() == "C:\\" && run(s, "cd d:") == "D:\\data\n");
    CHECK(has(run(s, "q:"), "SYS0015"));

    // DIR
    std::string d = run(s, "dir");
    CHECK(has(d, "The volume label in drive C is OS2.") && has(d, "Directory of C:\\") && has(d, "<DIR>      0  OS2"));
    CHECK(has(d, "CONFIG.SYS") && has(d, "bytes free"));
    d = run(s, "dir docs\\*.txt");
    CHECK(has(d, "Letter.txt") && has(d, "notes.txt") && has(d, "2 file(s)"));
    d = run(s, "dir docs");
    CHECK(has(d, "  .\n") && has(d, "  ..\n") && has(d, "4 file(s)"));
    CHECK(run(s, "dir /b docs") == "Letter.txt\nnotes.txt\n");
    CHECK(run(s, "dir docs\\*.txt/b") == "Letter.txt\nnotes.txt\n");
    CHECK(has(run(s, "dir *.xyz"), "SYS0002"));
    CHECK(has(run(s, "dir /w"), "[OS2]"));

    // TYPE, COPY, REN, MOVE, DEL, MD, RD
    CHECK(run(s, "type docs\\letter.txt") == "Dear Chris,\nHello.\n");
    CHECK(has(run(s, "copy docs\\letter.txt d:\\data"), "1 file(s) copied."));
    FsEntry e;
    CHECK(fs.stat("D:\\DATA\\LETTER.TXT", e) && e.size == 21);
    CHECK(has(run(s, "copy docs\\*.txt d:\\data"), "2 file(s) copied."));
    run(s, "ren d:\\data\\*.txt *.bak");
    CHECK(fs.stat("D:\\DATA\\LETTER.BAK", e) && fs.stat("D:\\DATA\\notes.bak", e) && !fs.stat("D:\\DATA\\LETTER.TXT", e));
    CHECK(has(run(s, "move d:\\data\\notes.bak c:\\docs"), "1 file(s) moved."));
    CHECK(fs.stat("C:\\DOCS\\NOTES.BAK", e) && !fs.stat("D:\\DATA\\NOTES.BAK", e));
    run(s, "md new");
    CHECK(fs.stat("C:\\NEW", e) && e.dir);
    CHECK(has(run(s, "md new"), "already exists"));
    run(s, "copy config.sys new");
    CHECK(has(run(s, "rd new"), "SYS0145"));
    CHECK(has(run(s, "del new"), "Are you sure (Y/N)?") && !s.asking.empty());
    outText.clear();
    s.reply(true);
    CHECK(!fs.stat("C:\\NEW\\CONFIG.SYS", e) && s.asking.empty());
    run(s, "rd new");
    CHECK(!fs.stat("C:\\NEW", e));
    run(s, "del docs\\notes.bak");
    CHECK(!fs.stat("C:\\DOCS\\NOTES.BAK", e));
    CHECK(has(run(s, "del zzz.txt"), "SYS0002"));

    // redirection, ECHO, SET, PATH, PROMPT, HELP
    run(s, "dir /b docs > d:\\list.txt");
    std::string data;
    CHECK(fs.read("D:\\LIST.TXT", data) && data == "Letter.txt\nnotes.txt\n");
    run(s, "echo more >> d:\\list.txt");
    CHECK(fs.read("D:\\LIST.TXT", data) && data == "Letter.txt\nnotes.txt\nmore\n");
    CHECK(run(s, "echo Hello there") == "Hello there\n");
    CHECK(run(s, "echo.") == "\n");
    run(s, "set greeting=hi");
    CHECK(run(s, "set gr") == "GREETING=hi\n");
    run(s, "prompt $p$g");
    CHECK(s.promptText() == "C:\\>" && !s.helpLine());
    run(s, "help on");
    CHECK(s.helpLine());
    run(s, "prompt");
    CHECK(s.promptText() == "[C:\\]");
    CHECK(has(run(s, "help dir"), "DIR [path]"));
    CHECK(has(run(s, "ver"), "Operating System/2 Version is 2.10"));
    CHECK(has(run(s, "date"), "Wed 10-21-2026") && has(run(s, "time"), " 9:30:15.00"));
    CHECK(has(run(s, "vol d:"), "has no volume label"));

    // other programs
    run(s, "dir /b | find \"o\"");
    CHECK(extLine == "dir /b | find \"o\"");
    run(s, "attrib config.sys");
    CHECK(extLine == "attrib config.sys");
    CHECK(has(run(s, "frobnicate"), "SYS1041: The name frobnicate is not recognized"));
    run(s, "e docs\\letter.txt");
    CHECK(launched == "E|docs\\letter.txt");
    run(s, "start notepad");
    CHECK(launched == "START|notepad");
    run(s, "exit");
    CHECK(s.exitRequested);

    // a DOS session
    Shell dos(fs, true);
    dos.out = [](const std::string& t) { outText += t; };
    CHECK(dos.promptText() == "C:\\>" && !dos.helpLine());
    dos.launch = [&](const std::string& p, const std::string& a) { launched = p + "|" + a; };
    outText.clear();
    dos.exec("edit config.sys");
    CHECK(launched == "EDIT|config.sys");
    CHECK(wild("*.TXT", "a.txt") && wild("A?C", "abc") && !wild("*.TXT", "a.doc") && wild("*.*", "README"));

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
