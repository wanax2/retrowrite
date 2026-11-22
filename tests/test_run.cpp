// test_run.cpp - native tests of the compile/run message parsers and command expansion (run.h)
//   g++ -std=c++17 -Wall -o /tmp/test_run tests/test_run.cpp && /tmp/test_run
#include <cstdio>
#include <string>
#include "run.h"

using namespace runp;

static int fails = 0, checks = 0;
static std::string a8(const std::wstring& w) {
    std::string s;
    for (wchar_t c : w) s += c < 128 ? (char)c : '?';
    return s;
}
static std::string a8(const std::u32string& w) {
    std::string s;
    for (char32_t c : w) s += c < 128 ? (char)c : '?';
    return s;
}
#define CHECK(c)                                                         \
    do {                                                                 \
        ++checks;                                                        \
        if (!(c)) {                                                      \
            ++fails;                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);     \
        }                                                                \
    } while (0)

static Parser feed(const char* text, const wchar_t* dir = L"C:\\src\\proj") {
    Parser p;
    p.dir = dir;
    p.reset();
    std::u32string all = u32a(text);
    size_t i = 0;
    int n = 0;
    while (i <= all.size()) {
        size_t e = all.find(U'\n', i);
        if (e == std::u32string::npos) e = all.size();
        p.line(all.substr(i, e - i), n++);
        i = e + 1;
    }
    p.finish();
    return p;
}
static bool is(const Msg& m, const wchar_t* file, int line, int col, int kind) {
    bool ok = m.file == file && m.line == line && m.col == col && m.kind == kind;
    if (!ok)
        std::printf("   got %s:%d:%d kind %d  (want %s:%d:%d kind %d)  text '%s'\n", a8(m.file).c_str(), m.line, m.col, m.kind,
                    a8(std::wstring(file)).c_str(), line, col, kind, a8(m.text).c_str());
    return ok;
}
static bool has(const Msg& m, const char* sub) { return m.text.find(u32a(sub)) != std::u32string::npos; }

