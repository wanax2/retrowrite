// Revisions (track changes), document compare and comments: console test (run under Wine).
// Build (see the lead's selftest line):
//   x86_64-w64-mingw32-g++ -std=c++17 -O1 -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 tests/test_revise.cpp \
//     build/agent-revise/{doc,layout,editor,util,fileio,syntax,revise}.o build/agent-revise/miniz.o -static \
//     -o build/agent-revise/test_revise.exe -lole32 -luuid -ladvapi32 -lshell32 -lgdi32 -luser32
//   wine test_revise.exe 'Z:\path\to\scratch'      (writes rev.docx / rev.rtf / rev.txt / rev.pdf there)
#include <cstdio>
#include <string>
#include "editor.h"
#include "fileio.h"
#include "layout.h"
#include "revise.h"
#include "util.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
#define CHECKEQ(a, b) do { std::string x_ = (a), y_ = (b); if (x_ != y_) { printf("FAIL %s:%d  %s\n   got  %s\n   want %s\n", __FILE__, __LINE__, #a, x_.c_str(), y_.c_str()); ++fails; } } while (0)

// "plain {+inserted+} [-deleted-] #1 (comment 1)" with paragraphs joined by '|'
static std::string marked(const Document& d) {
    std::string s;
    for (size_t p = 0; p < d.paras.size(); ++p) {
        if (p) s += "|";
        uint8_t k = 0;
        for (const Ch& c : d.paras[p].t) {
            uint8_t nk = c.a & (A_INS | A_DEL);
            if (isCommentRef(c.c)) nk = 0;
            if (nk != k) {
                if (k & A_INS) s += "+}";
                if (k & A_DEL) s += "-]";
                if (nk & A_DEL) s += "[-";
                if (nk & A_INS) s += "{+";
                k = nk;
            }
            if (isCommentRef(c.c)) s += "#" + std::to_string((int)(c.c - COMMENT_BASE));
            else s += toUtf8(std::u32string(1, (char32_t)c.c));
        }
        if (k & A_INS) s += "+}";
        if (k & A_DEL) s += "-]";
    }
    return s;
}
static void type(Editor& e, const char* s) {
    for (; *s; ++s) {
        if (*s == '\n') e.newline();
        else e.typeChar((char32_t)(unsigned char)*s);
    }
}
static std::string plain(const Document& d) { return toUtf8(Document::fragText(d.paras, U"|")); }

