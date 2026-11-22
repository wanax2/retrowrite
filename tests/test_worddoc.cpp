// test_worddoc.cpp - reading Word 97-2003 .doc files (core/worddoc.cpp), native: documents
// LibreOffice wrote as "Word 97-2003" from known text.
#include <cstdio>
#include <fstream>
#include <sstream>
#include "worddoc.h"

static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
static std::u32string textOf(const WordPara& p) {
    std::u32string s;
    for (auto& c : p.text) s += c.c;
    return s;
}
static std::string ascii(const std::u32string& s) {
    std::string o;
    for (char32_t c : s) o += c < 128 ? (char)c : '?';
    return o;
}
// the attribute of the first character of `word` in paragraph p
static int attrOf(const WordPara& p, const std::u32string& word) {
    std::u32string t = textOf(p);
    size_t i = t.find(word);
    return i == std::u32string::npos ? -1 : p.text[i].attr;
}

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "tests/data";
    std::vector<WordPara> v;
    std::string err;

    std::string raw = slurp(dir + "/word97.doc");
    CHECK(isWordDoc(raw));
    CHECK(loadWordDoc(raw, v, err));
    if (!err.empty()) std::printf("error: %s\n", err.c_str());
    CHECK(v.size() == 66);
    if (v.size() >= 6) {
        CHECK(ascii(textOf(v[0])) == "Dear Sir,");
        CHECK(ascii(textOf(v[1])) == "This has bold, italic and underlined words.");
        CHECK(attrOf(v[1], U"bold") == 1);
        CHECK(attrOf(v[1], U"italic") == 4);
        CHECK(attrOf(v[1], U"underlined") == 2);
        CHECK(attrOf(v[1], U"This") == 0);
        CHECK(attrOf(v[1], U"words") == 0);
        CHECK(v[2].align == 1);
        CHECK(v[3].align == 2);
        CHECK(v[0].align == 0);
        CHECK(textOf(v[4]) == U"Café “quotes” — dash, € euro, ü umlaut.");
        CHECK(ascii(textOf(v[5])).rfind("Line 0 of a longer document", 0) == 0);
        CHECK(ascii(textOf(v.back())) == "Yours truly");
    }

    raw = slurp(dir + "/word97tiny.doc");
    CHECK(loadWordDoc(raw, v, err));
    CHECK(v.size() == 1 && ascii(textOf(v[0])) == "Tiny.");

    raw = slurp(dir + "/word97table.doc");
    CHECK(loadWordDoc(raw, v, err));
    std::string all;
    for (auto& p : v) all += ascii(textOf(p)) + "|";
    CHECK(all.find("A1|B1|") != std::string::npos);
    CHECK(all.find("A2|B2|") != std::string::npos);
    CHECK(all.find("After the table") != std::string::npos);
    if (failed) std::printf("table doc: %s\n", all.c_str());

    // not Word
    CHECK(!isWordDoc("{\\rtf1 hello}"));
    CHECK(!loadWordDoc(std::string(600, 'x'), v, err));

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
