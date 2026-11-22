// Console test for extras.cpp: macros, glossary, word count, live spelling, timed backup, .BAK
// Build (from the project root, after tools/agentbuild.sh extras):
//   x86_64-w64-mingw32-g++ -std=c++17 -O1 -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 tests/test_extras.cpp
//     build/agent-extras/{extras,doc,layout,editor,util,fileio,syntax}.o build/agent-extras/miniz.o -static
//     -o build/agent-extras/test_extras.exe -lole32 -luuid -ladvapi32 -lshell32 -lgdi32 -luser32
//   wine build/agent-extras/test_extras.exe
#include <windows.h>
#include <cstdio>
#include <string>
#include "app.h"
#include "util.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

// ---- what extras.o needs from main.cpp / spell.cpp
App* gApp = nullptr;
std::vector<OverlayHooks>& overlayRegistry() {
    static std::vector<OverlayHooks> v;
    return v;
}
Editor* App::newDoc() {
    auto e = std::make_unique<Editor>(std::make_shared<Document>());
    e->doc->number = (int)eds.size() + 1;
    eds.push_back(std::move(e));
    curEd = (int)eds.size() - 1;
    return eds.back().get();
}
void App::selectDoc(int i) { curEd = i; }
void App::beep() {}
bool spellAvailable() { return true; }
static int gSpellCalls = 0;
std::vector<SpellErr> spellCheck(const std::u32string& text) {  // "teh" and "wrold" are wrong
    ++gSpellCalls;
    std::vector<SpellErr> out;
    for (const char* bad : {"teh", "wrold"}) {
        std::u32string b = U(bad);
        for (size_t p = text.find(b); p != std::u32string::npos; p = text.find(b, p + 1)) out.push_back(SpellErr{(int)p, (int)b.size()});
    }
    return out;
}
extern std::wstring gExtrasDirOverride;
void extrasBeforeSave(const std::wstring& path);
void extrasSaved(const Document& d);
void extrasShutdown();
void extrasStartup();

// ---- a look that logs what it gets and types into the editor
struct LogTheme : Theme {
    App& A;
    std::string log;
    int recKey = 0;  // this key starts / stops recording (like WordPerfect's Ctrl-F10)
    explicit LogTheme(App& a) : A(a) {}
    void draw(Screen&) override {}
    void onKey(const Key& k) override {
        char b[48];
        snprintf(b, sizeof b, "K%s%s%s%X ", k.ctrl ? "c" : "", k.alt ? "a" : "", k.shift ? "s" : "", k.vk);
        log += b;
        if (recKey && k.vk == recKey) {
            if (A.macroRecording()) A.macroStop();
            else A.macroRecord(U"WPMAC");
        }
        if (k.vk == VK_RETURN) A.ed().newline();
        if (k.vk == VK_F9) A.macroPlay(U"INNER", 2);  // a look playing a macro from a key
    }
    void onChar(char32_t c) override {
        log += "C" + toUtf8(std::u32string(1, c)) + " ";
        A.ed().typeChar(c);
    }
    const wchar_t* name() const override { return L"log"; }
};

static Key K(int vk, bool ctrl = false, bool shift = false, bool alt = false) {
    Key k;
    k.vk = vk;
    k.ctrl = ctrl;
    k.shift = shift;
    k.alt = alt;
    return k;
}
static void typeLive(App& A, const char* s) {
    for (; *s; ++s) {
        char c = *s;
        if (c >= 'a' && c <= 'z') A.keyIn(K(c - 32));
        else if (c >= 'A' && c <= 'Z') A.keyIn(K(c, false, true));
        else if (c == ' ') A.keyIn(K(VK_SPACE));
        A.charIn((char32_t)c);
    }
}
static std::string docText(const Document& d) { return toUtf8(Document::fragText(d.paras, U"|")); }
static std::string readAll(const std::wstring& p) {
    std::string s;
    readFileBytes(p, s);
    return s;
}
static int countFiles(const std::wstring& dir, const wchar_t* pat) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\" + pat).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int n = 0;
    do ++n;
    while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

