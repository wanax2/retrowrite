// looks.h - the registry of looks (one per period program) and the applications they belong to.
// A look is chosen by its stable numeric id (ThemeId in app.h, kept in RetroWrite.ini as Theme=)
// and also has a short key ("wp51") used on the command line (/wp51) and in Look= in the INI.
#pragma once
#include <string>
#include <vector>

class App;
class Theme;

// which screen a look draws on
enum LookFamily {
    LF_DOS = 0,  // the 80x25-and-up text screen with the VGA font (Theme::draw(Screen&))
    LF_OS2,      // the graphical OS/2 Presentation Manager canvas (Theme::paint(Canvas&))
    LF_EXTERNAL, // another program of the suite (Amber Pro): choosing it hands the document over
};

// the application a look is a front end for (the documents it edits)
enum AppKind {
    APP_WRITE = 0,  // word processors and text editors: Document / Editor
    APP_SHEET,      // spreadsheets: a Sheet (apps/sheet/core), not the word processor's documents
    APP_DB,         // databases: dBASE work areas (apps/db/core)
    APP_PIM,        // personal information managers: an Agenda file (apps/agenda/core)
    APP_FRAMES,     // integrated software with its own desktop: Framework (apps/frame/core)
    APP_FILES,      // file managers: the disks themselves (apps/nc)
    APP_MONEY,      // personal finance: a Quicken file (apps/quicken/core)
    APP_UTIL,       // disk utilities
    APP_DTP,        // desktop publishing
    APP_BBS,        // bulletin board systems: a board of its own (apps/bbs/core)
    APP_PAINT,      // painting: a bitmap of its own (apps/gem/core/gpaint)
    APP_COUNT
};

struct LookInfo {
    int id;                  // ThemeId (stable: saved in settings)
    const char* key;         // command line /key and INI Look=
    const char* aliases;     // more command-line names, '|' separated ("" if none)
    const char* name;        // "WordPerfect 5.1"
    const char* year;
    int app;                 // AppKind
    int family;              // LookFamily
    const char* group;       // heading in the look picker
    Theme* (*make)(App&);    // nullptr for LF_EXTERNAL
    const char* extArg = ""; // LF_EXTERNAL: what tells that program which look to show
};

const std::vector<LookInfo>& looks();       // in picker order
const LookInfo* lookById(int id);           // nullptr if unknown
const LookInfo* lookByKey(const std::wstring& key);  // key or alias, case-insensitive; with or without / -
int nextLookId(int id, int dir);            // Ctrl-Shift-T order (looks inside RetroWrite only)
const char* appName(int app);               // "Word processing", "Spreadsheet"
