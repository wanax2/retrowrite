// looks.cpp - the look registry (see looks.h). To add a look: write its Theme, add a make
// function and a row below; nothing else in the shell needs to change.
#include "looks.h"
#include "app.h"
#include "util.h"

Theme* makeOS2EditTheme(App& a);  // apps/write/os2/os2edit.cpp
Theme* makeQModemTheme(App& a);   // apps/term/dos/qmodem.cpp
Theme* makeQModemProTheme(App& a);
Theme* makePCTalkTheme(App& a);
Theme* makeProcommTheme(App& a);
Theme* makeDosEditTheme(App& a);
Theme* makeEdlinTheme(App& a);
Theme* makePfsWriteTheme(App& a);
Theme* makeHarvardTheme(App& a);   // apps/graph/dos/harvard.cpp
Theme* makeLotusTheme(App& a);     // apps/sheet/dos/lotus.cpp
Theme* makeQuattroTheme(App& a);   // apps/sheet/dos/lotus.cpp (the same worksheet, Quattro Pro's screens)
Theme* makeDBaseTheme(App& a);     // apps/db/dos/dbase.cpp
Theme* makeAgendaTheme(App& a);    // apps/agenda/dos/agenda.cpp
Theme* makeSymphonyTheme(App& a);  // apps/sheet/dos/lotus.cpp (the worksheet in Symphony's windows)
Theme* makeFrameworkTheme(App& a); // apps/frame/dos/framework.cpp
Theme* makeNortonTheme(App& a);    // apps/nc/dos/nc.cpp
Theme* makeFirstChoiceTheme(App& a); // apps/fc/dos/firstchoice.cpp
Theme* makeParadoxTheme(App& a);   // apps/pdx/dos/paradox.cpp
Theme* makeEPMTheme(App& a);       // apps/write/os2/epm.cpp
Theme* makeLotusGTheme(App& a);    // apps/sheet/os2/lotusg.cpp
Theme* makeIBMWorksTheme(App& a);  // apps/works/os2/ibmworks.cpp
Theme* makeQuickenTheme(App& a);   // apps/quicken/dos/quicken.cpp
Theme* makeMSWorksTheme(App& a);   // apps/works/dos/msworks.cpp
Theme* makeXTreeTheme(App& a);     // apps/xtree/dos/xtree.cpp
Theme* makeTurboPascalTheme(App& a); // apps/pascal/dos/turbopas.cpp
Theme* makeDBase4Theme(App& a);    // apps/db/dos/dbase4cc.cpp
Theme* makeVisiCalcTheme(App& a);  // apps/sheet/dos/visicalc.cpp
Theme* makeQATheme(App& a);  // apps/qa/dos/qanda.cpp
Theme* makeNortonUtilTheme(App& a);  // apps/nu/dos/nu.cpp
Theme* makeTelixTheme(App& a);  // apps/term/dos/qmodem.cpp
Theme* makeVenturaTheme(App& a);  // apps/ventura/gem/ventura.cpp
Theme* makeParadoxOS2Theme(App& a);  // apps/pdx/os2/pdxos2.cpp
Theme* makeDescribeTheme(App& a);    // apps/write/os2/describe.cpp
Theme* makeWwivTheme(App& a);        // apps/bbs/dos/wwivlook.cpp
Theme* makeProductivityTheme(App& a);  // apps/prod/os2/productivity.cpp
Theme* makeOS2DeskTheme(App& a);       // apps/prod/os2/productivity.cpp
Theme* makePCToolsTheme(App& a);       // apps/pctools/dos/pctools.cpp
Theme* makeFoxProTheme(App& a);        // apps/db/dos/dbase.cpp (the dBASE engine in FoxPro's desktop)
Theme* makePCPlusTheme(App& a);        // apps/term/dos/qmodem.cpp
Theme* makeDesqviewTheme(App& a);      // apps/desqview/dos/desqview.cpp
Theme* makeGemDeskTheme(App& a);       // apps/gem/gem/gemdesk.cpp
Theme* makeQBasicTheme(App& a);        // apps/qbasic/dos/qbasic.cpp
Theme* makePcboardTheme(App& a);       // apps/bbs/dos/wwivlook.cpp (the board run as PCBoard)
Theme* makeNortonEditorTheme(App& a);  // apps/write/dos/ne.cpp
Theme* makeMagellanTheme(App& a);      // apps/magellan/dos/magellan.cpp
Theme* makeTelemateTheme(App& a);      // apps/term/dos/qmodem.cpp
Theme* makeWPOS2Theme(App& a);         // apps/write/os2/describe.cpp (the WYSIWYG view as WordPerfect)
Theme* makeMesaTheme(App& a);          // apps/sheet/os2/lotusg.cpp (the PM worksheet desktop as Mesa 2)
Theme* makeFC2Theme(App& a);           // apps/nc/dos/nc.cpp (the Commander for OS/2)
Theme* makeGemPaintTheme(App& a);      // apps/gem/gem/gempaint.cpp

