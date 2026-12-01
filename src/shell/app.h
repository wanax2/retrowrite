// app.h - services shared by the WordPerfect and Turbo C front ends
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "editor.h"
#include "fileio.h"
#include "screen.h"
#include "looks.h"

class Canvas;  // render/pm/canvas.h

struct SpellErr {
    int start, len;
};

#include "input.h"

class Theme {
public:
    virtual ~Theme() {}
    virtual void draw(Screen& s) {}       // DOS looks (LF_DOS): the text screen
    virtual void paint(Canvas& c) {}      // OS/2 looks (LF_OS2): the graphical canvas; mouse in pixels
    virtual void onKey(const Key& k) = 0;
    virtual void onChar(char32_t c) = 0;
    virtual void onMouse(int x, int y, MouseEv ev) {}
    virtual void onWheel(int lines) {}
    virtual void onActivate() {}
    virtual bool requestClose() { return true; }  // window close button
    virtual bool idle() const { return true; }      // no menu/dialog/prompt open (safe to ask something)
    virtual void onDiskChanged(int ed) {}            // file of A.eds[ed] changed on disk: ask what to do
    virtual const wchar_t* name() const = 0;
    virtual bool wantsAltTap() const { return false; }  // Alt pressed and released alone arrives as Key{VK_MENU}
};

