// test_qb.cpp - the QBasic interpreter (apps/qbasic/core), native: programs run to the end with
// their output read back from what they PRINTed and from the screen's cells and pixels.
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <string>
#include "qb.h"

static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

struct TestHost : qb::Host {
    double t = 1000;
    std::vector<std::pair<double, double>> sounds;
    double timer() override { return t; }
    std::string date() override { return "10-21-2026"; }
    std::string time() override { return "12:34:56"; }
    void sound(double hz, double ms) override { sounds.push_back({hz, ms}); }
    std::string dir;
    std::string fullPath(const std::string& p) override { return dir + "/" + p; }
};

static TestHost H;

// run src to the end (feeding keys when it waits for input); the PRINTed text
static bool verbose = false;
static std::string run(qb::Machine& m, const std::string& src, const std::string& keys = "", int maxMs = 20000) {
    qb::Error e;
    if (!m.load(src, e)) return "SYNTAX " + std::to_string(e.line) + ": " + e.msg;
    m.start();
    size_t k = 0;
    for (int ms = 0; ms < maxMs && m.running(); ms += 10) {
        if (m.waitingInput() && k < keys.size()) m.key((unsigned char)keys[k++]);
        else if (k < keys.size() && keys[k] == '\x01') {   // a key for INKEY$ / SLEEP
            ++k;
            m.key((unsigned char)keys[k++]);
        }
        m.tick(10);
    }
    std::string r = m.transcript;
    if (m.failed()) r += "ERROR " + std::to_string(m.error.line) + ": " + m.error.msg;
    if (verbose) {
        std::string v;
        for (char c : r) v += c == '\r' ? std::string("\\r") : c == '\n' ? std::string("\\n") : std::string(1, c);
        std::printf("  -> [%s]\n", v.c_str());
    }
    return r;
}
static std::string row(qb::Machine& m, int r) {
    std::string s;
    for (int c = 0; c < m.cols; ++c) s += (char)m.cells[(size_t)r * m.cols + c].ch;
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    verbose = getenv("QBV") != nullptr;
    std::string tmp = argc > 1 ? argv[1] : "/tmp";
    H.dir = tmp + "/qbtest";
    std::filesystem::create_directories(H.dir);
    qb::Machine m(H);
    std::string o;

    std::printf("== numbers and PRINT\n");
    o = run(m, "PRINT 1 + 2; 10 / 4; 7 \\ 2; 7 MOD 3; 2 ^ 10\nPRINT -5, \"x\"; 1/3\nPRINT 100000 * 3, 1E+20, 0.5");
    CHECK(o == " 3  2.5  3  1  1024 \r\n-5            x .3333333 \r\n 300000        1E+20         .5 \r\n");
    if (failed) std::printf("[%s]\n", o.c_str());
    o = run(m, "a% = 7.5: b% = 6.5: c& = 100000: d# = 1 / 3: PRINT a%; b%; c&; d#");
    CHECK(o == " 8  6  100000  .3333333432674408 \r\n");
    o = run(m, "PRINT \"A\" + \"B\"; LEN(\"hello\"); LEFT$(\"hello\", 2); RIGHT$(\"hello\", 3); MID$(\"hello\", 2, 3); INSTR(\"hello\", \"l\")");
    CHECK(o == "AB 5 helloell 3 \r\n");
    o = run(m, "PRINT UCASE$(\"abc\"); LCASE$(\"DEF\"); \"[\"; LTRIM$(\"  x \"); \"]\"; STR$(42); VAL(\"3.5x\"); CHR$(65); ASC(\"a\"); HEX$(255); STRING$(3, \"*\"); SPACE$(2); \"|\"");
    CHECK(o == "ABCdef[x ] 42 3.5 A 97 FF***  |\r\n");
    o = run(m, "PRINT ABS(-3); SGN(-2); INT(-2.5); FIX(-2.5); CINT(2.5); CINT(3.5); SQR(16); 5 > 3; 5 < 3; NOT 0");
    CHECK(o == " 3 -1 -3 -2  2  4  4 -1  0 -1 \r\n");

    std::printf("== control flow\n");
    o = run(m, "FOR i = 1 TO 3: PRINT i;: NEXT\nFOR i = 10 TO 1 STEP -4: PRINT i;: NEXT i\nPRINT");
    CHECK(o == " 1  2  3  10  6  2 \r\n");
    o = run(m, "x = 0\nWHILE x < 3\n x = x + 1\nWEND\nDO\n x = x * 2\nLOOP UNTIL x > 20\nDO WHILE x > 30: x = x - 1: LOOP\nPRINT x");
    CHECK(o == " 24 \r\n");
    o = run(m, "FOR n = 1 TO 5\n SELECT CASE n\n CASE 1: PRINT \"one\";\n CASE 2, 3: PRINT \"few\";\n CASE IS > 4: PRINT \"many\";\n CASE ELSE: PRINT \"?\";\n END SELECT\nNEXT\nPRINT");
    CHECK(o == "onefewfew?many\r\n");
    o = run(m, "a = 5\nIF a > 3 THEN PRINT \"big\" ELSE PRINT \"small\"\nIF a = 1 THEN\n PRINT \"1\"\nELSEIF a = 5 THEN\n PRINT \"5\"\nELSE\n PRINT \"else\"\nEND IF");
    CHECK(o == "big\r\n5\r\n");
    o = run(m, "10 GOSUB 100\n20 PRINT \"back\"\n30 GOTO 200\n100 PRINT \"sub\"\n110 RETURN\n200 PRINT \"end\": END\n300 PRINT \"never\"");
    CHECK(o == "sub\r\nback\r\nend\r\n");
    o = run(m, "FOR i = 1 TO 10\n IF i = 4 THEN EXIT FOR\nNEXT\nPRINT i\ni = 0\nDO\n i = i + 1\n IF i = 7 THEN EXIT DO\nLOOP\nPRINT i\nON 2 GOTO a, b\na: PRINT \"a\"\nb: PRINT \"b\"");
    CHECK(o == " 4 \r\n 7 \r\nb\r\n");

    std::printf("== procedures\n");
    o = run(m, "DECLARE FUNCTION Fact# (n%)\nDECLARE SUB Twice (x)\nPRINT Fact#(10)\ny = 4: Twice y: PRINT y\nCALL Twice((y)): PRINT y\n"
               "FUNCTION Fact# (n%)\n IF n% <= 1 THEN Fact# = 1 ELSE Fact# = n% * Fact#(n% - 1)\nEND FUNCTION\n"
               "SUB Twice (x)\n x = x * 2\nEND SUB");
    CHECK(o == " 3628800 \r\n 8 \r\n 8 \r\n");
    o = run(m, "DIM SHARED total\nAdd 5: Add 7: PRINT total\nSUB Add (n)\n total = total + n\nEND SUB");
    CHECK(o == " 12 \r\n");
    o = run(m, "PRINT Count; Count; Count\nFUNCTION Count STATIC\n c = c + 1: Count = c\nEND FUNCTION");
    CHECK(o == " 1  2  3 \r\n");
    o = run(m, "DEF FNsq (x) = x * x\nPRINT FNsq(7)");
    CHECK(o == " 49 \r\n");

    std::printf("== arrays, records, DATA\n");
    o = run(m, "DIM a(5), b$(2 TO 3), g%(2, 2)\nFOR i = 0 TO 5: a(i) = i * i: NEXT\nb$(3) = \"x\"\ng%(1, 2) = 9\nPRINT a(5); b$(3); g%(1, 2); UBOUND(a); LBOUND(b$)");
    CHECK(o == " 25 x 9  5  2 \r\n");
    o = run(m, "DIM a(3)\na(4) = 1");
    CHECK(o.find("ERROR 2: Subscript out of range") != std::string::npos);
    o = run(m, "TYPE Pt\n x AS INTEGER\n name AS STRING * 4\nEND TYPE\nDIM p AS Pt, q(2) AS Pt\np.x = 3: p.name = \"ab\"\nq(1) = p\nq(1).x = 7\nPRINT p.x; q(1).x; \"[\"; q(1).name; \"]\"");
    CHECK(o == " 3  7 [ab  ]\r\n");
    o = run(m, "READ a, b$, c\nPRINT a; b$; c\nRESTORE second\nREAD d\nPRINT d\nDATA 1, \"two\", 3\nsecond:\nDATA 42");
    CHECK(o == " 1 two 3 \r\n 42 \r\n");
    o = run(m, "a = 1: b = 2: SWAP a, b: PRINT a; b\ns$ = \"hello\": MID$(s$, 2, 3) = \"EYY\": PRINT s$\nCONST PI = 3.14159, N$ = \"name\"\nPRINT PI; N$");
    CHECK(o == " 2  1 \r\nhEYYo\r\n 3.14159 name\r\n");

    std::printf("== INPUT, INKEY$\n");
    o = run(m, "INPUT \"Name\"; n$\nINPUT \"Age: \", a\nPRINT n$; a * 2", "Bob\r21\r");
    CHECK(o == "Name? Bob\r\nAge: 21\r\nBob 42 \r\n");
    o = run(m, "INPUT x\nPRINT x", "abc\r5\r");
    CHECK(o.find("Redo from start") != std::string::npos && o.find(" 5 \r\n") != std::string::npos);
    o = run(m, "LINE INPUT \"> \"; l$: PRINT \"[\"; l$; \"]\"", "a, b\r");
    CHECK(o == "> a, b\r\n[a, b]\r\n");
    o = run(m, "DO: k$ = INKEY$: LOOP UNTIL k$ <> \"\"\nPRINT ASC(k$)", "\x01z");
    CHECK(o == " 122 \r\n");

    std::printf("== PRINT USING, errors\n");
    o = run(m, "PRINT USING \"###.##\"; 3.14159\nPRINT USING \"$$#,###.##\"; 1234.5\nPRINT USING \"Name: & Age: ##\"; \"Al\"; 30\nPRINT USING \"##\"; 123");
    CHECK(o == "  3.14\r\n $1,234.50\r\nName: Al Age: 30\r\n%123\r\n");
    if (failed) std::printf("[%s]\n", o.c_str());
    o = run(m, "ON ERROR GOTO h\nx = 1 / 0\nPRINT \"after\"\nEND\nh: PRINT \"err\"; ERR\nRESUME NEXT");
    CHECK(o == "err 11 \r\nafter\r\n");
    o = run(m, "PRINT 1\nPRINT 2 +\n");
    CHECK(o.rfind("SYNTAX 2", 0) == 0);
    o = run(m, "FOR i = 1 TO 3\nPRINT i\n");
    CHECK(o.rfind("SYNTAX 1: FOR without NEXT", 0) == 0);
    o = run(m, "GOTO nowhere");
    CHECK(o.rfind("SYNTAX 1: Label not defined", 0) == 0);
    o = run(m, "x$ = 5");
    CHECK(o.find("Type mismatch") != std::string::npos);
    o = run(m, "PRINT 1\nSTOP\nPRINT 2");
    CHECK(o == " 1 \r\n" && m.stopped() && m.stopLine == 2);
    m.cont();
    for (int i = 0; i < 50 && m.running(); ++i) m.tick(10);
    CHECK(m.transcript == " 1 \r\n 2 \r\n");

    std::printf("== files\n");
    o = run(m, "OPEN \"t.txt\" FOR OUTPUT AS #1\nPRINT #1, \"line one\"\nWRITE #1, \"a,b\", 5\nCLOSE #1\n"
               "OPEN \"t.txt\" FOR APPEND AS #1: PRINT #1, \"three\": CLOSE\n"
               "OPEN \"t.txt\" FOR INPUT AS #2\nLINE INPUT #2, l$\nINPUT #2, s$, n\nLINE INPUT #2, t$\nPRINT l$; \"|\"; s$; \"|\"; n; \"|\"; t$; EOF(2)\nCLOSE\nKILL \"t.txt\"");
    CHECK(o == "line one|a,b| 5 |three-1 \r\n");
    o = run(m, "OPEN \"nope.txt\" FOR INPUT AS #1");
    CHECK(o.find("File not found") != std::string::npos);

    std::printf("== the screen\n");
    o = run(m, "CLS\nCOLOR 14, 1\nLOCATE 5, 10: PRINT \"Hi\";\nCOLOR 7, 0\nLOCATE 25, 1: PRINT \"bottom\";");
    CHECK(row(m, 4) == "         Hi");
    CHECK(m.cells[4 * 80 + 9].at == 0x1E);
    CHECK(row(m, 24) == "bottom");
    o = run(m, "FOR i = 1 TO 30: PRINT i: NEXT");
    CHECK(row(m, 24).empty() && row(m, 23) == " 30" && row(m, 0) == " 7");
    o = run(m, "PRINT \"x\"; SCREEN(1, 1); CSRLIN; POS(0)");
    CHECK(o == "x 120  1  10 \r\n");

    std::printf("== graphics\n");
    o = run(m, "SCREEN 13\nPSET (10, 10), 4\nLINE (0, 0)-(319, 0), 2\nLINE (20, 20)-(30, 30), 5, BF\nCIRCLE (100, 100), 20, 9\nPAINT (100, 100), 1, 9\nPRINT POINT(10, 10); POINT(25, 25); POINT(100, 100)");
    CHECK(m.mode == 13 && m.pw == 320 && m.ph == 200);
    CHECK(m.pix[10 * 320 + 10] == 4 && m.pix[319] == 2 && m.pix[25 * 320 + 25] == 5);
    CHECK(m.pix[100 * 320 + 120] == 9 && m.pix[100 * 320 + 100] == 1 && m.pix[100 * 320 + 130] == 0);
    CHECK(o == " 4  5  1 \r\n");
    o = run(m, "SCREEN 12\nDIM spr(100)\nLINE (0, 0)-(3, 3), 12, BF\nGET (0, 0)-(3, 3), spr\nPUT (100, 100), spr, PSET\nPRINT POINT(102, 102)");
    CHECK(o == " 12 \r\n" && m.pw == 640 && m.ph == 480);
    o = run(m, "SCREEN 9\nPSET (50, 50), 3\nDRAW \"C2 R10 D10\"\nPRINT POINT(60, 50); POINT(60, 60)");
    CHECK(o == " 2  2 \r\n");
    o = run(m, "SCREEN 7\nWINDOW (0, 0)-(10, 10)\nPSET (5, 5), 6\nPRINT POINT(5, 5)");
    CHECK(o == " 6 \r\n");

    std::printf("== sound\n");
    H.sounds.clear();
    o = run(m, "PLAY \"T120 L4 C D E\"\nBEEP\nSOUND 440, 18.2\nPRINT \"done\"");
    CHECK(o == "done\r\n");
    CHECK(H.sounds.size() >= 5);
    {
        int notes = 0;
        for (auto& s : H.sounds) if (s.first > 0) ++notes;
        CHECK(notes == 5);
        CHECK(H.sounds[0].first > 522 && H.sounds[0].first < 524);   // O4 C (an octave above middle C)
    }

    std::printf("== the Immediate window\n");
    o = run(m, "x = 21");
    qb::Error e;
    CHECK(m.immediate("PRINT x * 2", e));
    for (int i = 0; i < 20 && m.running(); ++i) m.tick(10);
    CHECK(m.transcript.find(" 42 ") != std::string::npos);

    std::printf("%d checks, %d failed\n", checks, failed);
    std::filesystem::remove_all(H.dir);
    return failed ? 1 : 0;
}