const std::vector<LookInfo>& looks() {
    static const std::vector<LookInfo> v = {
        // DOS word processors
        {TH_WP, "wp", "wp42|wordperfect", "WordPerfect 4.2", "1986", APP_WRITE, LF_DOS, "DOS word processors", makeWPTheme},
        {TH_WP51, "wp51", "", "WordPerfect 5.1", "1989", APP_WRITE, LF_DOS, "DOS word processors", makeWP51Theme},
        {TH_WS, "ws", "wordstar", "WordStar 3.3", "1983", APP_WRITE, LF_DOS, "DOS word processors", makeWSTheme},
        {TH_WD, "word", "msword|wd", "Microsoft Word 5", "1989", APP_WRITE, LF_DOS, "DOS word processors", makeWDTheme},
        {TH_PCW, "pcw", "pcwrite", "PC-Write 3", "1987", APP_WRITE, LF_DOS, "DOS word processors", makePCWTheme},
        {TH_DW, "dw", "displaywrite", "IBM DisplayWrite 4", "1986", APP_WRITE, LF_DOS, "DOS word processors", makeDWTheme},
        {TH_MM, "mm", "multimate", "MultiMate Advantage", "1985", APP_WRITE, LF_DOS, "DOS word processors", makeMMTheme},
        {TH_PFSWRITE, "pfs", "pfswrite|pfs:write", "PFS:Write", "1983", APP_WRITE, LF_DOS, "DOS word processors", makePfsWriteTheme},
        {TH_XY, "xy", "xywrite", "XyWrite III Plus", "1986", APP_WRITE, LF_DOS, "DOS word processors", makeXYTheme},
        // DOS programmer's editors
        {TH_TC, "tc", "turboc", "Turbo C++ IDE", "1990", APP_WRITE, LF_DOS, "DOS programmer's editors", makeTCTheme},
        {TH_TURBOPAS, "tp", "turbopascal|tp55|pascal|tpascal", "Turbo Pascal 5.5", "1989", APP_WRITE, LF_DOS, "DOS programmer's editors", makeTurboPascalTheme},
        {TH_QBASIC, "qbasic", "qb|basic|qbasic11|gwbasic", "QBasic 1.1", "1991", APP_WRITE, LF_OS2, "DOS programmer's editors", makeQBasicTheme},
        {TH_BRIEF, "brief", "", "Brief 3", "1987", APP_WRITE, LF_DOS, "DOS programmer's editors", makeBriefTheme},
        {TH_NE, "ne", "nortoneditor|ne2|nedit", "Norton Editor 2", "1990", APP_WRITE, LF_DOS, "DOS programmer's editors", makeNortonEditorTheme},
        {TH_QE, "qedit", "q|qe", "QEdit Advanced", "1989", APP_WRITE, LF_DOS, "DOS programmer's editors", makeQETheme},
        {TH_DOSEDIT, "edit", "dosedit|msedit", "MS-DOS Editor", "1991", APP_WRITE, LF_DOS, "DOS programmer's editors", makeDosEditTheme},
        {TH_EDLIN, "edlin", "", "Edlin", "1981", APP_WRITE, LF_DOS, "DOS programmer's editors", makeEdlinTheme},
        {TH_VI, "vi", "", "vi", "1976", APP_WRITE, LF_DOS, "DOS programmer's editors", makeVITheme},
        // OS/2
        {TH_OS2E, "os2e", "os2edit|e", "OS/2 System Editor", "1992", APP_WRITE, LF_OS2, "OS/2", makeOS2EditTheme},
        {TH_EPM, "epm", "enhancededitor|epm6", "EPM (Enhanced Editor)", "1992", APP_WRITE, LF_OS2, "OS/2", makeEPMTheme},
        {TH_WPOS2, "wpos2", "wp52|wordperfectos2|wpo|wp52os2", "WordPerfect 5.2 for OS/2", "1992", APP_WRITE, LF_OS2, "OS/2", makeWPOS2Theme},
        {TH_MESA, "mesa", "mesa2|athena", "Mesa 2", "1994", APP_SHEET, LF_OS2, "OS/2", makeMesaTheme},
        {TH_LOTUSG, "123g", "lotusg|1-2-3/g|123/g", "Lotus 1-2-3/G", "1991", APP_SHEET, LF_OS2, "OS/2", makeLotusGTheme},
        {TH_IBMWORKS, "works", "ibmworks|bonuspak", "IBM Works", "1994", APP_FRAMES, LF_OS2, "OS/2", makeIBMWorksTheme},
        {TH_PDXOS2, "pdxos2", "paradoxos2|pdx2|paradox-os2", "Paradox for OS/2", "1990", APP_DB, LF_OS2, "OS/2", makeParadoxOS2Theme},
        {TH_DESCRIBEN, "describe4", "dsc|describewp", "DeScribe Word Publisher 4", "1993", APP_WRITE, LF_OS2, "OS/2", makeDescribeTheme},
        {TH_FC2, "fc2", "filecommander|fcos2|filecommander2", "File Commander/2", "1995", APP_FILES, LF_DOS, "OS/2", makeFC2Theme},
        {TH_OS2DESK, "os2desk", "wps|workplace|os2|desktop|cmd|os2cmd", "OS/2 Desktop", "1993", APP_FILES, LF_OS2, "OS/2", makeOS2DeskTheme},
        {TH_PRODUCTIVITY, "productivity", "prod|os2prod|applets|planner|os2applets", "OS/2 Productivity", "1993", APP_PIM, LF_OS2, "OS/2", makeProductivityTheme},
        {TH_VENTURA, "ventura", "vp|ventura2|venturapublisher", "Ventura Publisher 2", "1988", APP_DTP, LF_OS2, "GEM", makeVenturaTheme},
        {TH_GEMPAINT, "gempaint", "paint|gpaint|img", "GEM Paint", "1986", APP_PAINT, LF_OS2, "GEM", makeGemPaintTheme},
        {TH_GEMDESK, "gem", "gemdesk|gemdesktop|gemwrite|gem3|drgem", "GEM Desktop", "1988", APP_FILES, LF_OS2, "GEM", makeGemDeskTheme},
        // OS/2 word processors: Amber Pro, the suite's graphical word processor (AmberPro\AmberPro.exe)
        {TH_AMIPRO, "amipro", "ami", "Ami Pro 3 (Amber Pro)", "1993", APP_WRITE, LF_EXTERNAL, "OS/2 word processors - Amber Pro", nullptr, "amipro"},
        {TH_WORDPRO, "wordpro", "", "Word Pro (Amber Pro)", "1997", APP_WRITE, LF_EXTERNAL, "OS/2 word processors - Amber Pro", nullptr, "wordpro"},
        {TH_DESCRIBE, "describe", "", "DeScribe 5 (Amber Pro)", "1996", APP_WRITE, LF_EXTERNAL, "OS/2 word processors - Amber Pro", nullptr, "describe"},
        // DOS spreadsheets: the spreadsheet app (its own worksheet, apps/sheet)
        {TH_VISICALC, "visicalc", "vc|visi", "VisiCalc", "1981", APP_SHEET, LF_DOS, "DOS spreadsheets", makeVisiCalcTheme},
        {TH_LOTUS, "123", "lotus|lotus123|l123|1-2-3", "Lotus 1-2-3", "1985", APP_SHEET, LF_DOS, "DOS spreadsheets", makeLotusTheme},
        {TH_QUATTRO, "qpro", "quattro|quattropro|qp", "Quattro Pro", "1989", APP_SHEET, LF_DOS, "DOS spreadsheets", makeQuattroTheme},
        // DOS integrated software
        {TH_SYMPHONY, "symphony", "sym|lotussymphony", "Lotus Symphony", "1984", APP_SHEET, LF_DOS, "DOS integrated software", makeSymphonyTheme},
        {TH_FRAMEWORK, "framework", "fw|frame|framework2", "Framework II", "1985", APP_FRAMES, LF_DOS, "DOS integrated software", makeFrameworkTheme},
        {TH_MSWORKS, "msworks", "worksdos|ms-works|mswks", "Microsoft Works 2", "1989", APP_FRAMES, LF_DOS, "DOS integrated software", makeMSWorksTheme},
        {TH_FIRSTCHOICE, "firstchoice", "fc|choice|pfs1st|first", "PFS:First Choice", "1986", APP_FRAMES, LF_DOS, "DOS integrated software", makeFirstChoiceTheme},
        // DOS shells
        {TH_XTREE, "xtree", "xtg|xtreegold|xtgold", "XTree Gold", "1989", APP_FILES, LF_DOS, "DOS shells", makeXTreeTheme},
        {TH_PCTOOLS, "pctools", "pct|pcshell|pctools6|centralpoint", "PC Tools Deluxe 6", "1990", APP_FILES, LF_DOS, "DOS shells", makePCToolsTheme},
        {TH_DESQVIEW, "desqview", "dv|dv2|quarterdeck|multitask", "DESQview 2", "1988", APP_FILES, LF_DOS, "DOS shells", makeDesqviewTheme},
        {TH_MAGELLAN, "magellan", "lotusmagellan|mag|explore", "Lotus Magellan", "1988", APP_FILES, LF_DOS, "DOS shells", makeMagellanTheme},
        {TH_NORTON, "nc", "norton|commander|nortoncommander", "Norton Commander", "1989", APP_FILES, LF_DOS, "DOS shells", makeNortonTheme},
        // DOS utilities
        {TH_NU, "nu", "nortonutilities|nutil|ndd|si", "Norton Utilities 5", "1990", APP_UTIL, LF_DOS, "DOS utilities", makeNortonUtilTheme},
        // DOS databases
        {TH_DBASE, "dbase", "db3|dbase3|dbaseiii|dot", "dBASE III PLUS", "1986", APP_DB, LF_DOS, "DOS databases", makeDBaseTheme},
        {TH_DBASE4, "dbase4", "db4|dbaseiv|controlcenter|cc", "dBASE IV", "1988", APP_DB, LF_DOS, "DOS databases", makeDBase4Theme},
        {TH_PARADOX, "paradox", "pdox|px|paradox3", "Paradox 3.5", "1990", APP_DB, LF_DOS, "DOS databases", makeParadoxTheme},
        {TH_FOXPRO, "foxpro", "fox|foxpro2|fp", "FoxPro 2", "1991", APP_DB, LF_DOS, "DOS databases", makeFoxProTheme},
        {TH_QA, "qa", "q&a|qanda|symantec", "Q&A 4", "1991", APP_DB, LF_DOS, "DOS databases", makeQATheme},
        // DOS personal finance
        {TH_QUICKEN, "quicken", "qk|q4|intuit", "Quicken 4", "1990", APP_MONEY, LF_DOS, "DOS personal finance", makeQuickenTheme},
        // DOS personal information managers
        {TH_AGENDA, "agenda", "lotusagenda|ag|pim", "Lotus Agenda", "1988", APP_PIM, LF_DOS, "DOS personal information managers", makeAgendaTheme},
        // DOS presentation graphics
        {TH_HARVARD, "harvard", "hg|harvardgraphics", "Harvard Graphics", "1986", APP_WRITE, LF_DOS, "DOS presentation graphics", makeHarvardTheme},
        // DOS communications
        {TH_PCTALK, "pctalk", "pct|pctalk3", "PC-Talk III", "1984", APP_WRITE, LF_DOS, "DOS communications", makePCTalkTheme},
        {TH_PROCOMM, "procomm", "pc|procomm2", "ProComm", "1985", APP_WRITE, LF_DOS, "DOS communications", makeProcommTheme},
        {TH_PCPLUS, "pcplus", "procommplus|pcp|pcplus2", "ProComm Plus 2", "1991", APP_WRITE, LF_DOS, "DOS communications", makePCPlusTheme},
        {TH_QMODEM, "qmodem", "qm|qm45", "QModem 4.5", "1991", APP_WRITE, LF_DOS, "DOS communications", makeQModemTheme},
        {TH_QMPRO, "qmpro", "qmodempro|qmp", "QModemPro", "1992", APP_WRITE, LF_DOS, "DOS communications", makeQModemProTheme},
        {TH_TELIX, "telix", "tlx|telix3|salt", "Telix", "1991", APP_WRITE, LF_DOS, "DOS communications", makeTelixTheme},
        {TH_TELEMATE, "telemate", "tm|tm4|whiteriver", "Telemate 4", "1991", APP_WRITE, LF_DOS, "DOS communications", makeTelemateTheme},
        {TH_WWIV, "wwiv", "wwiv4|wwiv412|wwiv424|bbs", "WWIV 4.12", "1990", APP_BBS, LF_DOS, "DOS bulletin boards", makeWwivTheme},
        {TH_PCBOARD, "pcboard", "pcb|pcb145|clark|pcboard14", "PCBoard 14.5", "1991", APP_BBS, LF_DOS, "DOS bulletin boards", makePcboardTheme},
    };
    return v;
}

