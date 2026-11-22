// test_pas.cpp - the Turbo Pascal look's compiler and interpreter (apps/pascal/core), native
#include <cstdio>
#include <deque>
#include "pascal.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

struct TestHost : pas::Host {
    std::string out;
    std::deque<std::string> in;
    std::deque<int> keys;
    int steps = 0, maxSteps = 5000000;
    int lastLine = 0, maxDepth = 0;
    void write(const std::string& t) override { out += t; }
    bool readLine(std::string& l) override {
        if (in.empty()) return false;
        l = in.front();
        in.pop_front();
        out += l + "\n";
        return true;
    }
    int readKey() override {
        if (keys.empty()) return -1;
        int k = keys.front();
        keys.pop_front();
        return k;
    }
    bool keyPressed() override { return !keys.empty(); }
    bool stopRequested() override { return steps > maxSteps; }
    void step(int line, int depth) override {
        ++steps;
        lastLine = line;
        if (depth > maxDepth) maxDepth = depth;
    }
};

static std::string run(const std::string& src, std::vector<std::string> input = {}, pas::Error* errOut = nullptr) {
    pas::Program p;
    pas::Error e;
    if (!p.compile(src, e)) {
        if (errOut) *errOut = e;
        return "COMPILE " + e.msg + " @" + std::to_string(e.line) + ":" + std::to_string(e.col);
    }
    TestHost h;
    for (auto& l : input) h.in.push_back(l);
    if (!p.run(h, e)) {
        if (errOut) *errOut = e;
        return h.out + "RUNTIME " + e.msg + " @" + std::to_string(e.line);
    }
    return h.out;
}

