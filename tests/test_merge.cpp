// Mail merge tests (run under Wine): data sources, field syntaxes, statements, page breaks
// usage: test_merge.exe [folder]   (the folder holds data.xlsx made by the test script; files are
// written there too)
#include <cstdio>
#include <string>
#include "doc.h"
#include "fileio.h"
#include "merge.h"
#include "util.h"

static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
#define CHECKEQ(a, b) do { ++checks; std::string _x = (a), _y = (b); if (_x != _y) { printf("FAIL %s:%d  %s\n   got:  [%s]\n   want: [%s]\n", __FILE__, __LINE__, #a, _x.c_str(), _y.c_str()); ++fails; } } while (0)

static std::string text(const Document& d) { return toUtf8(Document::fragText(d.paras, U"|")); }
static std::string s8(const std::u32string& s) { return toUtf8(s); }

// paragraphs from "a|b|c" (UTF-8)
static void setDoc(Document& d, const std::string& s) {
    d.clear();
    d.paras.clear();
    std::u32string u = fromUtf8(s);
    size_t a = 0;
    for (;;) {
        size_t b = u.find(U'|', a);
        Para P;
        std::u32string part = u.substr(a, b == std::u32string::npos ? std::u32string::npos : b - a);
        for (char32_t c : part) P.t.push_back(Ch(c, 0));
        d.paras.push_back(P);
        if (b == std::u32string::npos) break;
        a = b + 1;
    }
}

static std::wstring dir;
static std::wstring F(const char* name) { return dir + L"\\" + utf8ToW(name); }
static void put(const char* name, const std::string& bytes) { writeFileBytes(F(name), bytes); }

static std::string pb(const Document& d) {  // which paragraphs start a page
    std::string s;
    for (auto& p : d.paras) s += p.pageBefore ? 'P' : '.';
    return s;
}

static bool merge(const Document& main, const MergeData& md, Document& out, MergeOpts o = MergeOpts(), MergeResult* r = nullptr) {
    std::wstring err;
    bool ok = mergeDocuments(main, md, out, err, o, r);
    if (!ok) printf("  merge error: %s\n", wToUtf8(err).c_str());
    return ok;
}