int wmain(int argc, wchar_t** argv) {
    std::wstring dir = argc > 1 ? argv[1] : L".";
    std::wstring err;

    // ---------------------------------------------------------------- tracking while editing
    {
        Editor e(std::make_shared<Document>());
        type(e, "Hello world");
        e.setTracking(true);
        CHECK(e.tracking() && e.doc->set.trackChanges);
        e.moveTo(Pos{0, 5}, false);
        type(e, " big");
        CHECKEQ(marked(*e.doc), "Hello{+ big+} world");
        // Backspace removes inserted text for real ...
        e.backspace();
        CHECKEQ(marked(*e.doc), "Hello{+ bi+} world");
        e.backspace();
        e.backspace();
        e.backspace();
        CHECKEQ(marked(*e.doc), "Hello world");
        // ... and marks original text, walking left; it never sticks on deleted text
        e.backspace();
        e.backspace();
        CHECKEQ(marked(*e.doc), "Hel[-lo-] world");
        CHECK(e.cur.p == 0 && e.cur.o == 3);
        type(e, "p");  // goes after the deletion: the replacement reads old then new
        CHECKEQ(marked(*e.doc), "Hel[-lo-]{+p+} world");
        CHECK(e.cur.o == 6);
        // Delete marks and steps past
        e.moveTo(Pos{0, 6}, false);
        e.del();
        CHECKEQ(marked(*e.doc), "Hel[-lo-]{+p+}[- -]world");
        CHECK(e.cur.o == 7);
        e.del();
        CHECKEQ(marked(*e.doc), "Hel[-lo-]{+p+}[- w-]orld");
        // Backspace from after deleted text skips it and takes the next one
        e.moveTo(Pos{0, 5}, false);  // just after "lo" (deleted)
        e.backspace();
        CHECKEQ(marked(*e.doc), "He[-llo-]{+p+}[- w-]orld");
        // typing over a selection: deleted, then inserted
        e.moveTo(Pos{0, 9}, false);
        e.moveTo(Pos{0, 12}, true);  // "rld"
        type(e, "X");
        CHECKEQ(marked(*e.doc), "He[-llo-]{+p+}[- w-]o[-rld-]{+X+}");
        CHECK(e.revisionCount() == 5);
        // overwrite: the old character is marked deleted, the new one inserted after it
        e.moveTo(Pos{0, 0}, false);
        e.overwrite = true;
        type(e, "J");
        e.overwrite = false;
        CHECKEQ(marked(*e.doc), "[-H-]{+J+}e[-llo-]{+p+}[- w-]o[-rld-]{+X+}");
        // plain text view: what the document says now
        Document tmp;
        tmp.paras = e.doc->paras;
        resolveRevisions(tmp, Pos{0, 0}, tmp.end(), true);
        CHECKEQ(plain(tmp), "JepoX");
        // undo walks it all back, the tracking mode stays on
        while (!e.doc->undoStack.empty()) e.undo();
        CHECKEQ(marked(*e.doc), "");
        CHECK(e.tracking());
        while (!e.doc->redoStack.empty()) e.redo();
        CHECKEQ(marked(*e.doc), "[-H-]{+J+}e[-llo-]{+p+}[- w-]o[-rld-]{+X+}");
        // next / previous revision select runs
        e.moveTo(Pos{0, 0}, false);
        CHECK(e.nextRevision(1));
        CHECK(e.hasSel() && e.anchor.o == 0 && e.cur.o == 1);
        CHECK(e.nextRevision(1));
        CHECK(e.anchor.o == 1 && e.cur.o == 2);
        CHECK(e.nextRevision(1));
        CHECK(e.anchor.o == 3 && e.cur.o == 6);
        CHECK(e.nextRevision(-1));
        CHECK(e.cur.o == 1 && e.anchor.o == 2);
        // accept / reject one run (the selection), then the rest
        CHECK(e.acceptRevisions(false) == 1);
        CHECKEQ(marked(*e.doc), "[-H-]Je[-llo-]{+p+}[- w-]o[-rld-]{+X+}");
        e.moveTo(Pos{0, 4}, false);  // inside "llo"
        CHECK(e.rejectRevisions(false) == 1);
        CHECKEQ(marked(*e.doc), "[-H-]Jello{+p+}[- w-]o[-rld-]{+X+}");
        CHECK(e.rejectRevisions(true) == 5);
        CHECKEQ(marked(*e.doc), "HJello world");  // (the J was accepted above)
        e.undo();
        CHECK(e.acceptRevisions(true) == 5);
        CHECKEQ(marked(*e.doc), "JellopoX");
        CHECK(e.revisionCount() == 0);
    }
    // ---------------------------------------------------------------- paragraphs while tracking
    {
        Editor e(std::make_shared<Document>());
        type(e, "One\nTwo");
        e.setTracking(true);
        type(e, "\nThree");
        CHECKEQ(marked(*e.doc), "One|Two|{+Three+}");
        CHECK(e.rejectRevisions(true) == 1);
        CHECKEQ(marked(*e.doc), "One|Two");  // the inserted paragraph goes with its text
        // deleting across paragraphs marks the text and keeps the breaks
        e.moveTo(Pos{0, 1}, false);
        e.moveTo(Pos{1, 2}, true);
        e.deleteSel();
        CHECKEQ(marked(*e.doc), "O[-ne-]|[-Tw-]o");
        CHECK(e.acceptRevisions(true) == 1);  // one run over the break
        CHECKEQ(marked(*e.doc), "O|o");
        e.undo();
        // a whole deleted paragraph disappears on accept
        e.moveTo(Pos{1, 0}, false);
        e.moveTo(Pos{1, 3}, true);
        e.deleteSel();
        CHECK(e.acceptRevisions(true) == 1);  // "ne" and "Two" are one run over the break
        CHECKEQ(marked(*e.doc), "O");
        // selecting typed paragraphs and deleting them removes them (and their breaks)
        Editor f(std::make_shared<Document>());
        type(f, "Keep");
        f.setTracking(true);
        type(f, "\nnew one\nnew two");
        f.moveTo(Pos{0, 4}, false);
        f.moveTo(Pos{2, 7}, true);
        f.deleteSel();
        CHECKEQ(marked(*f.doc), "Keep");
        // delete line while tracking moves on instead of sticking
        Editor g(std::make_shared<Document>());
        type(g, "a1\nb2\nc3");
        g.setTracking(true);
        g.moveTo(Pos{0, 0}, false);
        g.delLine();
        g.delLine();
        CHECKEQ(marked(*g.doc), "[-a1-]|[-b2-]|c3");
        // find skips deleted text; replace makes a deletion and an insertion
        g.moveTo(Pos{0, 0}, false);
        g.find.text = U"3";
        g.find.repl = U"three";
        CHECK(g.replaceAll() == 1);
        CHECKEQ(marked(*g.doc), "[-a1-]|[-b2-]|c[-3-]{+three+}");
        g.find.text = U"a1";
        g.moveTo(Pos{0, 0}, false);
        CHECK(!g.findNext());
    }
    // ---------------------------------------------------------------- comments
    {
        Editor e(std::make_shared<Document>());
        type(e, "Text with a note.");
        e.moveTo(Pos{0, 4}, false);
        int id = e.insertComment(Document::fragFromText(U"First remark"), U"Ada Lovelace");
        CHECK(id > 0);
        CHECKEQ(marked(*e.doc), "Text#" + std::to_string(id) + " with a note.");
        CHECK(e.commentAt() == id);
        const Comment& c = e.doc->comments[id];
        CHECK(c.author == U"Ada Lovelace" && c.initials == U"AL" && c.date.size() == 20 && c.date[10] == U'T');
        e.setCommentText(id, Document::fragFromText(U"Changed\nTwo paras"));
        CHECKEQ(toUtf8(Document::fragText(e.doc->comments[id].text, U"/")), "Changed/Two paras");
        e.undo();
        CHECKEQ(toUtf8(Document::fragText(e.doc->comments[id].text, U"/")), "First remark");
        e.redo();
        e.deleteComment(id);
        CHECKEQ(marked(*e.doc), "Text with a note.");
        e.undo();
        CHECK(e.commentAt() == id || e.doc->paras[0].t[4].c == COMMENT_BASE + (char32_t)id);
        // comment anchors are one RC_COMMENT cell in the layout
        e.ensureLayout();
        std::vector<RowCell> cells;
        e.lay.rowCells(*e.doc, 0, cells);
        CHECK(cells.size() > 4 && cells[4].kind == RC_COMMENT && cells[4].ch == COMMENT_GLYPH);
        // tracking: Backspace walks over an anchor without deleting it
        e.setTracking(true);
        e.moveTo(Pos{0, 5}, false);
        e.backspace();
        CHECKEQ(marked(*e.doc), "Tex[-t-]#" + std::to_string(id) + " with a note.");
    }
    // ---------------------------------------------------------------- files
    Document src;
    {
        Editor e(std::make_shared<Document>());
        type(e, "Plain start ");
        e.setTracking(true);
        type(e, "added");
        e.moveTo(Pos{0, 0}, false);
        e.del();
        e.del();
        e.del();
        e.del();
        e.del();  // "Plain" deleted
        e.moveTo(Pos{0, 8}, false);
        e.insertComment(Document::fragFromText(U"Why <start> & \"so\"?\nSecond line"), U"Grace Hopper");
        CHECKEQ(marked(*e.doc), "[-Plain-] st#1art {+added+}");
        src.paras = e.doc->paras;
        src.comments = e.doc->comments;
        src.nextComment = e.doc->nextComment;
        src.set.trackChanges = true;
    }
    gRevisionAuthor = U"Test Author";
    // DOCX
    CHECK(saveDocument(dir + L"\\rev.docx", FMT_DOCX, src, err));
    {
        Document d;
        CHECK(loadDocument(dir + L"\\rev.docx", d, err));
        CHECKEQ(marked(d), "[-Plain-] st#1art {+added+}");
        CHECK(d.set.trackChanges);
        CHECK(d.comments.size() == 1);
        if (!d.comments.empty()) {
            const Comment& c = d.comments.begin()->second;
            CHECKEQ(toUtf8(c.author), "Grace Hopper");
            CHECKEQ(toUtf8(c.initials), "GH");
            CHECKEQ(toUtf8(Document::fragText(c.text, U"/")), "Why <start> & \"so\"?/Second line");
        }
        std::string raw;
        readFileBytes(dir + L"\\rev.docx", raw);
        CHECK(raw.find("word/comments.xml") != std::string::npos);
    }
    // RTF
    CHECK(saveDocument(dir + L"\\rev.rtf", FMT_RTF, src, err));
    {
        Document d;
        CHECK(loadDocument(dir + L"\\rev.rtf", d, err));
        CHECKEQ(marked(d), "[-Plain-] st#1art {+added+}");
        CHECK(d.comments.size() == 1);
        if (!d.comments.empty()) {
            const Comment& c = d.comments.begin()->second;
            CHECKEQ(toUtf8(c.author), "Grace Hopper");
            CHECKEQ(toUtf8(c.initials), "GH");
            CHECKEQ(toUtf8(Document::fragText(c.text, U"/")), "Why <start> & \"so\"?/Second line");
            CHECK(c.date.size() == 20);
        }
        std::string raw;
        readFileBytes(dir + L"\\rev.rtf", raw);
        CHECK(raw.find("{\\*\\revtbl {Unknown;}{Test Author;}}") != std::string::npos);
    }
    {
        Document d;
        CHECK(loadDocument(dir + L"\\rev.rtf", d, err));
        CHECK(d.set.trackChanges);  // \\revisions
    }
    // the same document after a trip through LibreOffice (lo.docx / lo.rtf, when present)
    for (const wchar_t* lo : {L"\\lo.docx", L"\\lo.rtf"}) {
        std::string raw;
        if (!readFileBytes(dir + lo, raw)) continue;
        Document d;
        CHECK(loadDocument(dir + lo, d, err));
        std::string m = marked(d);
        CHECK(m.find("[-Plain-] st#") == 0 && m.find("art {+added+}") != std::string::npos);
        CHECK(d.comments.size() == 1 && !d.comments.empty() && d.comments.begin()->second.author == U"Grace Hopper");
        if (!d.comments.empty()) CHECKEQ(toUtf8(Document::fragText(d.comments.begin()->second.text, U"/")), "Why <start> & \"so\"?/Second line");
        printf("LibreOffice file checked: %s\n", toUtf8(fromW(lo)).c_str());
    }
    // plain text: the document as revised, no comments
    CHECK(saveDocument(dir + L"\\rev.txt", FMT_TXT, src, err));
    {
        std::string raw;
        readFileBytes(dir + L"\\rev.txt", raw);
        CHECKEQ(raw, " start added\r\n");
    }
    // clipboard RTF keeps revision marks (comments need a document, so they are left out)
    {
        Document tmp;
        tmp.paras = src.paras;
        std::vector<Para> ps;
        CHECK(parseRtf(buildRtf(tmp), ps));
        Document back;
        back.paras = ps;
        CHECKEQ(marked(back), "[-Plain-] start {+added+}");
    }
    // a DOCX from elsewhere: moves, formatting changes, a paragraph-mark revision
    {
        std::vector<Para> ps;
        parseDocxXml("<w:body><w:p><w:pPr><w:rPr><w:ins w:id=\"9\" w:author=\"x\"/></w:rPr></w:pPr>"
                     "<w:r><w:rPr><w:b/><w:rPrChange w:id=\"1\" w:author=\"x\"><w:rPr><w:i/></w:rPr></w:rPrChange></w:rPr><w:t>bold</w:t></w:r>"
                     "<w:moveFrom w:id=\"2\" w:author=\"x\"><w:r><w:t>gone</w:t></w:r></w:moveFrom>"
                     "<w:moveTo w:id=\"3\" w:author=\"x\"><w:r><w:t>here</w:t></w:r></w:moveTo>"
                     "<w:ins w:id=\"4\"><w:del w:id=\"5\"><w:r><w:delText>both</w:delText></w:r></w:del></w:ins>"
                     "</w:p></w:body>", ps);
        Document d;
        d.paras = ps;
        CHECKEQ(marked(d), "bold[-gone-]{+here+}[-{+both+}-]");
        CHECK(!ps.empty() && !ps[0].t.empty() && ps[0].t[0].a == A_BOLD);
    }
    // printing: inserted text underlined, deleted struck out, comment anchors blank
    {
        Layout lay;
        printLayout(src, lay);
        std::vector<PrintRun> runs;
        pageRuns(src, lay, 1, runs, true);
        bool struck = false, under = false, anchorPrinted = false;
        for (const PrintRun& r : runs) {
            if (r.text == U"Plain" && r.strike && r.col == 0) struck = true;
            if (r.text == U"added" && (r.a & A_UNDER) && !r.strike) under = true;
            for (char32_t ch : r.text)
                if (ch == COMMENT_GLYPH || isCommentRef(ch)) anchorPrinted = true;
            if (r.text.find(U"art") == 0 && r.col != 9) anchorPrinted = true;  // "art" stays in column 9
        }
        CHECK(struck && under && !anchorPrinted);
        CHECK(exportPdf(dir + L"\\rev.pdf", src, err));
    }
    // ---------------------------------------------------------------- compare
    {
        Document older, newer, out;
        older.paras = Document::fragFromText(U"The quick brown fox jumps.\nSecond paragraph stays.\nThis one goes away entirely.\nLast words here.");
        newer.paras = Document::fragFromText(U"The slow brown fox jumps high.\nSecond paragraph stays.\nLast words here.\nA brand new ending.");
        newer.paras[0].align = AL_CENTER;
        CHECK(compareDocuments(older, newer, out));
        CHECKEQ(marked(out), "The [-quick-]{+slow+} brown fox jumps{+ high+}.|Second paragraph stays.|"
                             "[-This one goes away entirely.-]|Last words here.|{+A brand new ending.+}");
        CHECK(out.paras[0].align == AL_CENTER);  // formatting from the newer document
        CHECK(!out.set.trackChanges);
        Document acc;
        acc.paras = out.paras;
        resolveRevisions(acc, Pos{0, 0}, acc.end(), true);
        CHECKEQ(plain(acc), plain(newer));
        Document rej;
        rej.paras = out.paras;
        resolveRevisions(rej, Pos{0, 0}, rej.end(), false);
        CHECKEQ(plain(rej), plain(older));
        Document same;
        CHECK(!compareDocuments(newer, newer, same));
        CHECKEQ(marked(same), plain(newer));
        // a document that has revisions and comments of its own, against a file
        {
            Editor e(std::make_shared<Document>());
            type(e, "The quick brown fox jumps over the lazy dog.\nSecond line of text here.");
            e.setTracking(true);
            e.moveTo(Pos{0, 4}, false);
            e.moveTo(Pos{0, 9}, true);
            type(e, "slow");
            e.moveTo(Pos{1, 19}, false);
            int cid = e.insertComment(Document::fragFromText(U"note"), U"Me");
            Document old2, res;
            old2.paras = Document::fragFromText(U"The quick red fox jumps over the dog.\nA new line.\nSecond line of text here.");
            CHECK(compareDocuments(old2, *e.doc, res));
            std::string m = marked(res);
            CHECK(m.find("|[-A new line.-]|Second line of text#" + std::to_string(cid) + " here.") != std::string::npos);
            CHECK(m.find("over the {+lazy +}dog.") != std::string::npos || m.find("over the{+ lazy+} dog.") != std::string::npos);
            Document acc2;
            acc2.paras = res.paras;
            resolveRevisions(acc2, Pos{0, 0}, acc2.end(), true);
            CHECKEQ(marked(acc2), "The slow brown fox jumps over the lazy dog.|Second line of text#" + std::to_string(cid) + " here.");
            resolveRevisions(res, Pos{0, 0}, res.end(), false);
            CHECKEQ(marked(res), "The quick red fox jumps over the dog.|A new line.|Second line of text#" + std::to_string(cid) + " here.");
        }
        // compare result through a DOCX round trip
        CHECK(saveDocument(dir + L"\\cmp.docx", FMT_DOCX, out, err));
        Document back;
        CHECK(loadDocument(dir + L"\\cmp.docx", back, err));
        CHECKEQ(marked(back), marked(out));
    }
    printf(fails ? "%d FAILURES\n" : "ALL REVISION TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}