int main() {
    // ---- the basics
    CHECK(run("begin writeln('Hello, world') end.") == "Hello, world\n");
    CHECK(run("program p; var i: integer; begin for i := 1 to 5 do write(i, ' '); writeln end.") == "1 2 3 4 5 \n");
    CHECK(run("var i: integer; begin for i := 3 downto 1 do write(i) end.") == "321");
    CHECK(run("var x: real; begin x := 7 / 2; writeln(x:0:2); writeln(x:8:3) end.") == "3.50\n   3.500\n");
    CHECK(run("begin writeln(3.14159) end.") == " 3.1415900000E+00\n");
    CHECK(run("begin writeln(-2.5) end.") == "-2.5000000000E+00\n");
    CHECK(run("begin writeln(17 div 5, ' ', 17 mod 5, ' ', -7 div 2) end.") == "3 2 -3\n");
    CHECK(run("begin writeln(true and not false, ' ', 3 > 4) end.") == "TRUE FALSE\n");
    CHECK(run("begin writeln('x':3, 42:5, '|') end.") == "  x   42|\n");
    CHECK(run("const N = 10; Msg = 'n='; begin writeln(Msg, N * 2) end.") == "n=20\n");
    // ---- strings
    CHECK(run("var s: string; begin s := 'Turbo'; s := s + ' Pascal'; writeln(length(s), ' ', s[1], ' ', copy(s, 7, 3), ' ', pos('Pas', s)) end.") ==
          "12 T Pas 7\n");
    CHECK(run("var s: string[5]; begin s := 'abcdefgh'; writeln(s) end.") == "abcde\n");
    CHECK(run("var s: string; begin s := 'hello'; s[1] := upcase(s[1]); delete(s, 2, 2); insert('XY', s, 2); writeln(s) end.") == "HXYlo\n");
    CHECK(run("var s: string; i, c: integer; r: real; begin str(42:4, s); writeln('[', s, ']'); val('123', i, c); writeln(i + 1, c); val('12x', i, c); writeln(c); val('2.5', r, c); writeln(r:0:1) end.") ==
          "[  42]\n1240\n3\n2.5\n");
    CHECK(run("var c: char; begin for c := 'a' to 'e' do write(c); writeln(ord('A'), chr(66), succ('C'), pred(10)) end.") == "abcde65BD9\n");
    CHECK(run("begin writeln('it''s', #65#66) end.") == "it'sAB\n");
    // ---- procedures, functions, recursion, var parameters
    CHECK(run("function fact(n: integer): longint; begin if n <= 1 then fact := 1 else fact := n * fact(n - 1) end;\n"
              "begin writeln(fact(10)) end.") == "3628800\n");
    CHECK(run("procedure swap(var a, b: integer); var t: integer; begin t := a; a := b; b := t end;\n"
              "var x, y: integer; begin x := 1; y := 2; swap(x, y); writeln(x, y) end.") == "21\n");
    CHECK(run("procedure p(a: integer); begin a := a + 1; writeln(a) end; var x: integer; begin x := 5; p(x); writeln(x) end.") == "6\n5\n");
    CHECK(run("procedure hanoi(n: integer; a, b, c: char); begin if n > 0 then begin hanoi(n-1, a, c, b); write(a, b, ' '); hanoi(n-1, c, b, a) end end;\n"
              "begin hanoi(3, 'A', 'B', 'C') end.") == "AB AC BC AB CA CB AB ");
    CHECK(run("function outer(x: integer): integer; var k: integer; function inner: integer; begin inner := x * k end; begin k := 3; outer := inner + 1 end;\n"
              "begin writeln(outer(5)) end.") == "16\n");
    CHECK(run("procedure a(n: integer); forward; procedure b(n: integer); begin if n > 0 then a(n - 1) end;\n"
              "procedure a(n: integer); begin write(n); b(n) end; begin a(4) end.") == "43210");
    CHECK(run("procedure p; begin writeln('in'); exit; writeln('not') end; begin p; writeln('out') end.") == "in\nout\n");
    // ---- arrays and records
    CHECK(run("var a: array[1..5] of integer; i, s: integer; begin for i := 1 to 5 do a[i] := i * i; s := 0; for i := 1 to 5 do s := s + a[i]; writeln(s) end.") ==
          "55\n");
    CHECK(run("var m: array[1..3, 1..3] of integer; i, j: integer; begin for i := 1 to 3 do for j := 1 to 3 do m[i, j] := i * j; writeln(m[2][3], m[3, 3]) end.") ==
          "69\n");
    CHECK(run("var cnt: array['a'..'z'] of integer; s: string; i: integer; begin s := 'banana'; for i := 1 to length(s) do inc(cnt[s[i]]); writeln(cnt['a'], cnt['n'], cnt['b']) end.") ==
          "321\n");
    CHECK(run("type P = record name: string; age: integer end; var a, b: P; begin a.name := 'Ann'; a.age := 30; b := a; b.age := 31; writeln(a.name, a.age, b.age) end.") ==
          "Ann3031\n");
    CHECK(run("type P = record x, y: integer end; var pt: P; begin with pt do begin x := 3; y := 4 end; writeln(pt.x * pt.y) end.") == "12\n");
    CHECK(run("type A = array[1..3] of integer; procedure fill(var a: A); var i: integer; begin for i := 1 to 3 do a[i] := i end;\n"
              "var q: A; begin fill(q); writeln(q[1] + q[2] + q[3], high(q), low(q)) end.") == "631\n");
    CHECK(run("type Color = (Red, Green, Blue); var c: Color; begin c := Green; writeln(ord(c), ord(Blue)); if c = Green then writeln('g') end.") == "12\ng\n");
    CHECK(run("const Days: array[1..3] of integer = (31, 28, 31); begin end.").find("COMPILE") == 0);   // typed array constants: not supported, says so
    CHECK(run("const Start: integer = 7; begin writeln(Start + 1) end.") == "8\n");
    // ---- control flow
    CHECK(run("var i: integer; begin i := 0; while i < 10 do begin inc(i); if i = 3 then continue; if i = 6 then break; write(i) end; writeln end.") == "1245\n");
    CHECK(run("var i: integer; begin i := 0; repeat inc(i, 2) until i >= 7; writeln(i) end.") == "8\n");
    CHECK(run("var i: integer; begin for i := 1 to 6 do case i of 1: write('one '); 2, 3: write('few '); 4..5: write('some '); else write('many') end; writeln end.") ==
          "one few few some some many\n");
    CHECK(run("var c: char; begin c := 'e'; if c in ['a', 'e', 'i'..'k'] then writeln('vowel-ish') end.") == "vowel-ish\n");
    CHECK(run("begin writeln('a'); halt; writeln('b') end.") == "a\n");
    // ---- input
    CHECK(run("var n: integer; s: string; begin readln(n); readln(s); writeln(n * 2, s) end.", {"21", "abc"}) == "21\nabc\n42abc\n");
    CHECK(run("var a, b: integer; begin readln(a, b); writeln(a + b) end.", {"3 4"}) == "3 4\n7\n");
    CHECK(run("var n: integer; begin readln(n) end.", {"x1"}).find("RUNTIME Runtime error 106") != std::string::npos);
    // ---- math
    CHECK(run("begin writeln(sqrt(16):0:1, ' ', abs(-3), ' ', sqr(5), ' ', round(2.5), ' ', trunc(-2.7), ' ', odd(3)) end.") == "4.0 3 25 3 -2 TRUE\n");
    CHECK(run("begin writeln(sin(0):0:1, cos(0):4:1, ln(exp(1)):4:1, arctan(1)*4:7:4) end.") == "0.0 1.0 1.0 3.1416\n");
    CHECK(run("var i, r: integer; begin for i := 1 to 100 do begin r := random(10); if (r < 0) or (r > 9) then writeln('bad') end; writeln('ok') end.") == "ok\n");
    // ---- compile errors: number, line, column
    pas::Error e;
    run("begin\n  writeln('x')\n  writeln('y')\nend.", {}, &e);
    CHECK(e.code == 85 && e.line == 3);
    run("var i: integer;\nbegin\n  j := 1\nend.", {}, &e);
    CHECK(e.code == 3 && e.line == 3 && e.col == 3);
    run("var i: integer;\nbegin\n  i := 'abc'\nend.", {}, &e);
    CHECK(e.code == 26 && e.line == 3);
    run("begin\n  if 1 = 1 writeln\nend.", {}, &e);
    CHECK(e.code == 57);
    run("begin writeln('x') end", {}, &e);
    CHECK(e.code == 10 || e.code == 94);
    run("uses graph; begin end.", {}, &e);
    CHECK(e.code == 15);
    run("var a, a: integer; begin end.", {}, &e);
    CHECK(e.code == 4);
    run("begin writeln(1 div 0) end.", {}, &e);
    CHECK(e.code == 62);
    // ---- runtime errors
    CHECK(run("var a, b: integer; begin b := 0; a := 5 div b end.").find("Runtime error 200") != std::string::npos);
    CHECK(run("var a: array[1..3] of integer; i: integer; begin i := 4; a[i] := 1 end.").find("Runtime error 201") != std::string::npos);
    CHECK(run("procedure r; begin r end; begin r end.").find("Runtime error 202") != std::string::npos);
    // ---- the host sees each statement: an endless loop can be stopped
    {
        pas::Program p;
        CHECK(p.compile("begin while true do ; end.", e));
        TestHost h;
        h.maxSteps = 1000;
        CHECK(!p.run(h, e) && e.code == 0);
    }
    // ---- evaluate while paused
    {
        struct WatchHost : TestHost {
            pas::Program* prog = nullptr;
            std::string seen;
            void step(int line, int depth) override {
                if (line == 3 && seen.empty()) seen = prog->evaluate("n * 2") + "|" + prog->evaluate("s") + "|" + prog->callStack();
            }
        } h;
        pas::Program p;
        CHECK(p.compile("procedure show(n: integer); var s: string; begin s := 'hi';\n"
                        "  n := n + 1;\n"
                        "  writeln(n)\n"
                        "end; begin show(20) end.", e));
        h.prog = &p;
        CHECK(p.run(h, e));
        CHECK(h.seen == "42|'hi'|MAIN / SHOW");
    }

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