int wmain(int argc, wchar_t** argv) {
    dir = argc > 1 ? argv[1] : L".";
    std::wstring err;

    // ---------------------------------------------------------------- CSV + Word fields
    put("people.csv", "First,Last,Company,City\r\nAnn,Lee,Acme,Paris\r\nBob,\"Ray, Jr\",,\"New\r\nYork\"\r\n\r\nCy,\"Say \"\"hi\"\"\",Zeta,Rome\r\n");
    MergeData md;
    CHECK(loadMergeData(F("people.csv"), md, err));
    CHECK(md.kind == MS_CSV);
    CHECK(md.names.size() == 4 && s8(md.names[3]) == "City");
    CHECK(md.rows.size() == 3);
    CHECKEQ(s8(md.rows[1][1]), "Ray, Jr");
    CHECKEQ(s8(md.rows[1][3]), "New\nYork");
    CHECKEQ(s8(md.rows[2][1]), "Say \"hi\"");
    CHECK(md.fieldIndex(U"city") == 3 && md.fieldIndex(U" FIRST ") == 0 && md.fieldIndex(U"2") == 1 && md.fieldIndex(U"9") == -1);

    Document main, out;
    setDoc(main, "«DATA people.csv»|Dear «First» «Last»,|«Company»|Bye");
    // bold field keeps its formatting
    for (int i = 5; i < 12; ++i) main.paras[1].t[i].a = A_BOLD;  // «First»
    main.paras[1].align = AL_CENTER;
    MergeResult res;
    CHECK(merge(main, md, out, MergeOpts(), &res));
    CHECKEQ(text(out), "Dear Ann Lee,|Acme|Bye|Dear Bob Ray, Jr,|Bye|Dear Cy Say \"hi\",|Zeta|Bye");
    CHECKEQ(pb(out), "...P.P..");
    CHECK(res.copies == 3 && res.records == 3 && res.unknown.empty());
    CHECK(out.paras[0].t[5].a == A_BOLD && out.paras[0].t[7].a == A_BOLD && out.paras[0].t[8].a == 0);
    CHECK(out.paras[0].align == AL_CENTER && out.paras[1].align == AL_LEFT);
    CHECK(out.dirty && out.path.empty());
    // no page breaks, record range
    MergeOpts o;
    o.pageBreaks = false;
    o.first = 1;
    o.last = 1;
    CHECK(merge(main, md, out, o, &res));
    CHECKEQ(text(out), "Dear Bob Ray, Jr,|Bye");
    CHECK(res.copies == 1);
    o.first = 5;
    o.last = -1;
    CHECK(!mergeDocuments(main, md, out, err, o));
    // a value with a line break becomes two paragraphs; ASCII <<Name>>
    setDoc(main, "<<City>>!|end");
    o = MergeOpts();
    o.first = o.last = 1;
    CHECK(merge(main, md, out, o));
    CHECKEQ(text(out), "New|York!|end");
    // data file of the main document, relative to its folder
    setDoc(main, "x|«DATA people.csv»");
    main.path = dir + L"\\letter.docx";
    CHECKEQ(wToUtf8(mergeDataFileOf(main)), wToUtf8(dir + L"\\people.csv"));
    setDoc(main, "«DATA hdr.csv, body.csv»");
    main.path = L"C:\\x\\m.docx";
    CHECKEQ(wToUtf8(mergeDataFileOf(main)), "C:\\x\\body.csv");
    CHECKEQ(wToUtf8(mergeHeaderFileOf(main)), "C:\\x\\hdr.csv");
    main.path.clear();

    // ---------------------------------------------------------------- IF / ELSE / ENDIF / SET / unknown
    setDoc(main, "«IF Company»Firm: «Company»«ELSE»Private«ENDIF»|«IF City=\"Paris\"»|Bonjour!|«ELSE»|Hello!|«ENDIF»|«SET Sig=Yours»«Sig», «Nope»");
    o = MergeOpts();
    o.pageBreaks = false;
    CHECK(merge(main, md, out, o, &res));
    CHECKEQ(text(out), "Firm: Acme|Bonjour!|Yours, «Nope»|Private|Hello!|Yours, «Nope»|Firm: Zeta|Hello!|Yours, «Nope»");
    CHECK(res.unknown.size() == 1 && s8(res.unknown[0]) == "Nope");
    setDoc(main, "«IF City <> Paris»not Paris«ENDIF»«IF Last > \"M\"»late«ENDIF»");
    CHECK(merge(main, md, out, o));
    CHECKEQ(text(out), "|not Parislate|not Parislate");
    // numeric comparison
    put("nums.csv", "N\n9\n10\n");
    MergeData mn;
    CHECK(loadMergeData(F("nums.csv"), mn, err));
    setDoc(main, "«N»:«IF N>=10»big«ELSE»small«ENDIF»|<<IF N<>9>>not nine<<ENDIF>>");
    CHECK(merge(main, mn, out, o));
    CHECKEQ(text(out), "9:small||10:big|not nine");

    // ---------------------------------------------------------------- NEXT (labels)
    setDoc(main, "«First»|«NEXT»«First»|---");
    CHECK(merge(main, md, out, o, &res));
    CHECKEQ(text(out), "Ann|Bob|---|Cy|---");
    CHECK(res.copies == 2 && res.records == 3);

    // ---------------------------------------------------------------- WordStar MailMerge
    put("names.dat", "Ann,Paris\r\n\"Bob, Jr\",\r\nCy , Rome\r\n");
    setDoc(main, ".DF names.dat|.RV name, city|Hello &name&!|&city/O&|&CITY&.|.PA|Bye");
    main.path = dir + L"\\form.ws";
    CHECKEQ(wToUtf8(mergeDataFileOf(main)), wToUtf8(dir + L"\\names.dat"));
    auto rv = mergeNamesOf(main);
    CHECK(rv.size() == 2 && s8(rv[1]) == "city");
    MergeData mw;
    CHECK(loadMergeDataFor(main, mergeDataFileOf(main), mw, err));
    CHECK(mw.rows.size() == 3 && s8(mw.rows[2][0]) == "Cy");
    CHECK(merge(main, mw, out, o));
    CHECKEQ(text(out), "Hello Ann!|Paris|Paris.|.PA|Bye|Hello Bob, Jr!|.|.PA|Bye|Hello Cy!|Rome|Rome.|.PA|Bye");
    // .SV and .IF / .EL / .EF; ampersands that are not fields
    setDoc(main, ".RV name,city|.SV greet, Hi|&greet& &name& (R&D, AT&T)|.IF &city& = \"Paris\"|in France|.EL|elsewhere|.EF|end");
    CHECK(merge(main, mw, out, o));
    CHECKEQ(text(out), "Hi Ann (R&D, AT&T)|in France|end|Hi Bob, Jr (R&D, AT&T)|elsewhere|end|Hi Cy (R&D, AT&T)|elsewhere|end");
    main.path.clear();

    // ---------------------------------------------------------------- WordPerfect secondary file + ^F codes
    put("wp.sf", "Ann Lee^R\r\n12 Main St\r\nSpringfield^R\r\n^R\r\n^E\r\n\x0C"
                 "Bob Ray\x12\r\nOne Road\x12\r\nACME\x12\r\n\x05\r\n");
    MergeData mp;
    CHECK(loadMergeData(F("wp.sf"), mp, err));
    CHECK(mp.kind == MS_WP);
    CHECK(mp.rows.size() == 2 && mp.names.size() == 3 && s8(mp.names[2]) == "3");
    CHECKEQ(s8(mp.rows[0][1]), "12 Main St\nSpringfield");
    CHECKEQ(s8(mp.rows[0][2]), "");
    CHECKEQ(s8(mp.rows[1][2]), "ACME");
    {
        std::string m = "^F1^|";
        m += "\x06";
        m += "2^|^F3?^|Dear ^F1^:|^F3^|end";
        setDoc(main, m);
    }
    o.pageBreaks = true;
    CHECK(merge(main, mp, out, o));
    CHECKEQ(text(out), "Ann Lee|12 Main St|Springfield|Dear Ann Lee:||end|Bob Ray|One Road|ACME|Dear Bob Ray:|ACME|end");
    CHECKEQ(pb(out), "......P.....");
    // ^N^P^P: a list without page breaks
    setDoc(main, "* ^F1^|^N^P^P");
    CHECK(merge(main, mp, out, o, &res));
    CHECKEQ(text(out), "* Ann Lee|* Bob Ray");
    CHECKEQ(pb(out), "..");
    CHECK(res.copies == 2 && res.records == 2);
    // ^Q quits, ^D date is not empty
    setDoc(main, "^F1^^Q tail|more");
    CHECK(merge(main, mp, out, o, &res));
    CHECKEQ(text(out), "Ann Lee");
    CHECK(res.copies == 1);
    setDoc(main, "^D");
    CHECK(merge(main, mp, out, o));
    CHECK(out.paras[0].t.size() > 6);
    // WP 5.1 text forms
    put("wp51.txt", "{FIELD NAMES}name~town~~{END RECORD}\r\nAnn{END FIELD}\r\nOslo{END FIELD}\r\n{END RECORD}\r\nBob{END FIELD}\r\n{END FIELD}\r\n{END RECORD}\r\n");
    MergeData m5;
    CHECK(loadMergeData(F("wp51.txt"), m5, err));
    CHECK(m5.kind == MS_WP && m5.names.size() == 2 && s8(m5.names[1]) == "town" && m5.rows.size() == 2);
    setDoc(main, "{FIELD}name~ / {FIELD}2~|{FIELD}town?~|{IF NOT BLANK}town~has town{ELSE}no town{END IF}|{PAGE OFF}x");
    CHECK(merge(main, m5, out, o));
    CHECKEQ(text(out), "Ann / Oslo|Oslo|has town|x|Bob / |no town|x");
    CHECKEQ(pb(out), ".......");

    // ---------------------------------------------------------------- encodings and delimiters
    put("semi.csv", "\xEF\xBB\xBFName;Note\nZo\xC3\xAB;a,b\n");
    MergeData ms;
    CHECK(loadMergeData(F("semi.csv"), ms, err));
    CHECK(ms.names.size() == 2 && s8(ms.names[0]) == "Name");
    CHECKEQ(s8(ms.rows[0][0]), "Zo\xC3\xAB");
    CHECKEQ(s8(ms.rows[0][1]), "a,b");
    put("tab.txt", "A\tB\n\xE9t\xE9\t\x80\n");  // Windows-1252
    MergeData mt;
    CHECK(loadMergeData(F("tab.txt"), mt, err));
    CHECK(mt.names.size() == 2 && mt.rows.size() == 1);
    CHECKEQ(s8(mt.rows[0][0]), "\xC3\xA9t\xC3\xA9");
    CHECKEQ(s8(mt.rows[0][1]), "\xE2\x82\xAC");
    // UTF-16 LE
    {
        std::string u16 = "\xFF\xFE";
        for (char c : std::string("X,Y\r\n1,2\r\n")) {
            u16 += c;
            u16 += '\0';
        }
        put("u16.csv", u16);
        MergeData mu;
        CHECK(loadMergeData(F("u16.csv"), mu, err));
        CHECK(mu.names.size() == 2 && mu.rows.size() == 1 && s8(mu.rows[0][1]) == "2");
    }
    CHECK(!loadMergeData(F("missing.csv"), ms, err));
    // a name without extension finds name.csv
    CHECK(loadMergeData(F("people"), ms, err) && ms.rows.size() == 3);

    // ---------------------------------------------------------------- XLSX (made by the test script)
    MergeData mx;
    if (loadMergeData(F("data.xlsx"), mx, err)) {
        CHECK(mx.kind == MS_XLSX);
        CHECK(mx.names.size() == 5);
        if (mx.names.size() == 5) CHECKEQ(s8(mx.names[4]), "Joined");
        CHECK(mx.rows.size() == 2);
        if (mx.rows.size() == 2 && mx.rows[0].size() >= 5 && mx.rows[1].size() >= 4) {
            CHECKEQ(s8(mx.rows[0][0]), "Ann & Co");
            CHECKEQ(s8(mx.rows[0][1]), "42");
            CHECKEQ(s8(mx.rows[0][2]), "3.5");
            CHECKEQ(s8(mx.rows[0][3]), "TRUE");
            CHECKEQ(s8(mx.rows[0][4]), "10/12/2026");
            CHECKEQ(s8(mx.rows[1][0]), "Inline");
            CHECKEQ(s8(mx.rows[1][1]), "");
            CHECKEQ(s8(mx.rows[1][3]), "FALSE");
        }
        setDoc(main, "«Name»: «Count»");
        CHECK(merge(main, mx, out, o));
        CHECKEQ(text(out), "Ann & Co: 42|Inline: ");
    } else {
        printf("FAIL data.xlsx: %s\n", wToUtf8(err).c_str());
        ++fails;
    }

    // ---------------------------------------------------------------- data from a document table
    {
        Document t;
        t.paras.clear();
        TableDef td;
        td.widths = {10, 10};
        int tb = t.addTable(td);
        const char* cells[3][2] = {{"Who", "Where"}, {"Ann", "Oslo"}, {"Bob", "Rome"}};
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 2; ++c) {
                Para P;
                P.table = (uint16_t)tb;
                P.row = (uint16_t)r;
                P.col = (uint8_t)c;
                for (char ch : std::string(cells[r][c])) P.t.push_back(Ch((char32_t)ch, 0));
                t.paras.push_back(P);
            }
        t.paras.push_back(Para());
        CHECK(saveDocument(F("table.docx"), FMT_DOCX, t, err));
        MergeData md2;
        CHECK(loadMergeData(F("table.docx"), md2, err));
        CHECK(md2.kind == MS_DOC && md2.names.size() == 2 && md2.rows.size() == 2);
        if (md2.rows.size() == 2) CHECKEQ(s8(md2.rows[1][1]), "Rome");
    }

    // ---------------------------------------------------------------- footnotes, tables and tab sets survive
    {
        setDoc(main, "Hi «First»|cell «Last»|cell2|after");
        int id = main.newNote(Document::fragFromText(U"Note for «First»"));
        main.paras[0].t.push_back(Ch(NOTE_BASE + id, 0));
        TableDef td;
        td.widths = {12, 12};
        int tb = main.addTable(td);
        main.paras[1].table = main.paras[2].table = (uint16_t)tb;
        main.paras[2].col = 1;
        int ts = main.addTabSet({TabStop{8, TAB_RIGHT}});
        main.paras[3].tabSet = (uint16_t)ts;
        o = MergeOpts();
        o.last = 1;
        CHECK(merge(main, md, out, o));
        CHECK(out.paras.size() == 8);
        CHECK(out.notes.size() == 2);
        CHECK(out.tables.size() == 2);
        if (out.paras.size() == 8) {
            CHECK(isNoteRef(out.paras[0].t.back().c) && isNoteRef(out.paras[4].t.back().c));
            int n1 = (int)(out.paras[0].t.back().c - NOTE_BASE), n2 = (int)(out.paras[4].t.back().c - NOTE_BASE);
            CHECK(n1 != n2);
            CHECKEQ(toUtf8(Document::fragText(out.notes[n1])), "Note for Ann");
            CHECKEQ(toUtf8(Document::fragText(out.notes[n2])), "Note for Bob");
            CHECK(out.paras[1].table && out.paras[5].table && out.paras[1].table != out.paras[5].table);
            CHECK(out.tableOf(out.paras[5]) && out.tableOf(out.paras[5])->widths[0] == 12);
            CHECK(out.paras[6].col == 1);
            CHECK(out.tabsOf(out.paras[7]) && (*out.tabsOf(out.paras[7]))[0].kind == TAB_RIGHT);
            CHECK(out.paras[4].pageBefore);
            CHECKEQ(toUtf8(Document::fragText({out.paras[5]})), "cell Ray, Jr");
        }
    }

    // ---------------------------------------------------------------- helpers
    setDoc(main, "«Name» &city& ^F3^ «IF Zip»x«ENDIF» {FIELD}town~ «Name»");
    auto used = mergeFieldsUsed(main);
    CHECK(used.size() == 5);
    if (used.size() == 5) CHECK(s8(used[0]) == "Name" && s8(used[2]) == "3" && s8(used[3]) == "Zip" && s8(used[4]) == "town");
    CHECKEQ(toUtf8(Document::fragText(mergeFieldFrag(U"Name"))), "«Name»");
    CHECKEQ(toUtf8(Document::fragText(mergeFieldFrag(U"Name", MSYN_WORDSTAR))), "&Name&");
    CHECKEQ(toUtf8(Document::fragText(mergeFieldFrag(U"Name", MSYN_WP, 2))), "^F2^");
    CHECKEQ(toUtf8(Document::fragText(mergeFieldFrag(U"Name", MSYN_WP51, 2))), "{FIELD}2~");
    CHECK(mergeFieldFrag(U"N", MSYN_WORD, 0, A_BOLD)[0].t[1].a == A_BOLD);
    // empty data
    put("empty.csv", "");
    CHECK(!loadMergeData(F("empty.csv"), ms, err));
    // a main document with only statements
    setDoc(main, "«IF First»|«ENDIF»");
    CHECK(merge(main, md, out, o));
    CHECK(out.paras.size() >= 1);

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
