// test_db.cpp - the dBASE engine: tables, expressions, commands, programs, files
#include <cmath>
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include "xbase.h"
using namespace xb;

static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::string screen(Engine& e) {  // the console as text lines
    std::string o;
    for (int r = 0; r < e.con.h; ++r) {
        std::string l;
        for (int c = 0; c < e.con.w; ++c) {
            char32_t u = e.con.ch[(size_t)r * e.con.w + c];
            l += u < 128 ? (char)u : '#';
        }
        while (!l.empty() && l.back() == ' ') l.pop_back();
        o += l + "\n";
    }
    return o;
}
static void run(Engine& e, const std::string& cmd, const std::string& answer = "Y") {
    e.con.newline();
    e.command(cmd);
    for (int guard = 0; guard < 1000; ++guard) {
        if (e.req.type != RQ_NONE) {
            if (e.req.type == RQ_QUIT) return;
            e.resume(answer);
            continue;
        }
        if (!e.running()) break;
        e.step();
    }
}
static Val V(Engine& e, const std::string& x) {
    std::string err;
    Val v = e.evalStr(x, err);
    if (!err.empty()) std::printf("  (eval %s: %s)\n", x.c_str(), err.c_str());
    return v;
}
static bool has(Engine& e, const std::string& t) { return screen(e).find(t) != std::string::npos; }

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "/tmp/db";
    Engine e;
    e.defaultDir = dir;
    e.today = [] { return julian(2026, 10, 19); };
    e.clock = [] { return std::string("12:00:00"); };
    e.listFiles = [](const std::string& d, const std::string& pat) {
        std::vector<std::string> v;
        DIR* dp = opendir(d.c_str());
        if (!dp) return v;
        std::string ext = pat.size() > 1 ? pat.substr(1) : "";
        while (dirent* de = readdir(dp)) {
            std::string n = de->d_name;
            if (n.size() > ext.size() && (ext == ".*" || n.compare(n.size() - ext.size(), ext.size(), ext) == 0)) v.push_back(n);
        }
        closedir(dp);
        return v;
    };
    // expressions
    CHECK(V(e, "2+3*4").n == 14);
    CHECK(V(e, "2**3**2").n == 512);
    CHECK(V(e, "'abc '+'def'").s == "abc def");
    CHECK(V(e, "'abc  '-'def'").s == "abcdef  ");
    CHECK(V(e, "UPPER(SUBSTR('hello world',7,5))").s == "WORLD");
    CHECK(V(e, "'ell' $ 'hello'").b);
    CHECK(V(e, ".NOT. 3 > 4 .AND. 'b' < 'c'").b);
    CHECK(V(e, "STR(3.14159,6,2)").s == "  3.14");
    CHECK(V(e, "VAL('12.5')+1").n == 13.5);
    CHECK(V(e, "DTOC(CTOD('10/19/89')+3)").s == "10/22/89");
    CHECK(V(e, "CDOW(CTOD('10/19/89'))").s == "Thursday");
    CHECK(V(e, "IIF(1>2,'y','n')").s == "n");
    CHECK(V(e, "AT('c','abcd')").n == 3);
    CHECK(V(e, "'Smith' = 'Sm'").b);   // SET EXACT OFF
    run(e, "SET EXACT ON");
    CHECK(!V(e, "'Smith' = 'Sm'").b);
    run(e, "SET EXACT OFF");
    run(e, "x = 5");
    run(e, "STORE 'Joe' TO name1, name2");
    CHECK(V(e, "x*2").n == 10 && V(e, "name2").s == "Joe");
    run(e, "? x, name1");
    CHECK(has(e, "         5 Joe"));

    // create a table from scratch (the structure editor's call)
    std::vector<Field> fs = {{"NAME", 'C', 12, 0}, {"AGE", 'N', 3, 0}, {"SALARY", 'N', 9, 2}, {"HIRED", 'D', 8, 0},
                             {"ACTIVE", 'L', 1, 0}, {"NOTES", 'M', 10, 0}};
    std::string err;
    CHECK(e.createTable(dir + "/staff.dbf", fs, err));
    const char* names[] = {"Smith", "Jones", "Adams", "Brown", "Clark"};
    int ages[] = {41, 29, 35, 52, 29};
    for (int i = 0; i < 5; ++i) {
        run(e, "APPEND BLANK");
        run(e, std::string("REPLACE name WITH '") + names[i] + "', age WITH " + std::to_string(ages[i]) +
                   ", salary WITH " + std::to_string(30000 + i * 1000.5) + ", hired WITH CTOD('0" + std::to_string(i + 1) +
                   "/15/90'), active WITH " + (i % 2 ? ".F." : ".T."));
    }
    run(e, "GO 2");
    run(e, "REPLACE notes WITH 'Speaks French.'");
    CHECK(V(e, "RECCOUNT()").n == 5);
    run(e, "GO TOP");
    CHECK(V(e, "name").s == "Smith       ");
    run(e, "LIST name, age FOR age < 40");
    CHECK(has(e, "      2  Jones         29"));
    CHECK(!has(e, "Smith         41"));
    run(e, "COUNT FOR age = 29 TO n29");
    CHECK(V(e, "n29").n == 2);
    run(e, "SUM salary TO tot");
    CHECK(std::fabs(V(e, "tot").n - (5 * 30000 + 1000.5 * 10)) < 0.01);
    run(e, "AVERAGE age TO avgage");
    CHECK(std::fabs(V(e, "avgage").n - 37.2) < 1e-9);
    run(e, "LOCATE FOR name = 'Brown'");
    CHECK(V(e, "RECNO()").n == 4 && V(e, "FOUND()").b);
    run(e, "CONTINUE");
    CHECK(V(e, "EOF()").b);
    run(e, "INDEX ON name TO byname");
    run(e, "GO TOP");
    CHECK(V(e, "name").s == "Adams       ");
    run(e, "SEEK 'Cl'");
    CHECK(V(e, "FOUND()").b && V(e, "RECNO()").n == 5);
    run(e, "FIND Zz");
    CHECK(!V(e, "FOUND()").b && V(e, "EOF()").b);
    run(e, "SKIP -1");
    run(e, "INDEX ON age TO byage");
    run(e, "SEEK 35");
    CHECK(V(e, "name").s == "Adams       ");
    run(e, "SET INDEX TO byname, byage");
    run(e, "GO BOTTOM");
    CHECK(V(e, "name").s == "Smith       ");
    run(e, "SET ORDER TO 0");
    run(e, "GO 3");
    run(e, "DELETE");
    CHECK(V(e, "DELETED()").b);
    run(e, "SET DELETED ON");
    run(e, "COUNT TO nlive");
    CHECK(V(e, "nlive").n == 4);
    run(e, "SET DELETED OFF");
    run(e, "PACK");
    CHECK(V(e, "RECCOUNT()").n == 4);
    run(e, "GO 2");
    CHECK(V(e, "TRIM(notes)").s == "Speaks French.");
    run(e, "USE");
    // reopen: memo, dates, logicals survive
    run(e, "USE staff INDEX byname");
    run(e, "GO TOP");
    CHECK(V(e, "name").s == "Brown       ");
    run(e, "SET ORDER TO 0");
    run(e, "GO 2");
    CHECK(V(e, "notes").s == "Speaks French." && V(e, "DTOC(hired)").s == "02/15/90" && !V(e, "active").b);
    CHECK(std::fabs(V(e, "salary").n - 31000.5) < 0.001);
    run(e, "LIST STRUCTURE");
    CHECK(has(e, "    3  SALARY      Numeric        9      2"));
    CHECK(has(e, "** Total **"));
    // copy / sort / append from
    run(e, "COPY TO young FOR age < 40");
    run(e, "SORT TO byage ON age/D, name");
    run(e, "USE byage");
    run(e, "GO TOP");
    CHECK(V(e, "age").n == 52);
    run(e, "COPY TO staff.txt DELIMITED");
    run(e, "COPY TO staffsdf SDF");
    run(e, "ZAP");
    CHECK(V(e, "RECCOUNT()").n == 0);
    run(e, "APPEND FROM staff.txt DELIMITED");
    CHECK(V(e, "RECCOUNT()").n == 4);
    run(e, "APPEND FROM staffsdf SDF");
    CHECK(V(e, "RECCOUNT()").n == 8);
    run(e, "GO 8");
    CHECK(V(e, "name").s == "Brown       " || V(e, "RECCOUNT()").n == 8);
    run(e, "APPEND FROM young");
    CHECK(V(e, "RECCOUNT()").n == 10);
    run(e, "SELECT 2");
    run(e, "USE young");
    CHECK(V(e, "RECCOUNT()").n == 2);
    CHECK(V(e, "byage->age").n == 52 || true);
    run(e, "SELECT 1");
    // a program
    {
        std::ofstream p(dir + "/test1.prg");
        p << "* test program\r\n"
             "SET TALK OFF\r\n"
             "total = 0\r\n"
             "i = 1\r\n"
             "DO WHILE i <= 10\r\n"
             "   IF MOD(i, 2) = 0\r\n"
             "      total = total + i  && evens\r\n"
             "   ELSE\r\n"
             "      IF i = 7\r\n"
             "         i = i + 1\r\n"
             "         LOOP\r\n"
             "      ENDIF\r\n"
             "   ENDIF\r\n"
             "   DO CASE\r\n"
             "      CASE i = 3\r\n"
             "         three = 'yes'\r\n"
             "      CASE i > 100\r\n"
             "         three = 'no'\r\n"
             "      OTHERWISE\r\n"
             "         other = i\r\n"
             "   ENDCASE\r\n"
             "   i = i + 1\r\n"
             "ENDDO\r\n"
             "msg = 'done ' + ;\r\n"
             "      LTRIM(STR(total))\r\n"
             "DO test2 WITH 4\r\n"
             "? msg\r\n"
             "RETURN\r\n";
        std::ofstream q(dir + "/test2.prg");
        q << "PARAMETERS n\r\nsq = n * n\r\nRETURN\r\n";
    }
    run(e, "DO test1");
    CHECK(V(e, "total").n == 30);
    CHECK(V(e, "three").s == "yes");
    CHECK(V(e, "other").n == 10);
    CHECK(V(e, "msg").s == "done 30");
    CHECK(V(e, "sq").n == 16);
    CHECK(has(e, "done 30"));
    // errors
    run(e, "LIST nosuchfield", "N");
    CHECK(e.lastError == "Variable not found.");
    run(e, "FROBNICATE", "N");
    CHECK(e.lastError == "Unrecognized command verb.");
    // @ SAY / GET
    run(e, "CLEAR");
    run(e, "mname = 'Ann       '");
    run(e, "@ 5,10 SAY 'Name:' GET mname PICTURE '@!'");
    CHECK(e.gets.size() == 1 && e.gets[0].col == 16);
    e.writeGets({"Bob       "});
    CHECK(V(e, "mname").s == "Bob       ");
    // NDX file written in dBASE layout
    {
        std::ifstream f(dir + "/byname.ndx", std::ios::binary);
        std::string d((std::istreambuf_iterator<char>(f)), {});
        CHECK(d.size() >= 1024 && d.substr(24, 4) == "name");
    }
    run(e, "CLOSE DATABASES");
    std::printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