int main() {
    // ---- paths
    CHECK(resolvePath(L"t.c", L"C:\\a\\b") == L"C:\\a\\b\\t.c");
    CHECK(resolvePath(L"./sub/t.c", L"C:\\a\\b") == L"C:\\a\\b\\sub\\t.c");
    CHECK(resolvePath(L"../inc/x.h", L"C:\\a\\b") == L"C:\\a\\inc\\x.h");
    CHECK(resolvePath(L"C:/x/y.c", L"D:\\") == L"C:\\x\\y.c");
    CHECK(resolvePath(L"\\x\\y.c", L"D:\\q") == L"D:\\x\\y.c");
    CHECK(resolvePath(L"/c/x/y.c", L"D:\\q") == L"C:\\x\\y.c");
    CHECK(resolvePath(L"\\\\srv\\share\\a\\..\\y.c", L"D:\\q") == L"\\\\srv\\share\\y.c");
    CHECK(resolvePath(L"file:///C:/w/app.mjs", L"D:\\q") == L"C:\\w\\app.mjs");

    // ---- gcc / clang
    {
        Parser p = feed(
            "t.c: In function 'main':\n"
            "t.c:5:3: warning: implicit declaration of function 'foo' [-Wimplicit-function-declaration]\n"
            "    5 |   foo();\n"
            "      |   ^~~\n"
            "t.c:6:10: error: 'x' undeclared (first use in this function)\n"
            "t.c:6:10: note: each undeclared identifier is reported only once\n"
            "C:\\src\\proj\\lib\\util.c:12:1: fatal error: missing.h: No such file or directory\n"
            "compilation terminated.\n"
            "collect2.exe: error: ld returned 1 exit status\n"
            "t.c:9: undefined reference to `bar'\n");
        CHECK(p.msgs.size() == 5);
        if (p.msgs.size() == 5) {
            CHECK(is(p.msgs[0], L"C:\\src\\proj\\t.c", 5, 3, 1));
            CHECK(p.msgs[0].out == 1);
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\t.c", 6, 10, 2));
            CHECK(is(p.msgs[2], L"C:\\src\\proj\\t.c", 6, 10, 0));
            CHECK(is(p.msgs[3], L"C:\\src\\proj\\lib\\util.c", 12, 1, 2));
            CHECK(is(p.msgs[4], L"C:\\src\\proj\\t.c", 9, 0, 2));
        }
    }
    {
        Parser p = feed(
            "In file included from main.c:2:\n"
            "inc/defs.h:4:9: warning: \"MAX\" redefined\n"
            "In file included from a.h:3:10,\n"
            "                 from main.c:1:\n"
            "b.h:1:1: error: unknown type name 'foo'\n");
        CHECK(p.msgs.size() == 5);
        if (p.msgs.size() == 5) {
            CHECK(is(p.msgs[0], L"C:\\src\\proj\\main.c", 2, 0, 0));
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\inc\\defs.h", 4, 9, 1));
            CHECK(is(p.msgs[2], L"C:\\src\\proj\\a.h", 3, 10, 0));
            CHECK(is(p.msgs[3], L"C:\\src\\proj\\main.c", 1, 0, 0));
            CHECK(is(p.msgs[4], L"C:\\src\\proj\\b.h", 1, 1, 2));
        }
    }
    {  // clang with an absolute path and Go / javac / nasm / ruby / lua (gcc-like)
        Parser p = feed(
            "C:\\w\\x.cpp:3:7: error: use of undeclared identifier 'q'\n"
            "./main.go:5:2: undefined: fmt.Printn\n"
            "Hello.java:12: error: ';' expected\n"
            "        System.out.println(\"hi\")\n"
            "                                 ^\n"
            "1 error\n"
            "boot.asm:7: error: invalid combination of opcode and operands\n"
            "t.rb:3:in `<main>': undefined local variable or method `x' for main:Object (NameError)\n"
            "lua: t.lua:4: attempt to call a nil value (global 'foo')\n"
            "go: downloading example.com/x v1.2.3\n"
            "Exit code 1 (0.4 s)\n"
            "The time is 12:30:45\n"
            "Result: 3:4\n"
            "see http://example.com:8080/index.html\n");
        CHECK(p.msgs.size() == 6);
        if (p.msgs.size() == 6) {
            CHECK(is(p.msgs[0], L"C:\\w\\x.cpp", 3, 7, 2));
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\main.go", 5, 2, 2));
            CHECK(is(p.msgs[2], L"C:\\src\\proj\\Hello.java", 12, 0, 2));
            CHECK(is(p.msgs[3], L"C:\\src\\proj\\boot.asm", 7, 0, 2));
            CHECK(is(p.msgs[4], L"C:\\src\\proj\\t.rb", 3, 0, 2));
            CHECK(is(p.msgs[5], L"C:\\src\\proj\\t.lua", 4, 0, 2));
        }
        Parser q = feed("Hello.java:20: warning: [deprecation] foo() in Bar has been deprecated\n");
        CHECK(q.msgs.size() == 1 && is(q.msgs[0], L"C:\\src\\proj\\Hello.java", 20, 0, 1));
    }

    // ---- MSVC / csc / fpc
    {
        Parser p = feed(
            "Microsoft (R) C/C++ Optimizing Compiler Version 19.38.33130 for x64\n"
            "t.c\n"
            "C:\\src\\proj\\t.c(12): error C2065: 'x': undeclared identifier\n"
            "t.c(14) : warning C4013: 'foo' undefined; assuming extern returning int\n"
            "Program.cs(7,13): error CS0103: The name 'y' does not exist in the current context [C:\\src\\proj\\app.csproj]\n"
            "Program.cs(9,1,9,4): warning CS0168: The variable 'e' is declared but never used\n"
            "hello.pas(3,5) Error: Identifier not found \"writelnx\"\n"
            "hello.pas(10,1) Fatal: There were 1 errors compiling module, stopping\n"
            "hello.pas(2,3) Note: Local variable \"i\" not used\n"
            "printf(3) is a library call\n"
            "main.cpp(3): note: see declaration of 'f'\n");
        CHECK(p.msgs.size() == 8);
        if (p.msgs.size() == 8) {
            CHECK(is(p.msgs[0], L"C:\\src\\proj\\t.c", 12, 0, 2));
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\t.c", 14, 0, 1));
            CHECK(is(p.msgs[2], L"C:\\src\\proj\\Program.cs", 7, 13, 2));
            CHECK(!has(p.msgs[2], "csproj"));
            CHECK(is(p.msgs[3], L"C:\\src\\proj\\Program.cs", 9, 1, 1));
            CHECK(is(p.msgs[4], L"C:\\src\\proj\\hello.pas", 3, 5, 2));
            CHECK(is(p.msgs[5], L"C:\\src\\proj\\hello.pas", 10, 1, 2));
            CHECK(is(p.msgs[6], L"C:\\src\\proj\\hello.pas", 2, 3, 0));
            CHECK(is(p.msgs[7], L"C:\\src\\proj\\main.cpp", 3, 0, 0));
        }
    }

    // ---- Python
    {
        Parser p = feed(
            "Traceback (most recent call last):\n"
            "  File \"C:\\src\\proj\\main.py\", line 12, in <module>\n"
            "    main()\n"
            "  File \"C:\\src\\proj\\main.py\", line 8, in main\n"
            "    helper(3)\n"
            "  File \"C:\\src\\proj\\util.py\", line 4, in helper\n"
            "    return json.loads(x)\n"
            "           ^^^^^^^^^^^^^\n"
            "  File \"C:\\Python312\\Lib\\json\\__init__.py\", line 339, in loads\n"
            "    raise TypeError(f'the JSON object must be str')\n"
            "TypeError: the JSON object must be str, bytes or bytearray, not int\n"
            "after\n");
        CHECK(p.msgs.size() == 4);
        if (p.msgs.size() == 4) {
            CHECK(is(p.msgs[0], L"C:\\src\\proj\\main.py", 12, 0, 0));
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\main.py", 8, 0, 0));
            CHECK(is(p.msgs[2], L"C:\\src\\proj\\util.py", 4, 0, 2));
            CHECK(has(p.msgs[2], "TypeError: the JSON"));
            CHECK(p.msgs[2].out == 5);
            CHECK(is(p.msgs[3], L"C:\\Python312\\Lib\\json\\__init__.py", 339, 0, 0));
        }
    }
    {  // syntax error (py_compile) and a relative path
        Parser p = feed(
            "  File \"t.py\", line 3\n"
            "    print(\"a\"\n"
            "         ^\n"
            "SyntaxError: '(' was never closed\n");
        CHECK(p.msgs.size() == 1 && is(p.msgs[0], L"C:\\src\\proj\\t.py", 3, 0, 2) && has(p.msgs[0], "SyntaxError"));
    }
    {  // chained exceptions: two tracebacks, each marks its error
        Parser p = feed(
            "Traceback (most recent call last):\n"
            "  File \"a.py\", line 2, in <module>\n"
            "    x = d['k']\n"
            "KeyError: 'k'\n"
            "\n"
            "During handling of the above exception, another exception occurred:\n"
            "\n"
            "Traceback (most recent call last):\n"
            "  File \"a.py\", line 4, in <module>\n"
            "    raise ValueError('bad')\n"
            "ValueError: bad\n");
        CHECK(p.msgs.size() == 2);
        if (p.msgs.size() == 2) {
            CHECK(is(p.msgs[0], L"C:\\src\\proj\\a.py", 2, 0, 2) && has(p.msgs[0], "KeyError"));
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\a.py", 4, 0, 2) && has(p.msgs[1], "ValueError"));
        }
    }

    // ---- Node
    {
        Parser p = feed(
            "C:\\src\\proj\\app.js:3\n"
            "    foo();\n"
            "    ^\n"
            "\n"
            "ReferenceError: foo is not defined\n"
            "    at Object.<anonymous> (C:\\src\\proj\\app.js:3:5)\n"
            "    at Module._compile (node:internal/modules/cjs/loader:1256:14)\n"
            "    at C:\\src\\proj\\lib\\x.js:10:2\n"
            "    at file:///C:/src/proj/m.mjs:4:9\n"
            "\n"
            "Node.js v20.10.0\n");
        CHECK(p.msgs.size() == 4);
        if (p.msgs.size() == 4) {
            CHECK(is(p.msgs[0], L"C:\\src\\proj\\app.js", 3, 0, 2) && has(p.msgs[0], "ReferenceError: foo"));
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\app.js", 3, 5, 0));
            CHECK(is(p.msgs[2], L"C:\\src\\proj\\lib\\x.js", 10, 2, 0));
            CHECK(is(p.msgs[3], L"C:\\src\\proj\\m.mjs", 4, 9, 0));
        }
    }

    // ---- Rust
    {
        Parser p = feed(
            "error[E0425]: cannot find value `x` in this scope\n"
            " --> src/main.rs:2:5\n"
            "  |\n"
            "2 |     x + 1\n"
            "  |     ^ not found in this scope\n"
            "\n"
            "warning: unused variable: `y`\n"
            "  --> src\\main.rs:4:9\n"
            "   |\n"
            "error: aborting due to 1 previous error; 1 warning emitted\n"
            "For more information about this error, try `rustc --explain E0425`.\n");
        CHECK(p.msgs.size() == 2);
        if (p.msgs.size() == 2) {
            CHECK(is(p.msgs[0], L"C:\\src\\proj\\src\\main.rs", 2, 5, 2) && has(p.msgs[0], "E0425"));
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\src\\main.rs", 4, 9, 1) && has(p.msgs[1], "unused variable"));
        }
    }

    // ---- PowerShell (5.1 and 7)
    {
        Parser p = feed(
            "foo : The term 'foo' is not recognized as the name of a cmdlet, function, script file, or operable program.\n"
            "At C:\\src\\proj\\t.ps1:3 char:5\n"
            "+     foo\n"
            "+     ~~~\n"
            "    + CategoryInfo          : ObjectNotFound: (foo:String) [], CommandNotFoundException\n"
            "At line:1 char:1\n"
            "bar: C:\\src\\proj\\u.ps1:7:1\n");
        CHECK(p.msgs.size() == 2);
        if (p.msgs.size() == 2) {
            CHECK(is(p.msgs[0], L"C:\\src\\proj\\t.ps1", 3, 5, 2) && has(p.msgs[0], "The term 'foo'"));
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\u.ps1", 7, 1, 2));
        }
    }

    // ---- make
    {
        Parser p = feed(
            "gcc -c t.c\n"
            "Makefile:4: *** missing separator.  Stop.\n"
            "mingw32-make: *** [Makefile:12: all] Error 1\n"
            "make: *** [t] Error 1\n"
            "make[1]: *** [sub/Makefile:3: lib] Error 2\n");
        CHECK(p.msgs.size() == 3);
        if (p.msgs.size() == 3) {
            CHECK(is(p.msgs[0], L"C:\\src\\proj\\Makefile", 4, 0, 2));
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\Makefile", 12, 0, 2));
            CHECK(is(p.msgs[2], L"C:\\src\\proj\\sub\\Makefile", 3, 0, 2));
        }
    }

    // ---- bash / perl / php
    {
        Parser p = feed(
            "t.sh: line 3: syntax error near unexpected token `fi'\n"
            "Global symbol \"$x\" requires explicit package name at t.pl line 5.\n"
            "PHP Parse error:  syntax error, unexpected end of file in C:\\src\\proj\\i.php on line 9\n"
            "the line 4 of nothing\n");
        CHECK(p.msgs.size() == 3);
        if (p.msgs.size() == 3) {
            CHECK(is(p.msgs[0], L"C:\\src\\proj\\t.sh", 3, 0, 2));
            CHECK(is(p.msgs[1], L"C:\\src\\proj\\t.pl", 5, 0, 2));
            CHECK(is(p.msgs[2], L"C:\\src\\proj\\i.php", 9, 0, 2));
        }
    }

    // ---- commands
    CHECK(extKey(L"C:\\x\\Hello.CPP") == L"cpp");
    CHECK(extKey(L"C:\\x\\Makefile") == L"make");
    CHECK(extKey(L"C:\\x\\build.mak") == L"make");
    CHECK(extKey(L"C:\\x\\README") == L"none");
    CHECK(findDefaults(L"c") && findDefaults(L"py") && findDefaults(L"rs") && !findDefaults(L"xyz"));
    CHECK(expand(L"gcc -o \"$(EXE)\" \"$(FILE)\"", L"C:\\a b\\t.c") == L"gcc -o \"C:\\a b\\t.exe\" \"C:\\a b\\t.c\"");
    CHECK(expand(L"java -cp \"$(DIR)\" $(NAME) $(EXT)", L"C:\\j\\Hello.java") == L"java -cp \"C:\\j\" Hello .java");
    CHECK(expand(L"$(DIR)\\$(NAME).obj $(EXE) $(BOGUS)", L"C:\\t.asm") == L"C:\\t.obj C:\\t.exe $(BOGUS)");
    CHECK(expand(L"$(MAKE) -f \"$(FILE)\"", L"C:\\p\\Makefile", L"mingw32-make") == L"mingw32-make -f \"C:\\p\\Makefile\"");

    std::printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