int wmain() {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"rwextras" + std::to_wstring(GetCurrentProcessId());
    gExtrasDirOverride = dir;
    App A;
    gApp = &A;
    A.newDoc();
    auto* th = new LogTheme(A);
    A.theme.reset(th);
    CHECK(overlayRegistry().size() == 1);
    OverlayHooks ov = overlayRegistry()[0];

    // ================= macros
    A.macroRecord(U"T");
    CHECK(A.macroRecording());
    typeLive(A, "Hi there");
    A.keyIn(K(VK_RETURN));
    A.keyIn(K(VK_F5, true));
    A.charIn(0x2603);  // a character without a key on this keyboard
    A.keyIn(K('X', true, true, true));
    CHECK(A.macroStop());
    CHECK(!A.macroRecording());
    std::string file = readAll(dir + L"\\macros\\T.rwm");
    CHECK(file.find("TYPE Hi there\r\n") != std::string::npos);
    CHECK(file.find("KEY Enter\r\n") != std::string::npos);
    CHECK(file.find("KEY Ctrl+F5\r\n") != std::string::npos);
    CHECK(file.find("CHAR U+2603\r\n") != std::string::npos);
    CHECK(file.find("KEY Ctrl+Alt+Shift+X\r\n") != std::string::npos);
    std::string once = th->log;
    th->log.clear();
    A.ed().doc->clear();
    A.ed().cur = Pos{};
    CHECK(A.macroPlay(U"t", 3));  // names are case-insensitive
    CHECK(th->log == once + once + once);
    CHECK(docText(*A.ed().doc).find("Hi there|") == 0);
    CHECK(!A.macroPlay(U"nosuch"));

    // a look's own record key: neither the start nor the stop key ends up in the macro
    th->recKey = VK_F10;
    th->log.clear();
    A.keyIn(K(VK_F10, true));
    CHECK(A.macroRecording());
    typeLive(A, "ab");
    A.keyIn(K(VK_F10, true));
    CHECK(!A.macroRecording());
    file = readAll(dir + L"\\macros\\WPMAC.rwm");
    CHECK(file.find("TYPE ab\r\n") != std::string::npos);
    CHECK(file.find("F10") == std::string::npos);
    th->recKey = 0;

    // nesting, self-calls and a look playing a macro from a key
    writeFileBytes(dir + L"\\macros\\INNER.rwm", "TYPE x\r\n");
    writeFileBytes(dir + L"\\macros\\OUTER.rwm", "; comment\r\nPLAY INNER 3\r\nTYPE y\r\nPLAY OUTER\r\n");
    th->log.clear();
    CHECK(A.macroPlay(U"OUTER"));
    CHECK(th->log == "K58 Cx K58 Cx K58 Cx K59 Cy ");
    CHECK(!A.macroPlaying());
    // recording while a look key plays a macro: the key is recorded, the played keys are not
    A.macroRecord(U"REC2");
    A.keyIn(K(VK_F9));
    A.macroStop();
    file = readAll(dir + L"\\macros\\REC2.rwm");
    CHECK(file.find("KEY F9\r\n") != std::string::npos && file.find("\nTYPE") == std::string::npos);
    // Ctrl-Shift-P style playback during recording is recorded as PLAY
    A.macroRecord(U"REC3");
    A.macroPlay(U"INNER", 2);
    A.macroStop();
    CHECK(readAll(dir + L"\\macros\\REC3.rwm").find("PLAY INNER 2\r\n") != std::string::npos);
    // a runaway macro is cut off
    writeFileBytes(dir + L"\\macros\\BIG.rwm", "KEY Right\r\n");
    th->log.clear();
    CHECK(A.macroPlay(U"BIG", 9999));
    CHECK(th->log.size() == 9999 * 4);
    // global keys: Ctrl-Shift-R asks for a name (typed through WM_CHAR), the keys aren't recorded
    CHECK(ov.key(K('R', true, true)) == 1);
    CHECK(ov.active());
    ov.key(K(VK_BACK));
    CHECK(ov.key(K('Q', false, true)) == 2);
    ov.ch(U'Q');
    ov.key(K(VK_RETURN));
    CHECK(!ov.active() && A.macroRecording());
    typeLive(A, "z");
    CHECK(ov.key(K('R', true, true)) == 1);
    CHECK(!A.macroRecording());
    file = readAll(dir + L"\\macros\\Q.rwm");
    CHECK(file.find("TYPE z\r\n") != std::string::npos && file.find("KEY R") == std::string::npos);
    // odd names
    A.macroRecord(U"CON");
    A.macroStop();
    A.macroRecord(U"a:b?");
    A.macroStop();
    auto names = A.macroNames();
    bool con = false, ab = false;
    for (auto& n : names) {
        con = con || n == U"CON";
        ab = ab || n == U"a:b?";
    }
    CHECK(con && ab);
    CHECK(A.macroDelete(U"a:b?"));
    CHECK(!A.macroDelete(U"a:b?"));

    // ================= glossary
    A.ed().doc->clear();
    A.ed().cur = Pos{};
    Frag f = Document::fragFromText(U"Jane Doe\n12 Main St", 0);
    for (int i = 0; i < 4; ++i) f[0].t[i].a = A_BOLD;
    f[1].t.push_back(Ch(NOTE_BASE + 1, 0));  // references are dropped
    A.glossaryDefine(U"addr", f);
    CHECK(A.glossaryNames().size() == 1);
    std::vector<Para> back;
    CHECK(parseRtf(readAll(dir + L"\\glossary\\addr.rtf"), back));
    CHECK(back.size() == 2 && back[0].t.size() == 8 && back[0].t[0].a == A_BOLD && back[0].t[5].a == 0);
    typeLive(A, "Dear ADDR");
    CHECK(A.glossaryExpand(A.ed()));
    CHECK(docText(*A.ed().doc) == "Dear Jane Doe|12 Main St");
    CHECK(A.ed().doc->paras[0].t[5].a == A_BOLD);
    CHECK(A.ed().cur.p == 1 && A.ed().cur.o == 10);
    CHECK(!A.glossaryExpand(A.ed()));  // "St" is no entry
    A.ed().undo();
    A.ed().undo();
    CHECK(A.glossaryInsert(A.ed(), U"Addr"));
    CHECK(!A.glossaryInsert(A.ed(), U"none"));
    CHECK(A.glossaryDelete(U"ADDR"));
    CHECK(A.glossaryNames().empty());
    CHECK(countFiles(dir + L"\\glossary", L"*.rtf") == 0);

    // ================= word count
    {
        Editor& e = A.ed();
        e.doc->clear();
        e.cur = Pos{};
        e.lp.width = 20;
        e.lp.linesPerPage = 3;
        e.insertText(U"One two  three - four\n\nfive six");
        e.doc->paras[0].t[4].a |= A_DEL;  // "two" with its t deleted still counts as a word ("wo")
        e.doc->paras[0].t.insert(e.doc->paras[0].t.begin() + 3, Ch(NOTE_BASE + 3, 0));
        e.doc->touch();
        App::WordStats st = A.wordStats(e);
        CHECK(st.words == 6);   // "-" is no word
        CHECK(st.paras == 2);
        CHECK(st.chars == 21 - 1 + 8);
        CHECK(st.charsNoSpace == 21 - 1 - 5 + 7);
        CHECK(st.lines == 4);   // "One two  three -" / "four" / "" / "five six"
        CHECK(st.pages == 2);
        e.anchor = Pos{2, 0};
        e.cur = Pos{2, 4};
        e.selOn = true;
        st = A.wordStats(e);
        CHECK(st.words == 1 && st.chars == 4 && st.lines == 1 && st.pages == 1);
        e.selOn = false;
        // a million paragraphs
        Document& d = *e.doc;
        d.paras.assign(1000000, Para());
        for (auto& P : d.paras)
            for (char c : std::string("the quick brown fox")) P.t.push_back(Ch((char32_t)c, 0));
        d.touch();
        e.cur = e.anchor = Pos{};
        DWORD t0 = GetTickCount();
        e.ensureLayout();
        DWORD t1 = GetTickCount();
        st = A.wordStats(e);
        DWORD t2 = GetTickCount();
        App::WordStats st2 = A.wordStats(e);  // cached
        DWORD t3 = GetTickCount();
        CHECK(st.words == 4000000 && st.paras == 1000000 && st2.words == st.words);
        printf("1M paragraphs: layout %lu ms, word count %lu ms, cached %lu ms\n", t1 - t0, t2 - t1, t3 - t2);
        CHECK(t2 - t1 < 3000 && t3 - t2 < 50);
        d.clear();
        e.cur = e.anchor = Pos{};
    }

    // ================= live spelling
    {
        Editor& e = A.ed();
        Document& d = *e.doc;
        CHECK(A.spellLive(d, 0) == nullptr);  // off
        A.set.liveSpell = true;
        d.paras.assign(1, Para());
        for (char c : std::string("I saw teh wrold")) d.paras[0].t.push_back(Ch((char32_t)c, 0));
        d.paras[0].t.insert(d.paras[0].t.begin() + 2, Ch(NOTE_BASE + 1, 0));  // a reference before
        d.paras[0].t.insert(d.paras[0].t.begin() + 4, Ch(U'x', A_DEL));      // a deleted char in "saw"
        d.touch();
        e.cur = Pos{0, 0};
        const std::vector<SpellErr>* v = A.spellLive(d, 0);
        CHECK(v && v->size() == 2);
        if (v && v->size() == 2) {
            CHECK((*v)[0].start == 8 && (*v)[0].len == 3);   // "teh" in P.t offsets
            CHECK((*v)[1].start == 12 && (*v)[1].len == 5);
        }
        int calls = gSpellCalls;
        CHECK(A.spellLive(d, 0) == v);  // cached
        CHECK(gSpellCalls == calls);
        e.cur = Pos{0, 17};  // typing at the end of "wrold": not flagged yet
        v = A.spellLive(d, 0);
        CHECK(v && v->size() == 1);
        e.cur = Pos{0, 0};
        d.path = L"C:\\src\\x.cpp";
        CHECK(A.spellLive(d, 0) == nullptr);
        d.path.clear();
        // lazy: a burst of new paragraphs is not all checked at once
        d.paras.assign(200, d.paras[0]);
        for (int i = 0; i < 200; ++i) d.paras[i].t.push_back(Ch(U'0' + i % 10, 0)), d.paras[i].t.push_back(Ch(U'a' + i / 10, 0));
        Sleep(100);
        int got = 0;
        for (int i = 0; i < 200; ++i)
            if (A.spellLive(d, i)) ++got;
        CHECK(got > 0 && got < 200);
        A.set.liveSpell = false;
    }

    // ================= timed backup, recovery, .BAK
    {
        Editor& e = A.ed();
        Document& d = *e.doc;
        d.clear();
        e.cur = e.anchor = Pos{};
        e.insertText(U"backup me");
        d.path = dir + L"\\letter.txt";
        d.fmt = FMT_TXT;
        d.textEnc = ENC_CP1252;
        d.dirty = true;
        Editor* u = A.newDoc();  // an untitled rich document
        u->insertText(U"untitled text");
        u->doc->dirty = true;
        A.set.backupMinutes = 1;
        for (int i = 0; i < 59; ++i) A.tick();
        CHECK(countFiles(dir + L"\\backup", L"*.info") == 0);
        A.tick();
        CHECK(countFiles(dir + L"\\backup", L"letter~*.txt") == 1);
        CHECK(countFiles(dir + L"\\backup", L"Untitled-2~*.docx") == 1);
        CHECK(countFiles(dir + L"\\backup", L"*.info") == 2);
        // saved: the backup goes
        extrasSaved(d);
        CHECK(countFiles(dir + L"\\backup", L"letter~*") == 0);
        // closing a document: its backup goes on the next tick
        A.eds.pop_back();
        A.curEd = 0;
        A.tick();
        CHECK(countFiles(dir + L"\\backup", L"*.info") == 0);
        // a crash leaves one behind: fake a left-over from a dead process
        CreateDirectoryW((dir + L"\\backup").c_str(), nullptr);
        std::wstring bf = dir + L"\\backup\\letter~1-2.txt";
        writeFileBytes(bf, "recovered \xE9text\r\n");
        writeFileBytes(bf + L".info", "RetroWrite backup\r\npath=" + wToUtf8(d.path) +
                                          "\r\ntitle=letter.txt\r\npid=1\r\nsaved=2026-10-12 10:00\r\nfmt=1\r\nenc=3\r\nbom=0\r\neol=1\r\nfinal=1\r\n");
        writeFileBytes(d.path, "original\r\n");
        d.dirty = false;
        d.clear();
        d.dirty = false;
        extrasStartup();
        CHECK(ov.active());
        ov.key(K(VK_RETURN));
        CHECK(!ov.active());
        Editor& r = A.ed();
        CHECK(docText(*r.doc) == toUtf8(U"recovered \u00e9text"));
        CHECK(r.doc->dirty && r.doc->path == dir + L"\\letter.txt" && r.doc->textEnc == ENC_CP1252 && r.doc->eol == EOL_LF);
        CHECK(readAll(d.path) == "original\r\n");  // untouched until saved
        CHECK(countFiles(dir + L"\\backup", L"letter~1-2.txt") == 1);  // kept until saved / closed
        // .BAK
        A.set.keepBak = true;
        extrasBeforeSave(r.doc->path);
        CHECK(readAll(dir + L"\\letter.BAK") == "original\r\n");
        extrasSaved(*r.doc);
        CHECK(countFiles(dir + L"\\backup", L"letter~1-2.txt") == 0);
        // discard with D
        writeFileBytes(bf, "x");
        writeFileBytes(bf + L".info", "RetroWrite backup\r\npath=\r\ntitle=Untitled-9\r\npid=1\r\nsaved=x\r\n");
        extrasStartup();
        CHECK(ov.active());
        ov.key(K('D'));
        CHECK(!ov.active() && countFiles(dir + L"\\backup", L"*") == 2);  // . and ..
        // clean exit removes this session's backups
        r.doc->dirty = true;
        r.doc->version++;
        for (int i = 0; i < 60; ++i) A.tick();
        CHECK(countFiles(dir + L"\\backup", L"*.info") == 1);
        extrasShutdown();
        CHECK(countFiles(dir + L"\\backup", L"*.info") == 0);
    }

    // ================= word count overlay draws and sets the goal
    {
        A.ed().doc->clear();
        A.ed().cur = A.ed().anchor = Pos{};
        A.ed().insertText(U"one two three");
        A.cols = 80;
        A.rows = 25;
        CHECK(ov.key(K('W', true, true)) == 1 && ov.active());
        CHECK(ov.key(K('5')) == 2);
        ov.ch(U'5');
        CHECK(A.ed().doc->wordGoal == 5);
        Screen s;
        ov.draw(s);
        std::u32string row;
        for (int y = 0; y < 25; ++y)
            for (int x = 0; x < 80; ++x) row += s.c[y * 80 + x].ch;
        CHECK(row.find(U"60%") != std::u32string::npos);
        ov.key(K(VK_ESCAPE));
        CHECK(!ov.active());
    }

    printf(fails ? "%d FAILED\n" : "all extras tests passed\n", fails);
    return fails ? 1 : 0;
}