enum ThemeId {
    TH_WP = 0, TH_TC, TH_WS, TH_WD,                  // 1.0 - 1.4
    TH_WP51, TH_PCW, TH_DW, TH_MM, TH_XY,            // more word processors
    TH_BRIEF, TH_QE, TH_VI,                          // programmer's editors
    TH_OS2E,                                         // 1.8: OS/2 System Editor
    TH_AMIPRO, TH_WORDPRO, TH_DESCRIBE,              // 1.9: Amber Pro's looks (a separate program)
    TH_QMODEM, TH_QMPRO,                             // 1.10: QModem 4.5, QModemPro (DOS)
    TH_PCTALK, TH_PROCOMM,                           // 1.11: PC-Talk III, ProComm
    TH_DOSEDIT, TH_EDLIN, TH_PFSWRITE,               // 1.12: MS-DOS Editor, Edlin, PFS:Write
    TH_HARVARD,                                      // 1.12: Harvard Graphics
    TH_LOTUS,                                        // 1.13: Lotus 1-2-3 (the spreadsheet app)
    TH_DBASE,                                        // 1.14: dBASE III PLUS (the database app)
    TH_QUATTRO,                                      // 1.14: Quattro Pro (spreadsheet)
    TH_AGENDA,                                       // 1.15: Lotus Agenda (personal information manager)
    TH_SYMPHONY,                                     // 1.17: Lotus Symphony (integrated: the 1-2-3 worksheet)
    TH_FRAMEWORK,                                    // 1.18: Ashton-Tate Framework (integrated: a desktop of frames)
    TH_NORTON,                                       // 1.19: The Norton Commander (file manager)
    TH_FIRSTCHOICE,                                  // 1.20: PFS:First Choice (integrated)
    TH_PARADOX,                                      // 1.21: Paradox (relational database, Query By Example)
    TH_EPM,                                          // 1.22: EPM, the OS/2 Enhanced Editor
    TH_LOTUSG,                                       // 1.23: Lotus 1-2-3/G (OS/2 spreadsheet)
    TH_IBMWORKS,                                     // 1.24: IBM Works (OS/2 Warp BonusPak)
    TH_QUICKEN,                                      // 1.25: Quicken 4 for DOS (personal finance)
    TH_MSWORKS,                                      // 1.26: Microsoft Works 2 for DOS (integrated)
    TH_XTREE,                                        // 1.27: XTree Gold (file manager)
    TH_TURBOPAS,                                     // 1.28: Turbo Pascal 5.5 (IDE, compiler, debugger)
    TH_DBASE4,                                       // 1.29: dBASE IV Control Center
    TH_VISICALC,                                     // 1.30: VisiCalc
    TH_QA,                                           // 1.31: Q&A
    TH_NU,                                           // 1.32: Norton Utilities
    TH_TELIX,                                        // 1.33: Telix
    TH_VENTURA,                                      // 1.34: Ventura Publisher
    TH_PDXOS2,                                       // 1.35: Paradox for OS/2
    TH_DESCRIBEN,                                    // 1.36: DeScribe (native)
    TH_WWIV,                                         // 1.38: WWIV 4.12 (a bulletin board)
    TH_PRODUCTIVITY,                                 // 1.40: the OS/2 2.1 Productivity folder (applets)
    TH_OS2DESK,                                      // 1.42: the OS/2 2.1 Workplace Shell desktop and command prompts
    TH_PCTOOLS,                                      // 1.43: PC Tools Deluxe 6 (PC Shell and the Desktop)
    TH_FOXPRO, TH_PCPLUS, TH_DESQVIEW,               // 1.44: FoxPro 2, ProComm Plus 2, DESQview 2
    TH_GEMDESK, TH_PCBOARD,                          // 1.45: GEM Desktop, PCBoard
    TH_QBASIC,                                       // 1.47: QBasic 1.1
    TH_NE, TH_MAGELLAN, TH_TELEMATE,                 // 1.48: Norton Editor, Lotus Magellan, Telemate
    TH_WPOS2, TH_MESA, TH_FC2,                       // 1.49: WordPerfect 5.2 for OS/2, Mesa 2, File Commander/2
    TH_GEMPAINT,                                     // 1.50: GEM Paint
    TH_WP60, TH_WS7, TH_PROWRITE, TH_VOLKS, TH_LEADING,  // 1.54: WordPerfect 6.0, WordStar 7, Professional Write,
                                                     //       Volkswriter 3, Leading Edge Word Processor
    TH_MULTIEDIT, TH_KEDIT, TH_SPF, TH_TBASIC, TH_CLIPPER,  // 1.55: Multi-Edit, KEDIT, SPF/PC, Turbo Basic, Clipper
    TH_SUPERCALC, TH_CROSSTALK, TH_VISIONX, TH_TELEGARD, TH_RENEGADE, TH_WILDCAT, TH_SHEZ, TH_FASTBACK,  // 1.56
    TH_WIN31, TH_NOTEPAD, TH_WRITE31,                // 1.58: Windows 3.1 Program Manager / File Manager, Notepad, Write
    TH_GEMDRAW, TH_FIRSTWORD,                        // 1.59: GEM Draw, 1st Word Plus
    TH_WORD55, TH_EXCELOS2,                          // 1.60: Microsoft Word 5.5, Excel for OS/2
    TH_MULTIPLAN, TH_SPRINT,                         // 1.61: Multiplan, Sprint
    TH_WS2000, TH_PCFILE,                            // 1.62: WordStar 2000, PC-File
    TH_OUTLINE, TH_ICONEDIT,                         // 1.63: PC-Outline, the OS/2 Icon Editor
    TH_COUNT                                         // ids are stable; see looks.cpp for the order shown
};