const LookInfo* lookById(int id) {
    for (const LookInfo& l : looks())
        if (l.id == id) return &l;
    return nullptr;
}

const LookInfo* lookByKey(const std::wstring& key0) {
    std::wstring key = lowerW(key0);
    while (!key.empty() && (key[0] == L'/' || key[0] == L'-')) key.erase(0, 1);
    if (key.empty()) return nullptr;
    for (const LookInfo& l : looks()) {
        std::wstring names = utf8ToW(std::string(l.key) + "|" + l.aliases);
        size_t a = 0;
        for (;;) {
            size_t b = names.find(L'|', a);
            if (names.substr(a, b == std::wstring::npos ? std::wstring::npos : b - a) == key) return &l;
            if (b == std::wstring::npos) break;
            a = b + 1;
        }
    }
    return nullptr;
}

int nextLookId(int id, int dir) {
    std::vector<const LookInfo*> v;  // the looks RetroWrite shows itself
    for (const LookInfo& l : looks())
        if (l.family != LF_EXTERNAL) v.push_back(&l);
    int n = (int)v.size(), at = 0;
    for (int i = 0; i < n; ++i)
        if (v[i]->id == id) at = i;
    return v[((at + dir) % n + n) % n]->id;
}

const char* appName(int app) {
    switch (app) {
        case APP_WRITE: return "Word processing";
        case APP_SHEET: return "Spreadsheet";
        case APP_DB: return "Database";
        case APP_PIM: return "Personal information";
        case APP_FRAMES: return "Integrated";
        case APP_FILES: return "File management";
        case APP_MONEY: return "Personal finance";
        case APP_UTIL: return "Disk utilities";
        case APP_DTP: return "Desktop publishing";
        case APP_BBS: return "Bulletin board";
        case APP_PAINT: return "Painting";
        default: return "";
    }
}
