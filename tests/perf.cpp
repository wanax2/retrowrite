#include <chrono>
#include <cstdio>
#include "editor.h"
#include "util.h"
using namespace std::chrono;
int main() {
    std::u32string s;
    s.reserve(52000000);
    for (int i = 0; i < 1000000; ++i) s += U("2026-10-09 06:31:22.123 INFO  worker-7 processed request id=") + itou(i) + U("\n");
    auto t0 = steady_clock::now();
    Editor e(std::make_unique<Document>());
    e.doc->paras = Document::fragFromText(s);
    e.doc->touch();
    e.lp.width = 100000; e.lp.wrap = false;
    e.ensureLayout();
    auto t1 = steady_clock::now();
    printf("chars %zu paras %zu load+layout %.0f ms\n", s.size(), e.doc->paras.size(), duration<double, std::milli>(t1 - t0).count());
    e.moveTo(Pos{500000, 10}, false);
    t0 = steady_clock::now();
    for (int i = 0; i < 100; ++i) { e.typeChar(U'x'); e.ensureLayout(); }
    t1 = steady_clock::now();
    printf("typing: %.2f ms per keystroke\n", duration<double, std::milli>(t1 - t0).count() / 100);
    t0 = steady_clock::now();
    for (int i = 0; i < 50; ++i) { e.newline(); e.ensureLayout(); e.backspace(); e.ensureLayout(); }
    t1 = steady_clock::now();
    printf("enter+backspace: %.2f ms per pair\n", duration<double, std::milli>(t1 - t0).count() / 50);
    t0 = steady_clock::now();
    e.undo(); e.ensureLayout();
    t1 = steady_clock::now();
    printf("undo: %.2f ms\n", duration<double, std::milli>(t1 - t0).count());
    // word-wrapped mode (WordPerfect style)
    e.lp.width = 65; e.lp.wrap = true; e.lp.linesPerPage = 54;
    t0 = steady_clock::now(); e.ensureLayout(); t1 = steady_clock::now();
    printf("rewrap all at 65 cols: %.0f ms, lines %zu\n", duration<double, std::milli>(t1 - t0).count(), e.lay.lines.size());
    t0 = steady_clock::now();
    for (int i = 0; i < 100; ++i) { e.typeChar(U'y'); e.ensureLayout(); }
    t1 = steady_clock::now();
    printf("typing (wrapped+paged): %.2f ms per keystroke\n", duration<double, std::milli>(t1 - t0).count() / 100);
}