struct Settings {
    int theme = TH_WP;
    bool nineDot = true;      // 9-pixel VGA character cells
    int scale = 0;            // 0 = auto
    bool wordstar = false;    // Turbo C: full WordStar diamond instead of Ctrl-C/V/X/Z
    bool autoIndent = true;   // Turbo C
    bool tcWrap = true;       // Turbo C: wrap long lines (never for code files)
    int wpColors = 0;         // WordPerfect colour scheme
    bool blink = true;        // blinking cursor
    bool fullscreen = false;
    bool fixed80 = false;     // always 80x25, scaled to the window
    int gramLevel = 1;        // grammar checker: 0 casual, 1 standard, 2 formal
    int wsColors = 0;         // WordStar colour scheme
    int wsHelp = 3;           // WordStar help level 0..3
    int wdColors = 0;         // Word colour scheme
    bool wdRuler = true;      // Word: ruler in the window border
    int wdVisible = 0;        // Word: 0 none, 1 partial, 2 complete (paragraph marks etc.)
    int winX = -1, winY = -1, winW = 0, winH = 0;
    bool maximized = false;
    std::wstring lastDir;
    std::vector<std::wstring> recent;
    bool singleInstance = true;  // open files from Explorer in the running window
    bool restoreSession = true;  // reopen last files when started without any
    bool watchFiles = true;      // notice when an open file changes on disk
    std::map<std::string, int> opts;  // per-look options, INI section [Looks]
    bool syntax = true;          // syntax colouring of code files (code-style looks)
    bool lineNumbers = false;    // line numbers in code-style looks
    bool bracketMatch = true;    // highlight the partner of the bracket at the cursor
    bool regexSearch = false;    // searches use regular expressions
    int backupMinutes = 10;      // timed backup interval (0 = off)
    bool keepBak = false;        // keep the previous version as name.BAK when saving
    bool liveSpell = false;      // spell check as you type (word-processor looks)
    std::wstring userName;       // author of revisions and comments (default: Windows user name)
};

class App {
public:
    Settings set;
    std::vector<std::unique_ptr<Editor>> eds;
    int curEd = 0;
    std::unique_ptr<Theme> theme;

    Editor& ed() { return *eds[curEd]; }
    int cols = 80, rows = 25;

    // documents
    Editor* newDoc();                       // appends, makes current
    void closeDoc(int i);                   // never leaves zero docs (also closes its views)
    // extra views (split windows) on a document: their own cursor and scrolling, same text
    std::vector<std::unique_ptr<Editor>> views;
    ~App() { theme.reset(); }  // the look goes before the editors and views it points at
    Editor* newView(Editor& of);
    void closeView(Editor* v);
    Editor* primaryOf(const Editor* v);     // the eds entry showing the same document
    void selectDoc(int i);
    bool openInto(Editor& e, const std::wstring& path, std::wstring& err, TextEnc enc = ENC_AUTO);
    bool insertFile(Editor& e, const std::wstring& path, std::wstring& err, TextEnc enc = ENC_AUTO);
    bool save(Editor& e, const std::wstring& path, std::wstring& err, FileFmt fmt = FMT_NONE, TextEnc enc = ENC_AUTO,
              bool exportOnly = false);
    Editor* open(const std::wstring& path, int line, std::wstring& err);  // switches to it if already open
    bool reload(Editor& e, TextEnc enc, std::wstring& err, bool toEnd = false);
    void checkDisk();              // timer / activation: notice external changes
    void ignoreDiskChange(Editor& e);
    void setFollow(Editor& e, bool on);
    std::u32string notice;         // one-line message for the theme to show
    int opt(const char* key, int def) const;   // per-look option (persisted)
    void setOpt(const char* key, int v);
    std::u32string encLabel(const Editor& e);  // "UTF-8 CRLF" etc. for status lines
    // Windows integration (integrate.cpp style helpers in main.cpp)
    bool shellRegistered();
    bool shellRegister(bool on);   // HKCU: "Edit with RetroWrite" + Open with
    bool notepadReplaced();
    bool notepadReplace(bool on);  // HKLM IFEO, asks for elevation
    bool pdf(Editor& e, const std::wstring& path, std::wstring& err);
    bool print(Editor& e, int pageFrom, int pageTo, bool dialog, std::wstring& err);  // pages 0 = all
    Frag clipFrag;                          // internal clipboard (keeps formatting)
    bool clipColumn = false;                // the clipboard holds a column (box) block
    unsigned long clipSeq = 0;
    bool printerSetup();
    std::wstring printerName();
    void openWithShell(const std::wstring& path);
    void runCommand(const std::wstring& cmd);  // in a console window (cmd /k)
    std::wstring fullPath(const std::wstring& p);   // relative to cwd
    std::wstring cwd();
    void setCwd(const std::wstring& d);
    void addRecent(const std::wstring& p);

    // clipboard
    std::u32string clipboardText();
    void copy(Editor& e);
    void cut(Editor& e);
    void paste(Editor& e);

