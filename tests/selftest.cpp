#include <cstring>
// Console self-test for the editing core and file formats (run under Wine or Windows)
#include <cstdio>
#include <string>
#include "doc.h"
#include "editor.h"
#include "fileio.h"
#include "util.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

static std::string text(const Document& d) { return toUtf8(Document::fragText(d.paras, U"|")); }

int wmain(int argc, wchar_t** argv) {
    std::wstring out = argc > 1 ? argv[1] : L".";
    // ---- editing
    Editor e(std::make_unique<Document>());
    for (char c : std::string("Hello world")) e.typeChar((char32_t)c);
    CHECK(text(*e.doc) == "Hello world");
    e.newline();
    for (char c : std::string("Second line")) e.typeChar((char32_t)c);
    CHECK(text(*e.doc) == "Hello world|Second line");
    CHECK(e.cur.p == 1 && e.cur.o == 11);
    e.lineHome(false);
    e.up(false);
    CHECK(e.cur.p == 0);
    e.wordRight(false);
    CHECK(e.cur.o == 6);
    e.delWordRight();
    CHECK(text(*e.doc) == "Hello |Second line");
    e.undo();
    CHECK(text(*e.doc) == "Hello world|Second line");
    // selection + bold
    e.moveTo(Pos{0, 0}, false);
    e.moveTo(Pos{0, 5}, true);
    e.toggleAttr(A_BOLD);
    CHECK(e.doc->paras[0].t[0].a == A_BOLD && e.doc->paras[0].t[5].a == 0);
    // backspace joins paragraphs
    e.moveTo(Pos{1, 0}, false);
    e.backspace();
    CHECK(text(*e.doc) == "Hello worldSecond line");
    e.undo();
    CHECK(text(*e.doc) == "Hello world|Second line");
    // find / replace
    e.moveTo(Pos{0, 0}, false);
    e.find.text = U"line";
    CHECK(e.findNext());
    CHECK(e.anchor.p == 1 && e.anchor.o == 7);
    e.moveTo(Pos{0, 0}, false);
    e.find.text = U"o";
    e.find.repl = U"0";
    int n = e.replaceAll();
    CHECK(n == 3);
    CHECK(text(*e.doc) == "Hell0 w0rld|Sec0nd line");
    e.undo();
    // tracked positions survive inserts
    e.bb = Pos{1, 3};
    e.bbSet = true;
    e.moveTo(Pos{1, 0}, false);
    e.typeChar(U'X');
    CHECK(e.bb.p == 1 && e.bb.o == 4);
    e.undo();

    // ---- layout / wrapping
    Document d;
    d.paras = Document::fragFromText(U"aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii jjjj kkkk llll mmmm nnnn oooo pppp");
    Layout lay;
    LayoutParams lp;
    lp.width = 20;
    lay.build(d, lp);
    CHECK(lay.lines.size() == 4);
    CHECK(lay.lines[0].s == 0 && lay.lines[0].e == 20);
    lp.linesPerPage = 2;
    lay.build(d, lp);
    CHECK(lay.pages() == 2);

    // ---- RTF round trip
    Document src;
    src.paras = Document::fragFromText(U"Title line\nPlain été text\twith tab\nRight side");
    for (auto& c : src.paras[0].t) c.a = A_BOLD | A_UNDER;
    src.paras[0].align = AL_CENTER;
    src.paras[2].align = AL_RIGHT;
    src.paras[1].indL = 5;
    src.paras[2].pageBefore = true;
    std::wstring err;
    CHECK(saveDocument(out + L"\\t.rtf", FMT_RTF, src, err));
    Document r;
    CHECK(loadDocument(out + L"\\t.rtf", r, err));
    CHECK(text(r) == text(src));
    CHECK(r.paras[0].align == AL_CENTER && r.paras[0].t[0].a == (A_BOLD | A_UNDER));
    CHECK(r.paras[1].indL == 5);
    CHECK(r.paras[2].align == AL_RIGHT && r.paras[2].pageBefore);
    printf("rtf: %s\n", text(r).c_str());

    // ---- DOCX round trip
    CHECK(saveDocument(out + L"\\t.docx", FMT_DOCX, src, err));
    Document x;
    CHECK(loadDocument(out + L"\\t.docx", x, err));
    CHECK(text(x) == text(src));
    CHECK(x.paras[0].align == AL_CENTER && x.paras[0].t[0].a == (A_BOLD | A_UNDER));
    CHECK(x.paras[1].indL == 5);
    CHECK(x.paras[2].align == AL_RIGHT && x.paras[2].pageBefore);
    printf("docx: %s\n", text(x).c_str());

    // ---- TXT (UTF-8 and CP437)
    CHECK(saveDocument(out + L"\\t.txt", FMT_TXT, src, err));
    Document t;
    CHECK(loadDocument(out + L"\\t.txt", t, err));
    CHECK(text(t) == text(src));
    Document box;
    box.paras = Document::fragFromText(U"╔═╗ box ░▒▓");
    CHECK(saveDocument(out + L"\\dos.txt", FMT_TXT, box, err, ENC_CP437));
    Document b2;
    CHECK(loadDocument(out + L"\\dos.txt", b2, err, ENC_CP437));
    CHECK(text(b2) == text(box));
    Document b3;
    CHECK(loadDocument(out + L"\\dos.txt", b3, err));  // auto-detect should pick CP437
    CHECK(text(b3) == text(box));


    // ---- encoding / line endings round trip byte-for-byte
    {
        struct Case { const char* name; std::string bytes; TextEnc enc; bool bom; Eol eol; bool fin; };
        std::string u16le = std::string("\xFF\xFE", 2);
        for (char c : std::string("ab\r\ncd\r\n")) { u16le += c; u16le += '\0'; }
        std::string u16nobom;
        for (char c : std::string("hello world\nsecond line here\n")) { u16nobom += c; u16nobom += '\0'; }
        std::string u16be = std::string("\xFE\xFF", 2);
        for (char c : std::string("x\ny")) { u16be += '\0'; u16be += c; }
        Case cases[] = {
            {"lf", "one\ntwo\nthree\n", ENC_UTF8, false, EOL_LF, true},
            {"lf-nofinal", "one\ntwo", ENC_UTF8, false, EOL_LF, false},
            {"crlf", "a\r\nb\r\n", ENC_UTF8, false, EOL_CRLF, true},
            {"cr", "a\rb\r", ENC_UTF8, false, EOL_CR, true},
            {"bom", "\xEF\xBB\xBF" "caf\xC3\xA9\r\n", ENC_UTF8, true, EOL_CRLF, true},
            {"ansi", "caf\xE9 \x80 5\r\n", ENC_CP1252, false, EOL_CRLF, true},
            {"dos", "\xC9\xCD\xBB box\r\n\xB0\xB1\xB2\r\n", ENC_CP437, false, EOL_CRLF, true},
            {"u16le", u16le, ENC_UTF16LE, true, EOL_CRLF, true},
            {"u16nobom", u16nobom, ENC_UTF16LE, false, EOL_LF, true},
            {"u16be", u16be, ENC_UTF16BE, true, EOL_LF, false},
            {"ctrl", "esc\x1B[1m bell\x07\n", ENC_UTF8, false, EOL_LF, true},
        };
        for (const Case& c : cases) {
            std::wstring f = out + L"\\enc-" + std::wstring(c.name, c.name + strlen(c.name)) + L".txt";
            CHECK(writeFileBytes(f, c.bytes));
            Document d;
            CHECK(loadDocument(f, d, err));
            bool ok = d.textEnc == c.enc && d.bom == c.bom && d.eol == c.eol && d.finalNewline == c.fin;
            if (!ok) printf("  %s: enc %d bom %d eol %d fin %d\n", c.name, d.textEnc, d.bom, d.eol, d.finalNewline);
            CHECK(ok);
            CHECK(saveDocument(f + L".out", FMT_TXT, d, err));
            std::string back;
            CHECK(readFileBytes(f + L".out", back));
            if (back != c.bytes) printf("  %s: round trip differs (%zu vs %zu bytes)\n", c.name, back.size(), c.bytes.size());
            CHECK(back == c.bytes);
        }
        // mixed endings are reported and normalised on save
        CHECK(writeFileBytes(out + L"\\mixed.txt", "a\r\nb\nc\n"));
        Document m;
        CHECK(loadDocument(out + L"\\mixed.txt", m, err));
        CHECK(m.mixedEol && m.eol == EOL_LF);
        // lossy save is counted
        Document l;
        l.paras = Document::fragFromText(U"snow ☃ and €");
        CHECK(saveDocument(out + L"\\lossy.txt", FMT_TXT, l, err, ENC_CP1252));
        CHECK(lastSaveLossy() == 1);
        CHECK(saveDocument(out + L"\\lossy.txt", FMT_TXT, l, err, ENC_CP437));
        CHECK(lastSaveLossy() == 2);
        unsigned long long mt = 0;
        long long sz = -1;
        CHECK(fileStamp(out + L"\\lossy.txt", mt, sz) && sz > 0 && mt > 0);
    }

    // ---- tables, tab stops, newspaper columns and footnotes survive DOCX and RTF
    {
        Editor te(std::make_unique<Document>());
        te.insertText(U"Before the table");
        te.insertTable(2, 3);
        te.insertText(U"a1");
        te.typeChar(U'\t');
        te.insertText(U"b1");
        te.typeChar(U'\t');
        te.insertText(U"c1");
        te.typeChar(U'\t');
        te.insertText(U"a2");
        te.moveTo(te.doc->end(), false);
        te.insertText(U"Name\tPrice");
        te.setTabStops({TabStop{20, TAB_LEFT}, TabStop{40, TAB_DECIMAL}}, false);
        te.newline();
        te.insertText(U"Note here");
        te.insertFootnote(Document::fragFromText(U"The footnote text."));
        te.newline();
        te.insertText(U"Two column text that flows");
        te.setColumns(2, false);
        const Document& src = *te.doc;
        auto check = [&](const Document& r, const char* what) {
            int cells = 0, tabbed = 0, notes = 0, cols = 0;
            std::string cellText;
            for (const Para& P : r.paras) {
                if (P.table) {
                    ++cells;
                    for (const Ch& c : P.t) cellText += (char)c.c;
                    cellText += '|';
                }
                if (const std::vector<TabStop>* ts = r.tabsOf(P))
                    if (ts->size() == 2 && (*ts)[0].pos == 20 && (*ts)[1].kind == TAB_DECIMAL) ++tabbed;
                if (P.ncols == 2) ++cols;
                for (const Ch& c : P.t)
                    if (isNoteRef(c.c)) {
                        auto it = r.notes.find((int)(c.c - NOTE_BASE));
                        if (it != r.notes.end() && !it->second.empty() &&
                            toUtf8(Document::fragText(it->second, U"\n")).find("footnote text") != std::string::npos)
                            ++notes;
                    }
            }
            bool ok = cells == 6 && tabbed >= 1 && notes == 1 && cols >= 1 && cellText == "a1|b1|c1|a2|||";
            if (!ok) printf("  %s: cells %d (%s) tabbed %d notes %d cols %d\n", what, cells, cellText.c_str(), tabbed, notes, cols);
            CHECK(ok);
        };
        check(src, "source");
        CHECK(saveDocument(out + L"\\struct.docx", FMT_DOCX, src, err));
        Document rd;
        CHECK(loadDocument(out + L"\\struct.docx", rd, err));
        check(rd, "docx");
        CHECK(saveDocument(out + L"\\struct.rtf", FMT_RTF, src, err));
        Document rr;
        CHECK(loadDocument(out + L"\\struct.rtf", rr, err));
        check(rr, "rtf");
        CHECK(exportPdf(out + L"\\struct.pdf", src, err));
        std::string pdf2;
        CHECK(readFileBytes(out + L"\\struct.pdf", pdf2));
        CHECK(pdf2.size() > 500);
        // regex search and replace
        Editor rx(std::make_unique<Document>());
        rx.insertText(U"cat 12, dog 345, cow 6");
        rx.moveTo(Pos{0, 0}, false);
        rx.find.text = U"([a-z]+) (\\d+)";
        rx.find.repl = U"$2-$1";
        rx.find.regex = true;
        CHECK(rx.replaceAll() == 3);
        CHECK(text(*rx.doc) == "12-cat, 345-dog, 6-cow");
        // column block copy/delete/paste
        Editor cb(std::make_unique<Document>());
        cb.insertText(U"abcdef\nghijkl\nmnopqr");
        cb.lp.wrap = false;
        cb.moveTo(Pos{0, 1}, false);
        cb.colSel = true;
        cb.moveTo(Pos{2, 3}, true);
        CHECK(cb.colText() == U"bc\nhi\nno");
        cb.colDelete();
        CHECK(text(*cb.doc) == "adef|gjkl|mpqr");
        cb.colSel = false;
        cb.moveTo(Pos{0, 4}, false);
        cb.colPaste(U"XY\nZW");
        CHECK(text(*cb.doc) == "adefXY|gjklZW|mpqr");
        // column blocks in indented paragraphs: screen columns everywhere
        Editor ci(std::make_unique<Document>());
        ci.insertText(U"abcdef\nghijkl");
        ci.lp.wrap = false;
        ci.moveTo(Pos{0, 0}, false);
        ci.indent(4, 0);  // first line starts at column 4, second at 0
        ci.moveTo(Pos{0, 0}, false);
        ci.colSel = true;
        ci.moveTo(Pos{1, 6}, true);  // columns 4..6 on both lines
        if (ci.colText() != U"ab\nkl") printf("  colText [%s] indL %d %d\n", toUtf8(ci.colText()).c_str(), ci.doc->paras[0].indL, ci.doc->paras[1].indL);
        CHECK(ci.colText() == U"ab\nkl");
        ci.colSel = false;

        // table borders (none / single / double) survive DOCX and RTF
        for (int b = 0; b <= 2; ++b) {
            Editor tb(std::make_unique<Document>());
            tb.insertText(U"x");
            tb.insertTable(1, 2);
            tb.tableSetBorder(b);
            for (FileFmt f : {FMT_DOCX, FMT_RTF}) {
                std::wstring fn = out + (f == FMT_DOCX ? L"\\border.docx" : L"\\border.rtf");
                CHECK(saveDocument(fn, f, *tb.doc, err));
                Document bd;
                CHECK(loadDocument(fn, bd, err));
                int got = -1;
                for (const Para& P : bd.paras)
                    if (const TableDef* td = bd.tableOf(P)) got = td->border;
                if (got != b) printf("  border %d came back as %d (%s)\n", b, got, f == FMT_DOCX ? "docx" : "rtf");
                CHECK(got == b);
            }
        }

        // footnote 10+ get a two-digit glyph on screen and a small run in print; note edits undo
        Editor fn(std::make_unique<Document>());
        int lastId = 0;
        for (int i = 1; i <= 12; ++i) {
            fn.insertText(U"Note ");
            lastId = fn.insertFootnote(Document::fragFromText(U"Text " + itou(i)));
            fn.newline();
        }
        fn.ensureLayout();
        CHECK(fn.lay.noteNumber(lastId) == 12);
        std::vector<RowCell> rc;
        bool glyph = false;
        for (int li = 0; li < (int)fn.lay.lines.size(); ++li) {
            fn.lay.rowCells(*fn.doc, li, rc);
            for (const RowCell& c : rc)
                if (c.kind == RC_NOTE && c.ch == NOTE_GLYPH + 12) glyph = true;
        }
        CHECK(glyph);
        CHECK(exportPdf(out + L"\\notes.pdf", *fn.doc, err));
        fn.moveTo(Pos{11, 6}, false);
        CHECK(fn.footnoteAt() == lastId);
        fn.setFootnoteText(lastId, Document::fragFromText(U"Changed"));
        CHECK(Document::fragText(fn.doc->notes[lastId]) == U"Changed");
        fn.undo();
        CHECK(Document::fragText(fn.doc->notes[lastId]) == U"Text 12");
        fn.redo();
        CHECK(Document::fragText(fn.doc->notes[lastId]) == U"Changed");
    }
    // ---- 1.7: styles, outline, headers / footers / page numbers, merge fields
    {
        Editor se(std::make_unique<Document>());
        se.insertText(U"Intro\nFirst part\nbody one\nDetail\nbody two\nSecond part\nbody three\nDear «Name»,");
        se.moveTo(Pos{1, 0}, false);
        se.setStyle(STY_HEADING1);
        se.moveTo(Pos{3, 0}, false);
        se.setStyle(STY_HEADING2);
        se.moveTo(Pos{5, 0}, false);
        se.setStyle(STY_HEADING1);
        se.moveTo(Pos{0, 0}, false);
        se.setStyle(STY_TITLE);
        CHECK(se.outline().size() == 3 && se.outline()[1].level == 2);
        CHECK(se.renumberHeadings(true) == 3);
        CHECK(text(*se.doc).find("1. First part|body one|1.1 Detail|body two|2. Second part") != std::string::npos);
        se.moveTo(Pos{5, 0}, false);  // "2. Second part" up above "1. First part" (with its body)
        CHECK(se.outlineMove(-1));
        CHECK(text(*se.doc).find("Intro|2. Second part|body three|Dear \xC2\xAB" "Name\xC2\xBB,|1. First part|body one|1.1 Detail|body two") == 0);
        se.undo();
        CHECK(text(*se.doc).find("Intro|1. First part") == 0);
        se.moveTo(Pos{3, 0}, false);
        CHECK(se.outlineLevel(1) && se.headingLevelAt() == 3);
        se.setHeader(false, Document::fragFromText(U"Quarterly report"));
        Frag ft = Document::fragFromText(U"Page  of ");
        ft[0].t.insert(ft[0].t.begin() + 5, Ch{FIELD_PAGE, 0});
        ft[0].t.push_back(Ch{FIELD_PAGES, 0});
        ft[0].align = AL_CENTER;
        se.setHeader(true, ft);
        se.setPageNumbers(3, 5, 1);  // top right, starting at v, roman
        se.setSkipFirstPage(true);
        se.undo();
        CHECK(!se.doc->set.hfSkipFirst);
        se.redo();
        CHECK(se.doc->set.hfSkipFirst);
        const Document& sd = *se.doc;
        auto checkStruct = [&](const Document& r, const char* what) {
            bool ok = r.set.header.size() == 1 && r.set.footer.size() == 1 && r.set.pageNumPos == 3 && r.set.pageNumStart == 5 &&
                      r.set.pageNumFmt == 1 && r.set.hfSkipFirst;
            int fields = 0;
            for (const Para& P : r.set.footer)
                for (const Ch& c : P.t)
                    if (isField(c.c)) ++fields;
            ok = ok && fields == 2 && r.set.footer[0].align == AL_CENTER;
            ok = ok && r.paras.size() == sd.paras.size() && r.levelOf(r.paras[1]) == 1 && r.levelOf(r.paras[3]) == 3 &&
                 r.paras[0].style == STY_TITLE;
            ok = ok && text(r).find("Dear \xC2\xAB" "Name\xC2\xBB,") != std::string::npos;
            ok = ok && r.paras[1].t.size() && !(r.paras[1].t[3].a & A_BOLD);  // bold comes from the style
            if (!ok)
                printf("  %s: header %zu footer %zu fields %d pos %d start %d fmt %d skip %d paras %zu lv %d/%d style0 %d [%s]\n", what,
                       r.set.header.size(), r.set.footer.size(), fields, r.set.pageNumPos, r.set.pageNumStart, r.set.pageNumFmt,
                       r.set.hfSkipFirst, r.paras.size(), r.paras.size() > 3 ? r.levelOf(r.paras[1]) : -1,
                       r.paras.size() > 3 ? r.levelOf(r.paras[3]) : -1, r.paras[0].style, text(r).c_str());
            CHECK(ok);
        };
        checkStruct(sd, "source");
        CHECK(saveDocument(out + L"\\hf.docx", FMT_DOCX, sd, err));
        Document hd;
        CHECK(loadDocument(out + L"\\hf.docx", hd, err));
        checkStruct(hd, "docx");
        CHECK(saveDocument(out + L"\\hf.rtf", FMT_RTF, sd, err));
        Document hr;
        CHECK(loadDocument(out + L"\\hf.rtf", hr, err));
        checkStruct(hr, "rtf");
        // printed: header on page 2 only (first page skipped), roman page number, footer "Page vi of 2"
        auto hdp = std::make_shared<Document>();
        CHECK(loadDocument(out + L"\\hf.docx", *hdp, err));
        Editor pg(hdp);
        std::u32string many;
        for (int k = 0; k < 80; ++k) many += U"line " + itou(k) + U"\n";
        pg.moveTo(pg.doc->end(), false);
        pg.insertText(many);
        Layout pl;
        printLayout(*pg.doc, pl);
        std::vector<PrintRun> runs;
        auto pageText = [&](int page) {
            pageRuns(*pg.doc, pl, page, runs, true);
            std::string t;
            for (const PrintRun& r : runs)
                if (r.row < 0 || r.row >= pg.doc->set.linesPerPage) t += toUtf8(r.text) + "|";
            return t;
        };
        CHECK(pl.pages() == 2);
        CHECK(pageText(1).empty());
        std::string p2 = pageText(2);
        if (p2 != "vi|Quarterly report|Page vi of 2|") printf("  page 2 margins: [%s]\n", p2.c_str());
        CHECK(p2 == "vi|Quarterly report|Page vi of 2|");
        pg.doc->set.hfSkipFirst = false;  // for looking at in Word / LibreOffice
        CHECK(saveDocument(out + L"\\hf2.docx", FMT_DOCX, *pg.doc, err));
        CHECK(saveDocument(out + L"\\hf2.rtf", FMT_RTF, *pg.doc, err));
    }
    // ---- PDF
    Document big;
    std::u32string body;
    for (int i = 0; i < 120; ++i) body += U"Line number " + itou(i + 1) + U" of the PDF export test.\n";
    big.paras = Document::fragFromText(body);
    for (auto& c : big.paras[3].t) c.a = A_BOLD;
    for (auto& c : big.paras[4].t) c.a = A_UNDER | A_ITALIC;
    CHECK(exportPdf(out + L"\\t.pdf", big, err));
    std::string pdf;
    CHECK(readFileBytes(out + L"\\t.pdf", pdf));
    CHECK(pdf.find("/Count 3") != std::string::npos);

    printf(fails ? "%d FAILURE(S)\n" : "ALL TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}