    // misc
    void switchTheme(int id);      // an LF_EXTERNAL look opens the document in that program instead
    bool openInSuiteProgram(int lookId);
    static std::wstring amberProPath(bool unpack = false);   // empty without Amber Pro; unpack: from inside the exe
    void quit();
    // editing for another program (RetroWrite /wait file.txt, /clip; shell/external.cpp)
    struct ExternalEdit {
        bool on = false, clip = false, html = false, quote = true;
        bool saved = false, closing = false, send = false, lookGiven = false;
        std::wstring path;                  // the file edited (/clip: a temporary file)
        const Document* doc = nullptr;
        std::vector<std::u32string> tail;   // the quoted thread, kept as it was
        std::string htmlOut;                // the last save as HTML (/html)
        std::u32string to, subject, sender; // /to, /subject; who wrote the message answered
        std::wstring draft;                 // this message's draft in %APPDATA%\RetroWrite\Drafts
        int draftVersion = -1;
    } ext;
    bool extFinish(bool send = false);  // save and close (the looks' exit keys, Ctrl+Shift+Enter; send: Ctrl+Shift+S)
    void extGuard();               // put back a change to the quoted thread
    void extAfterSave(Editor& e);  // after every save: HTML, the saved flag
    Editor* extEditor();
    std::function<bool()> onQuit;  // set by a look that hosts others: true = it handled the quit
    std::function<bool(int)> onSwitch;  // the same for switchTheme (a hosted look opens another): true = handled
    void minimize();
    void beep();
    void redraw();
    void saveSettings();
    void toggleFullscreen();
    void setFont9(bool on);
    void setFixed80(bool on);
    void setZoom(int scale);       // 0 = automatic, 1..8 = whole-number zoom of the VGA font
    int zoom() const;              // the zoom in use now
    void openSettings();           // the global RetroWrite settings screen (Ctrl-Shift-O)
    void openFindInFiles();        // Ctrl-Shift-F
    void openLookPicker();         // Ctrl-Shift-L
    void openHelp();               // Ctrl-Shift-F1: RetroWrite help at the topic for this look (help.cpp)
    bool capsLock();
    std::wstring dateTime(bool date, bool time);

    // ---- 1.7: keystroke macros, glossary, timed backup, word count, live spelling (extras.cpp)
    void keyIn(const Key& k);        // every key and character for the look passes through these
    void charIn(char32_t c);         //   (macro recording); playback feeds the look the same way
    bool macroRecording() const;
    bool macroPlaying() const;
    void macroRecord(const std::u32string& name);   // start recording under a name ("A", "ALTX", "LETTER")
    bool macroStop();                               // stop and save (false: was not recording)
    bool macroPlay(const std::u32string& name, int times = 1);  // false: no such macro
    std::vector<std::u32string> macroNames();
    bool macroDelete(const std::u32string& name);
    bool glossaryExpand(Editor& e);                 // the word before the cursor -> its glossary entry
    bool glossaryInsert(Editor& e, const std::u32string& name);
    void glossaryDefine(const std::u32string& name, const Frag& text);
    bool glossaryDelete(const std::u32string& name);
    std::vector<std::u32string> glossaryNames();
    void tick();                                    // once a second (timed backup)
    struct WordStats {
        int words = 0, chars = 0, charsNoSpace = 0, paras = 0, lines = 0, pages = 0;
    };
    WordStats wordStats(Editor& e);                 // of the block if one is marked, else the document
    void openWordCount();                           // Ctrl-Shift-W: counts, and the document's word goal
    // misspellings in paragraph p (spell-as-you-type); nullptr when off, not checked yet or a code file
    const std::vector<SpellErr>* spellLive(const Document& d, int p);

    // ---- 1.7: compile and run (run.cpp)
    enum { RUN_COMPILE = 0, RUN_RUN, RUN_BUILDRUN };
    struct RunMsg {
        std::wstring file;           // absolute path ("" = no location)
        int line = 0, col = 0;       // 1-based (0 = unknown)
        int kind = 0;                // 0 info, 1 warning, 2 error
        std::u32string text;         // the output line
    };
    struct RunState {
        bool running = false;
        int exitCode = 0;
        std::wstring cmd;            // what is running / ran last
        std::vector<std::u32string> output;  // every line of output
        std::vector<RunMsg> msgs;    // output lines with a file location (errors, warnings)
        int cur = -1;                // message last jumped to
        unsigned long seq = 0;       // bumps whenever output arrives
    } run;
    bool runBuild(Editor& e, int what);     // starts the command for e's file; false (+ notice) if none
    void runStop();
    bool runGoto(int msg);                  // open the file of run.msgs[msg] at its line
    int runNext(int dir);                   // go to the next / previous message; returns its index or -1
    void runPump();                         // main thread: collect output from the reader thread
    void openRunOutput();                   // Ctrl-Shift-B overlay: commands, output, messages

    // ---- 1.7: mail merge (merge.cpp)
    void openMerge(Editor& e);              // Ctrl-Shift-M overlay: data file, fields, merge to ...

    // ---- 1.7: outline and page setup (outline.cpp)
    void openOutline(Editor& e);            // Ctrl-Shift-J overlay: headings tree, move / promote / number
    void openPageSetup(Editor& e);          // Ctrl-Shift-H overlay: header, footer, page numbers

    // ---- 1.7: document compare, revisions and comments (revise.cpp)
    void openRevisions(Editor& e);          // Ctrl-Shift-D overlay: compare, track, accept / reject
    void layoutFor(Editor& e);     // apply theme layout params to editor

    void* hwnd = nullptr;
};

extern App* gApp;

// overlays added by modules (merge, run, extras ...): drawn over the look, get keys first while
// active; key() also sees keys while inactive (its Ctrl-Shift hotkey). key returns 0 = not used,
// 1 = used, 2 = used and its WM_CHAR should still be delivered to ch().
struct OverlayHooks {
    bool (*active)();
    int (*key)(const Key& k);
    bool (*ch)(char32_t c);
    void (*draw)(Screen& s);
};
std::vector<OverlayHooks>& overlayRegistry();
struct OverlayReg {
    explicit OverlayReg(OverlayHooks h) { overlayRegistry().push_back(h); }
};

std::wstring formatDate(int style);  // 1..5

Theme* makeWPTheme(App& a);
Theme* makeTCTheme(App& a);
Theme* makeWSTheme(App& a);
Theme* makeWDTheme(App& a);
Theme* makeTheme(App& a, int id);
const char* themeName(int id);
const char* themeYear(int id);
Theme* makeWP51Theme(App& a);
Theme* makePCWTheme(App& a);
Theme* makeDWTheme(App& a);
Theme* makeMMTheme(App& a);
Theme* makeXYTheme(App& a);
Theme* makeBriefTheme(App& a);
Theme* makeQETheme(App& a);
Theme* makeVITheme(App& a);

// spelling (Windows spell checker); spell.cpp
bool spellAvailable();
std::vector<SpellErr> spellCheck(const std::u32string& text);
std::vector<std::u32string> spellSuggest(const std::u32string& word);
void spellIgnore(const std::u32string& word);
void spellAdd(const std::u32string& word);

// directory listing helper (platform)
struct DirEntry {
    std::wstring name;
    bool dir = false;
    unsigned long long size = 0;
    unsigned long long mtime = 0;  // FILETIME as 64-bit
};
std::vector<DirEntry> listDir(const std::wstring& dir, const std::wstring& pattern);
std::vector<std::wstring> listDrives();
std::u32string fmtFileTime(unsigned long long ft, bool wpStyle);
unsigned long long freeSpace(const std::wstring& dir);
bool deleteFileW(const std::wstring& p);
bool renameFileW(const std::wstring& a, const std::wstring& b);
bool copyFileW(const std::wstring& a, const std::wstring& b);
bool isDir(const std::wstring& p);
bool fileExists(const std::wstring& p);
