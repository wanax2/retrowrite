// productivity.cpp - the OS/2 2.1 Productivity folder (1993): the applets IBM put in OS/2 2.x,
// opened from the folder's icon view on a Workplace Shell desktop (pmdesk.h). Each is a window
// that can be moved, sized, minimized and closed; several can be open at once.
//
//  Daily Planner, Monthly Planner, Calendar, Activities List and the Planner Archive share one
//  set of planner entries; the To-Do List has its archive; Alarms sound for alarms and for
//  planner entries marked with one; the Notepad keeps pages of notes and the Sticky Pad tears off
//  notes that stay on the desktop; the Database is a card file of up to eight fields; the
//  Spreadsheet is the spreadsheet app's worksheet (pmsheet.h) and PM Chart charts its data;
//  the Calculator has a paper tape; Seek and Scan Files searches the disks for files and text;
//  Pulse graphs the processor load; the Clipboard Viewer shows the clipboard; the Tune Editor
//  writes and plays tunes. System Editor and Enhanced Editor switch to those looks.
//
// The data (apps/prod/core) lives in %APPDATA%\RetroWrite\Productivity. With RetroWrite's
// document: the Notepad, Clipboard Viewer and Database send text to it, and Seek and Scan opens
// the files it finds in an editor look.
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <thread>
#include <mutex>
#include "app.h"
#include "canvas.h"
#include "gem.h"
#include "looks.h"
#include "os2cmd.h"
#include "winfs.h"
#include "pmdesk.h"
#include "pmsheet.h"
#include "pmui.h"
#include "prod.h"
#include "sheet.h"
#include "util.h"

std::unique_ptr<PmWin> makeOs2Game(const std::string& kind);  // games.cpp
#ifndef RW_FS
#define RW_FS(p) (p)  // the Linux build (linux/winlin.h) turns a Windows-style wide path into the real one
#endif

namespace {

using namespace prod;
using os2cmd::WinFs;
using os2cmd::winFs;
using os2cmd::ExtRun;
using os2cmd::startExternal;
using os2cmd::fromOem;

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

// ---------------------------------------------------------------- files and the clock
std::wstring prodDir() {
    static std::wstring dir;
    if (!dir.empty()) return dir;
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) dir = p;
    if (p) CoTaskMemFree(p);
    dir += L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\Productivity";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
std::wstring pathIn(const std::wstring& name) { return prodDir() + L"\\" + name; }
std::string readAll(const std::wstring& path) {
    std::ifstream f(RW_FS(path.c_str()), std::ios::binary);
    if (!f) return "";
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
bool writeAll(const std::wstring& path, const std::string& data) {
    std::wstring tmp = path + L".tmp";
    {
        std::ofstream f(RW_FS(tmp.c_str()), std::ios::binary);
        if (!f) return false;
        f << data;
        if (!f) return false;
    }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}
int today() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return ymd(t.wYear, t.wMonth, t.wDay);
}
int nowMinute() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return t.wHour * 60 + t.wMinute;
}
std::string clockText() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char b[32];
    snprintf(b, sizeof b, "%d:%02d:%02d %s", t.wHour % 12 == 0 ? 12 : t.wHour % 12, t.wMinute, t.wSecond, t.wHour < 12 ? "AM" : "PM");
    return b;
}

// ---------------------------------------------------------------- icons (16x16 pixel art, drawn 2x)
enum Icon {
    IC_FOLDER = 1, IC_DAILY, IC_MONTHLY, IC_CALENDAR, IC_TODO, IC_TODOARCH, IC_PLANARCH, IC_ACTIVITIES, IC_ALARMS,
    IC_DATABASE, IC_SHEET, IC_CHART, IC_NOTEPAD, IC_STICKY, IC_CALC, IC_SEEK, IC_PULSE, IC_CLIP, IC_TUNE,
    IC_SYSEDIT, IC_EPM, IC_DOC, IC_LOOKS,
    IC_OS2WIN, IC_DOSWIN, IC_DRIVE, IC_CLOCK, IC_PALETTE, IC_INFO, IC_SHREDDER, IC_BOOK, IC_FILE, IC_DIR, IC_OS2FULL, IC_DOSFULL,
    IC_CARDS, IC_REVERSI, IC_SCRAMBLE, IC_MAHJONGG, IC_CHESS,
};
const char* iconArt(int ic) {
    switch (ic) {
        case IC_FOLDER: return
            "................"
            "................"
            ".kkkkk.........."
            "kyyyyyk........."
            "kyyyyyykkkkkkkk."
            "kyyyyyyyyyyyyyyk"
            "koooooooooooooyk"
            "kyyyyyyyyyyyyyok"
            "kyyyyyyyyyyyyyok"
            "kyyyyyyyyyyyyyok"
            "kyyyyyyyyyyyyyok"
            "kyyyyyyyyyyyyyok"
            "kyyyyyyyyyyyyyok"
            "kooooooooooooook"
            ".kkkkkkkkkkkkkk."
            "................";
        case IC_DAILY: return
            "..kkkkkkkkkkkk.."
            "..kbbbbbbbbbbk.."
            "..kbwbbwbbwbbk.."
            "..kkkkkkkkkkkk.."
            "..kwwwwwwwwwwk.."
            "..kwkkkwwwwwwk.."
            "..kwwwwwwwwwwk.."
            "..kwkkkkkkkwwk.."
            "..kwwwwwwwwwwk.."
            "..kwkkkkwwwwwk.."
            "..kwwwwwwwwwwk.."
            "..kwkkkkkkwwwk.."
            "..kwwwwwwwwwwk.."
            "..kwwwwwwwwwwk.."
            "..kkkkkkkkkkkk.."
            "................";
        case IC_MONTHLY: return
            "kkkkkkkkkkkkkkk."
            "krrrrrrrrrrrrrk."
            "kkkkkkkkkkkkkkk."
            "kwkwkwkwkwkwkwk."
            "kkkkkkkkkkkkkkk."
            "kwkwkwkwkwkwkwk."
            "kkkkkkkkkkkkkkk."
            "kwkwkwkwkrkwkwk."
            "kkkkkkkkkkkkkkk."
            "kwkwkwkwkwkwkwk."
            "kkkkkkkkkkkkkkk."
            "kwkwkwkwkwkwkwk."
            "kkkkkkkkkkkkkkk."
            "................"
            "................"
            "................";
        case IC_CALENDAR: return
            "................"
            ".kkkkkkkkkkkkkk."
            ".kbbbbbbbbbbbbk."
            ".kbbbbbbbbbbbbk."
            ".kkkkkkkkkkkkkk."
            ".kwwwwwwwwwwwwk."
            ".kwwwkkkkkwwwwk."
            ".kwwwwwwkwwwwwk."
            ".kwwwwwkwwwwwwk."
            ".kwwwwkwwwwwwwk."
            ".kwwwwkwwwwwwwk."
            ".kwwwwkwwwwwwwk."
            ".kwwwwwwwwwwwwk."
            ".kkkkkkkkkkkkkk."
            "................"
            "................";
        case IC_TODO: case IC_TODOARCH: return
            "...kkkkkkkkkk..."
            "...kwwwwwwwwk..."
            "...kwnwkkkkwk..."
            "...knwwwwwwwk..."
            "...kwwwwwwwwk..."
            "...kwnwkkkkwk..."
            "...knwwwwwwwk..."
            "...kwwwwwwwwk..."
            "...kwwwkkkkwk..."
            "...kwwwwwwwwk..."
            "...kwwwkkkkwk..."
            "...kwwwwwwwwk..."
            "...kkkkkkkkkk..."
            "................"
            "................"
            "................";
        case IC_PLANARCH: return
            "................"
            "................"
            ".kkkkkkkkkkkkkk."
            ".koooooooooooook"
            ".kkkkkkkkkkkkkk."
            ".kooooooooooook."
            ".koooookkooooook"
            ".kooooowwooooook"
            ".koooookkooooook"
            ".kooooooooooook."
            ".kooooooooooook."
            ".kooooooooooook."
            ".kkkkkkkkkkkkkk."
            "................"
            "................"
            "................";
        case IC_ACTIVITIES: return
            ".kkkkkkkkkkkk..."
            ".kwwwwwwwwwwk..."
            ".kwrrwkkkkkwk..."
            ".kwwwwwwwwwwk..."
            ".kwbbwkkkkkwk..."
            ".kwwwwwwwwwwk..."
            ".kwrrwkkkkkwk..."
            ".kwwwwwwwwwwk..."
            ".kwnnwkkkkkwk..."
            ".kwwwwwwwwwwk..."
            ".kwbbwkkkkkwk..."
            ".kwwwwwwwwwwk..."
            ".kkkkkkkkkkkk..."
            "................"
            "................"
            "................";
        case IC_ALARMS: return
            "..kk........kk.."
            ".kyyk......kyyk."
            ".kyk.kkkkkk.kyk."
            "..kkkwwwwwwkkk.."
            "...kwwwwkwwwk..."
            "..kwwwwwkwwwwk.."
            "..kwwwwwkwwwwk.."
            "..kwwwwwkkkwwk.."
            "..kwwwwwwwwwwk.."
            "..kwwwwwwwwwwk.."
            "...kwwwwwwwwk..."
            "....kkkkkkkk...."
            "...kk......kk..."
            "................"
            "................"
            "................";
        case IC_DATABASE: return
            "................"
            "....kkkkkkkkkkk."
            "....kwwwwwwwwwk."
            "..kkkkkkkkkkkwk."
            "..kwwwwwwwwwkwk."
            "kkkkkkkkkkkwkwk."
            "kwwwwwwwwwkwkwk."
            "kwkkkkwwwwkwkk.."
            "kwwwwwwwwwkwk..."
            "kwkkkkkkwwkkk..."
            "kwwwwwwwwwk....."
            "kwkkkwwwwwk....."
            "kwwwwwwwwwk....."
            "kkkkkkkkkkk....."
            "................"
            "................";
        case IC_SHEET: return
            "kkkkkkkkkkkkkkk."
            "kgggkgggkgggkggk"
            "kkkkkkkkkkkkkkk."
            "kgkwwwkwwwkwwwk."
            "kkkkkkkkkkkkkkk."
            "kgkwwwkwwwkwwwk."
            "kkkkkkkkkkkkkkk."
            "kgkwwwkbbbkwwwk."
            "kkkkkkkkkkkkkkk."
            "kgkwwwkwwwkwwwk."
            "kkkkkkkkkkkkkkk."
            "................"
            "................"
            "................"
            "................"
            "................";
        case IC_CHART: return
            "k..............."
            "k..........rr..."
            "k..........rr..."
            "k......bb..rr..."
            "k......bb..rr..."
            "k..nn..bb..rr..."
            "k..nn..bb..rr..."
            "k..nn..bb..rr..."
            "k..nn..bb..rr..."
            "kkkkkkkkkkkkkkkk"
            "................"
            "................"
            "................"
            "................"
            "................"
            "................";
        case IC_NOTEPAD: return
            "..k.k.k.k.k.k..."
            ".kkkkkkkkkkkkk.."
            ".kyyyyyyyyyyyk.."
            ".kyyyyyyyyyyyk.."
            ".kcccccccccccck."
            ".kyyyyyyyyyyyk.."
            ".kcccccccccccck."
            ".kyyyyyyyyyyyk.."
            ".kcccccccccccck."
            ".kyyyyyyyyyyyk.."
            ".kcccccccccccck."
            ".kyyyyyyyyyyyk.."
            ".kkkkkkkkkkkkk.."
            "................"
            "................"
            "................";
        case IC_STICKY: return
            "................"
            "..kkkkkkkkkkk..."
            "..kyyyyyyyyyk..."
            "..kyyyyyyyyyk..."
            "..kyykkkkyyyk..."
            "..kyyyyyyyyyk..."
            "..kyykkkkkkyk..."
            "..kyyyyyyyyyk..."
            "..kyykkkyyykk..."
            "..kyyyyyyyykk..."
            "..kkkkkkkkkk...."
            "................"
            "................"
            "................"
            "................"
            "................";
        case IC_CARDS: return
            "................"
            "..kkkkkkkk......"
            "..kwwwwwwkkkkk.."
            "..kwrwwwwkwwwk.."
            "..kwwwwwwkwkwk.."
            "..kwwrrwwkwwwk.."
            "..kwrrrrwkwkwk.."
            "..kwrrrrwkkkwk.."
            "..kwwrrwwkwkwk.."
            "..kwwwwwwkwwwk.."
            "..kwwwwrwkwkwk.."
            "..kwwwwwwkwwwk.."
            "..kkkkkkkkkkkk.."
            "................"
            "................"
            "................";
        case IC_REVERSI: return
            "................"
            ".kkkkkkkkkkkkkk."
            ".knnnnnnknnnnnk."
            ".knnrrnnknbbnnk."
            ".knrrrrnkbbbbnk."
            ".knrrrrnkbbbbnk."
            ".knnrrnnknbbnnk."
            ".kkkkkkkkkkkkkk."
            ".knnbbnnknrrnnk."
            ".knbbbbnkrrrrnk."
            ".knbbbbnkrrrrnk."
            ".knnbbnnknrrnnk."
            ".knnnnnnknnnnnk."
            ".kkkkkkkkkkkkkk."
            "................"
            "................";
        case IC_SCRAMBLE: return
            "................"
            ".kkkkkkkkkkkkkk."
            ".kwwwkrrrkwwwkk."
            ".kwkwkrkrkwkwkk."
            ".kwwwkrrrkwwwkk."
            ".kkkkkkkkkkkkkk."
            ".krrrkwwwkrrrkk."
            ".krkrkwkwkrkrkk."
            ".krrrkwwwkrrrkk."
            ".kkkkkkkkkkkkkk."
            ".kwwwkrrrkGGGkk."
            ".kwkwkrkrkGGGkk."
            ".kwwwkrrrkGGGkk."
            ".kkkkkkkkkkkkkk."
            "................"
            "................";
        case IC_MAHJONGG: return
            "................"
            "...kkkkkkkk....."
            "...kyyyyyykoo..."
            "...kyrrrrykoo..."
            "...kyyrryykoo..."
            "...kyyrryykoo..."
            "...kyyyyyykoo..."
            "...kynnnnykoo..."
            "...kynyynykoo..."
            "...kynnnnykoo..."
            "...kyyyyyykoo..."
            "...kkkkkkkkoo..."
            "....ooooooooo..."
            "....ooooooooo..."
            "................"
            "................";
        case IC_CHESS: return
            "................"
            "......kkkk......"
            ".....kwwwwk....."
            ".....kwwwwk....."
            "......kwwk......"
            ".....kwwwwk....."
            "......kwwk......"
            "......kwwk......"
            ".....kwwwwk....."
            ".....kwwwwk....."
            "....kwwwwwwk...."
            "...kwwwwwwwwk..."
            "...kwwwwwwwwk..."
            "...kkkkkkkkkk..."
            "................"
            "................";
        case IC_CALC: return
            "..kkkkkkkkkkk..."
            "..kgggggggggk..."
            "..kgnnnnnnngk..."
            "..kgggggggggk..."
            "..kgwgwgwgrgk..."
            "..kgggggggggk..."
            "..kgwgwgwgwgk..."
            "..kgggggggggk..."
            "..kgwgwgwgwgk..."
            "..kgggggggggk..."
            "..kgwgwgwgwgk..."
            "..kgggggggggk..."
            "..kkkkkkkkkkk..."
            "................"
            "................"
            "................";
        case IC_SEEK: return
            "................"
            "....kkkk........"
            "...kwwwwk......."
            "..kwccwwwk......"
            "..kwcwwwwk......"
            "..kwwwwwwk......"
            "..kwwwwwwk......"
            "...kwwwwk......."
            "....kkkkkk......"
            ".........kk....."
            "..........kk...."
            "...........kk..."
            "............kk.."
            "................"
            "................"
            "................";
        case IC_PULSE: return
            "kkkkkkkkkkkkkkkk"
            "kGGGGGGGGGGGGGGk"
            "kGGGGGGGGGnGGGGk"
            "kGGGGGGGGnGnGGGk"
            "kGGnGGGGnGGGnGGk"
            "kGnGnGGnGGGGGnGk"
            "knGGGnnGGGGGGGnk"
            "kGGGGGGGGGGGGGGk"
            "kGGGGGGGGGGGGGGk"
            "kkkkkkkkkkkkkkkk"
            "................"
            "................"
            "................"
            "................"
            "................"
            "................";
        case IC_CLIP: return
            "......kkkk......"
            "...kkkgggkkk...."
            "...koookkoook..."
            "...kowwwwwwok..."
            "...kowkkkkwok..."
            "...kowwwwwwok..."
            "...kowkkkwwok..."
            "...kowwwwwwok..."
            "...kowkkkkwok..."
            "...kowwwwwwok..."
            "...kooooooook..."
            "...kkkkkkkkkk..."
            "................"
            "................"
            "................"
            "................";
        case IC_TUNE: return
            "................"
            "......kkkkkkkk.."
            "......kkkkkkkk.."
            "......k......k.."
            "......k......k.."
            "......k......k.."
            "......k......k.."
            "......k......k.."
            "...kkkk...kkkk.."
            "..kkkkk..kkkkk.."
            "..kkkk...kkkk..."
            "................"
            "................"
            "................"
            "................"
            "................";
        case IC_SYSEDIT: case IC_EPM: case IC_DOC: return
            "..kkkkkkkkk....."
            "..kwwwwwwwkk...."
            "..kwwwwwwwkwk..."
            "..kwkkkkwwkkkk.."
            "..kwwwwwwwwwwk.."
            "..kwkkkkkkkwwk.."
            "..kwwwwwwwwwwk.."
            "..kwkkkkkkwwwk.."
            "..kwwwwwwwwwwk.."
            "..kwkkkkkkkwwk.."
            "..kwwwwwwwwwwk.."
            "..kwkkkkwwwwwk.."
            "..kwwwwwwwwwwk.."
            "..kkkkkkkkkkkk.."
            "................"
            "................";
        case IC_OS2WIN: case IC_OS2FULL: return
            "kkkkkkkkkkkkkkkk"
            "kBBBBBBBBBBBBBBk"
            "kkkkkkkkkkkkkkkk"
            "kGGGGGGGGGGGGGGk"
            "kGwwGwwGGGGGGGGk"
            "kGwGwGwGGGGGGGGk"
            "kGwGwGGwGGGGGGGk"
            "kGwGwGwGGGGGGGGk"
            "kGwwGwwGGGGGGGGk"
            "kGGGGGGGGGGGGGGk"
            "kGwwwGGGGGGGGGGk"
            "kGGGGGGGGGGGGGGk"
            "kkkkkkkkkkkkkkkk"
            "................"
            "................"
            "................";
        case IC_DOSWIN: case IC_DOSFULL: return
            "kkkkkkkkkkkkkkkk"
            "kBBBBBBBBBBBBBBk"
            "kkkkkkkkkkkkkkkk"
            "kGGGGGGGGGGGGGGk"
            "kGwwGGwGGwwGGGGk"
            "kGwGwwGwwGGGGGGk"
            "kGwGwwGwGwGGGGGk"
            "kGwGwwGwGGwGGGGk"
            "kGwwGGwGwwGGGGGk"
            "kGGGGGGGGGGGGGGk"
            "kGwGwwwGGGGGGGGk"
            "kGGGGGGGGGGGGGGk"
            "kkkkkkkkkkkkkkkk"
            "................"
            "................"
            "................";
        case IC_DRIVE: return
            "................"
            "................"
            "................"
            "................"
            ".kkkkkkkkkkkkkk."
            "kggggggggggggggk"
            "kgwwwwwwwwwwwwgk"
            "kggggggggggggggk"
            "kggggggggggnnggk"
            "kggggggggggggggk"
            "kGGGGGGGGGGGGGGk"
            ".kkkkkkkkkkkkkk."
            "................"
            "................"
            "................"
            "................";
        case IC_CLOCK: return
            "....kkkkkkk....."
            "..kkwwwwwwwkk..."
            ".kwwwwwkwwwwwk.."
            ".kwwwwwkwwwwwk.."
            "kwwwwwwkwwwwwwk."
            "kwwwwwwkwwwwwwk."
            "kwkwwwwkwwwwkwk."
            "kwwwwwwkkkkwwwk."
            "kwwwwwwwwwwwwwk."
            "kwwwwwwwwwwwwwk."
            ".kwwwwwwwwwwwk.."
            ".kwwwwwkwwwwwk.."
            "..kkwwwwwwwkk..."
            "....kkkkkkk....."
            "................"
            "................";
        case IC_PALETTE: return
            "................"
            "....oooooooo...."
            "..oooooooooooo.."
            ".oorroobboooooo."
            ".oorroobbooooooo"
            "oooooooooooooo.."
            "oonnooyyooooo..."
            "oonnooyyoooo...."
            "ooooooooooo....."
            "oocccoooooo....."
            ".occcooooooo...."
            ".ooooooooooooo.."
            "..oooooooooooo.."
            "....oooooooo...."
            "................"
            "................";
        case IC_INFO: case IC_BOOK: return
            "................"
            "..kkkkkkkkkkk..."
            "..kbbbbbbbbbbk.."
            "..kbbbbwwbbbbk.."
            "..kbbbbbbbbbbk.."
            "..kbbbwwwbbbbk.."
            "..kbbbbwwbbbbk.."
            "..kbbbbwwbbbbk.."
            "..kbbbbwwbbbbk.."
            "..kbbbwwwwbbbk.."
            "..kbbbbbbbbbbk.."
            "..kwwwwwwwwwwk.."
            "..kkkkkkkkkkkk.."
            "................"
            "................"
            "................";
        case IC_SHREDDER: return
            "................"
            "...kkkkkkkkkk..."
            "...kwwwwwwwwk..."
            ".kkkkkkkkkkkkkk."
            ".kggggggggggggk."
            ".kgGGGGGGGGGGgk."
            ".kggggggggggggk."
            ".kkkkkkkkkkkkkk."
            "..kwkwkwkwkwk..."
            "..kwkwkwkwkwk..."
            "..kwkwkwkwkwk..."
            "...k.k.k.k.k...."
            "................"
            "................"
            "................"
            "................";
        case IC_FILE: return
            "..kkkkkkkk......"
            "..kwwwwwwkk....."
            "..kwwwwwwkwk...."
            "..kwwwwwwkkkk..."
            "..kwwwwwwwwwk..."
            "..kwwwwwwwwwk..."
            "..kwwwwwwwwwk..."
            "..kwwwwwwwwwk..."
            "..kwwwwwwwwwk..."
            "..kwwwwwwwwwk..."
            "..kkkkkkkkkkk..."
            "................"
            "................"
            "................"
            "................"
            "................";
        case IC_DIR: return
            "................"
            ".kkkk..........."
            "kyyyyk.........."
            "kyyyyykkkkkkkk.."
            "kyyyyyyyyyyyyyk."
            "kyyyyyyyyyyyyyk."
            "kyyyyyyyyyyyyyk."
            "kyyyyyyyyyyyyyk."
            "kyyyyyyyyyyyyyk."
            ".kkkkkkkkkkkkk.."
            "................"
            "................"
            "................"
            "................"
            "................"
            "................";
        case IC_LOOKS: return
            "................"
            ".kkkkkkkkkkkkkk."
            ".kbbbbbbbbbbbbk."
            ".kkkkkkkkkkkkkk."
            ".kwwwwwwwwwwwwk."
            ".kwbbbbwcccccwk."
            ".kwbbbbwcccccwk."
            ".kwbbbbwcccccwk."
            ".kwwwwwwwwwwwwk."
            ".kwyyyyyynnnnwk."
            ".kwyyyyyynnnnwk."
            ".kwwwwwwwwwwwwk."
            ".kkkkkkkkkkkkkk."
            "......kkkk......"
            "....kkkkkkkk...."
            "................";
    }
    return nullptr;
}
uint32_t artColor(char ch) {
    switch (ch) {
        case 'k': return 0x000000;
        case 'w': return 0xFFFFFF;
        case 'y': return 0xFFFF80;
        case 'o': return 0xC0A000;
        case 'g': return 0xCCCCCC;
        case 'G': return 0x404040;
        case 'b': return 0x0000C0;
        case 'B': return 0x000080;
        case 'r': return 0xE00000;
        case 'R': return 0x800000;
        case 'n': return 0x00A000;
        case 'c': return 0x00C0C0;
    }
    return 0;
}
void drawIcon(Canvas& c, int ic, int x, int y, int size) {
    const char* art = iconArt(ic);
    if (!art) {
        c.frame(x, y, size, size, PM_BLACK);
        return;
    }
    // overlays that tell the variants apart
    int px = std::max(1, size / 16);
    for (int j = 0; j < 16; ++j)
        for (int i = 0; i < 16; ++i) {
            char ch = art[j * 16 + i];
            if (ch == '.') continue;
            c.fill(x + i * size / 16, y + j * size / 16, px, px, artColor(ch));
        }
    auto badge = [&](const char32_t* t, uint32_t bg) {
        int bw = c.textWidth(t, PMF_SMALL) + c.S(4), bh = c.fontHeight(PMF_SMALL);
        c.fill(x + size - bw, y + size - bh, bw, bh, bg);
        c.text(x + size - bw + c.S(2), y + size - bh, t, PMF_SMALL, PM_WHITE);
    };
    if (ic == IC_TODOARCH || ic == IC_PLANARCH) badge(U"A", 0x806000);
    if (ic == IC_EPM) badge(U"E", 0x000080);
    if (ic == IC_SYSEDIT) badge(U"S", 0x008080);
    if (ic == IC_OS2FULL || ic == IC_DOSFULL) badge(U"F", 0x800000);
}

// ---------------------------------------------------------------- the shared data
struct Store {
    Planner planner;
    TodoList todo;
    Alarms alarms;
    Notepad notes;
    std::vector<Sticky> stickies;
    void load() {
        planner.load(readAll(pathIn(L"PLANNER.DAT")));
        todo.load(readAll(pathIn(L"TODO.DAT")));
        alarms.load(readAll(pathIn(L"ALARMS.DAT")));
        notes.load(readAll(pathIn(L"NOTEPAD.DAT")));
        stickies = loadStickies(readAll(pathIn(L"STICKY.DAT")));
    }
    void savePlanner() { writeAll(pathIn(L"PLANNER.DAT"), planner.save()); }
    void saveTodo() { writeAll(pathIn(L"TODO.DAT"), todo.save()); }
    void saveAlarms() { writeAll(pathIn(L"ALARMS.DAT"), alarms.save()); }
    void saveNotes() { writeAll(pathIn(L"NOTEPAD.DAT"), notes.save()); }
    void saveStickies() { writeAll(pathIn(L"STICKY.DAT"), prod::saveStickies(stickies)); }
};

// ---------------------------------------------------------------- dialog helpers
struct Field {
    std::u32string label, value;
};
PmCtl ctl(PmCtl::Kind k, int id, PmRect r, const std::u32string& t = U"") {
    PmCtl c;
    c.kind = k;
    c.id = id;
    c.r = r;
    c.text = t;
    return c;
}
// a form: labelled entry fields (ids 1..n), check boxes (ids 50..), one optional list (id 80),
// OK (100) and Cancel (101). ok() gets the values and returns an error message ("" = close).
struct FormSpec {
    std::u32string title;
    std::vector<Field> fields;
    std::vector<std::pair<std::u32string, bool>> checks;
    std::u32string listLabel;
    std::vector<std::u32string> listItems;
    int listSel = 0;
    int labelW = 110, entryW = 260;
    int focus = 0;  // the field that has the focus first
};
using FormOk = std::function<std::u32string(const std::vector<std::u32string>& vals, const std::vector<bool>& checks, int listSel)>;
std::unique_ptr<PmDialog> formDialog(const FormSpec& f, FormOk ok) {
    auto d = std::make_unique<PmDialog>();
    d->title = f.title;
    int y = 12, x2 = 14 + f.labelW;
    for (int i = 0; i < (int)f.fields.size(); ++i) {
        d->add(ctl(PmCtl::STATIC, 0, {14, y + 3, f.labelW - 6, 16}, f.fields[i].label));
        PmCtl e = ctl(PmCtl::ENTRY, i + 1, {x2, y, f.entryW, 22}, f.fields[i].value);
        e.cur = (int)e.text.size();
        d->add(e);
        y += 30;
    }
    for (int i = 0; i < (int)f.checks.size(); ++i) {
        PmCtl c = ctl(PmCtl::CHECK, 50 + i, {x2, y, f.entryW, 20}, f.checks[i].first);
        c.checked = f.checks[i].second;
        d->add(c);
        y += 26;
    }
    if (!f.listItems.empty()) {
        d->add(ctl(PmCtl::STATIC, 0, {14, y + 3, f.labelW - 6, 16}, f.listLabel));
        int lh = std::min(7, (int)f.listItems.size()) * 17 + 4;
        PmCtl l = ctl(PmCtl::LIST, 80, {x2, y, f.entryW, lh});
        l.items = f.listItems;
        l.sel = std::clamp(f.listSel, 0, (int)f.listItems.size() - 1);
        d->add(l);
        y += lh + 8;
    }
    d->add(ctl(PmCtl::STATIC, 99, {14, y, f.labelW + f.entryW, 16}));  // error line
    y += 22;
    PmCtl okb = ctl(PmCtl::BUTTON, 100, {14, y, 80, 26}, U"OK");
    okb.isDefault = true;
    d->add(okb);
    PmCtl ca = ctl(PmCtl::BUTTON, 101, {104, y, 80, 26}, U"Cancel");
    ca.isCancel = true;
    d->add(ca);
    d->w = x2 + f.entryW + 16;
    d->h = y + 38;
    int nf = (int)f.fields.size(), nc = (int)f.checks.size();
    bool hasList = !f.listItems.empty();
    d->onCommand = [ok, nf, nc, hasList](PmDialog& dd, int id) {
        if (id == 101) {
            dd.done = true;
            return;
        }
        if (id != 100 && id != 80) return;
        if (id == 80) return;  // Enter in the list: wait for OK
        std::vector<std::u32string> vals;
        std::vector<bool> checks;
        for (int i = 1; i <= nf; ++i) vals.push_back(dd.byId(i)->text);
        for (int i = 0; i < nc; ++i) checks.push_back(dd.byId(50 + i)->checked);
        int ls = hasList ? dd.byId(80)->sel : 0;
        std::u32string err = ok(vals, checks, ls);
        if (err.empty()) dd.done = true;
        else dd.byId(99)->text = err;
    };
    d->focusFirst();
    if (f.focus > 0 && f.focus < nf)
        for (int i = 0; i < (int)d->ctls.size(); ++i)
            if (d->ctls[i].id == f.focus + 1 && d->ctls[i].kind == PmCtl::ENTRY) d->focusOn(i);
    return d;
}
// a triangle pointing left (dir -1) or right (1), for the buttons that turn days and pages
void arrow(Canvas& c, PmRect r, int dir, uint32_t col = PM_BLACK) {
    int n = std::max(3, std::min(r.w, r.h) / 3), cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    for (int i = 0; i < n; ++i) {
        int x = dir < 0 ? cx - n / 2 + i : cx + n / 2 - i;
        c.fill(x, cy - i, 1, 2 * i + 1, col);
    }
}
// a list to choose from: pick(index) on Enter / double-click / OK
std::unique_ptr<PmDialog> listDialog(const std::u32string& title, const std::u32string& prompt, const std::vector<std::u32string>& items,
                                     int sel, std::function<void(int)> pick, int width = 320) {
    auto d = std::make_unique<PmDialog>();
    d->title = title;
    d->w = width;
    d->add(ctl(PmCtl::STATIC, 0, {12, 10, width - 24, 16}, prompt));
    PmCtl l = ctl(PmCtl::LIST, 1, {12, 30, width - 24, 172});
    l.items = items;
    l.sel = std::clamp(sel, 0, std::max(0, (int)items.size() - 1));
    d->add(l);
    PmCtl okb = ctl(PmCtl::BUTTON, 2, {12, 214, 80, 26}, U"OK");
    okb.isDefault = true;
    d->add(okb);
    PmCtl ca = ctl(PmCtl::BUTTON, 3, {102, 214, 80, 26}, U"Cancel");
    ca.isCancel = true;
    d->add(ca);
    d->h = 252;
    bool empty = items.empty();
    d->onCommand = [pick, empty](PmDialog& dd, int id) {
        dd.done = true;
        if (id == 3 || empty) return;
        if (pick) pick(dd.byId(1)->sel);
    };
    d->focusFirst();
    return d;
}
std::unique_ptr<PmDialog> msgBox(const std::u32string& title, const std::u32string& text) {
    return pmMessageBox(title, text, {U"OK"}, nullptr);
}
std::unique_ptr<PmDialog> askBox(const std::u32string& title, const std::u32string& text, std::function<void()> yes) {
    return pmMessageBox(title, text, {U"~Yes", U"~No"}, [yes](int b) {
        if (b == 0 && yes) yes();
    });
}
// files in the Productivity folder with an extension: pick an existing name or type a new one
std::unique_ptr<PmDialog> fileNameDialog(const std::u32string& title, const std::wstring& ext, const std::u32string& cur,
                                         std::function<void(const std::wstring& path)> done) {
    auto d = std::make_unique<PmDialog>();
    d->title = title;
    d->w = 340;
    d->add(ctl(PmCtl::STATIC, 0, {12, 10, 316, 16}, U"File name (in the Productivity folder):"));
    PmCtl e = ctl(PmCtl::ENTRY, 1, {12, 30, 316, 22}, cur);
    e.cur = (int)cur.size();
    d->add(e);
    PmCtl l = ctl(PmCtl::LIST, 2, {12, 62, 316, 140});
    for (const DirEntry& de : listDir(prodDir(), L"*" + ext))
        if (!de.dir) l.items.push_back(fromW(de.name));
    std::sort(l.items.begin(), l.items.end());
    d->add(l);
    PmCtl okb = ctl(PmCtl::BUTTON, 3, {12, 214, 80, 26}, U"OK");
    okb.isDefault = true;
    d->add(okb);
    PmCtl ca = ctl(PmCtl::BUTTON, 4, {102, 214, 80, 26}, U"Cancel");
    ca.isCancel = true;
    d->add(ca);
    d->h = 252;
    d->onChange = [](PmDialog& dd, int id) {
        if (id == 2 && !dd.byId(2)->items.empty()) {
            dd.byId(1)->text = dd.byId(2)->items[dd.byId(2)->sel];
            dd.byId(1)->cur = (int)dd.byId(1)->text.size();
        }
    };
    d->onCommand = [ext, done](PmDialog& dd, int id) {
        if (id == 4) {
            dd.done = true;
            return;
        }
        std::u32string n = dd.byId(1)->text;
        while (!n.empty() && n.back() == U' ') n.pop_back();
        if (n.empty()) return;
        std::wstring w = toW(n);
        for (wchar_t& ch : w)
            if (ch == L'\\' || ch == L'/' || ch == L':' || ch == L'*' || ch == L'?' || ch == L'"' || ch == L'<' || ch == L'>' || ch == L'|') ch = L'_';
        if (w.size() < ext.size() || _wcsicmp(w.c_str() + w.size() - ext.size(), ext.c_str()) != 0) w += ext;
        dd.done = true;
        done(pathIn(w));
    };
    d->focusFirst();
    return d;
}
std::u32string baseName(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return fromW(s == std::wstring::npos ? p : p.substr(s + 1));
}

}  // namespace

namespace {

// ================================================================ what the applets share
struct Ctx {
    App& A;
    Store& st;
    PmDesk& desk;
    std::function<void(const std::string& kind, int arg)> open;   // open (or bring up) an applet
    std::function<void()> plannerChanged;                         // planner windows refresh
};

struct Applet : PmWin {
    Ctx& X;
    explicit Applet(Ctx& x) : X(x) {}
    std::unique_ptr<PmDialog>& D() { return dlg; }
    void tell(const std::u32string& t, const std::u32string& s) { dlg = msgBox(t, s); }
    // text into RetroWrite's document at its cursor
    void toDocument(const std::u32string& text) {
        Editor& e = X.A.ed();
        e.insertText(text);
        e.newline();
        X.A.notice = U"Copied into the RetroWrite document.";
    }
};

// ---------------------------------------------------------------- a list with columns
struct ListView {
    std::vector<std::pair<std::u32string, int>> cols;  // heading, width at scale 1 (the last takes the rest)
    int n = 0, sel = 0, top = 0;
    bool header = true;
    std::function<std::u32string(int row, int col)> cell;
    std::function<uint32_t(int row)> color;
    std::function<bool(int row)> strike;
    PmRect box;
    int rh = 16, rows = 1;
    PmScroll vs;

    void draw(Canvas& c, PmRect r, bool focus) {
        box = r;
        int sb = c.S(16);
        rh = c.fontHeight(PMF_SYSTEM) + c.S(3);
        int hh = header ? rh + c.S(2) : 0;
        PmRect body{r.x, r.y + hh, r.w - sb, r.h - hh};
        rows = std::max(1, body.h / rh);
        sel = n ? std::clamp(sel, 0, n - 1) : 0;
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        top = std::clamp(top, 0, std::max(0, n - rows));
        c.fill(r.x, r.y, r.w, r.h, PM_WHITE);
        std::vector<int> xs;
        int x = r.x + c.S(4);
        for (size_t i = 0; i < cols.size(); ++i) {
            xs.push_back(x);
            x += c.S(cols[i].second);
        }
        if (header) {
            c.fill(r.x, r.y, r.w - sb, hh, PM_PALEGRAY);
            c.fill(r.x, r.y + hh - 1, r.w - sb, 1, PM_GRAY);
            for (size_t i = 0; i < cols.size(); ++i) {
                c.text(xs[i], r.y + c.S(1), cols[i].first, PMF_SYSTEM, PM_BLACK);
                if (i) c.fill(xs[i] - c.S(4), r.y, 1, hh, PM_GRAY);
            }
        }
        c.clip(body.x, body.y, body.w, body.h);
        for (int j = 0; j < rows + 1 && top + j < n; ++j) {
            int row = top + j, y = body.y + j * rh;
            bool s = row == sel;
            if (s) c.fill(body.x, y, body.w, rh, focus ? PM_SELECTION : PM_PALEGRAY);
            uint32_t col = s && focus ? PM_SELECTIONTEXT : color ? color(row) : PM_BLACK;
            for (size_t i = 0; i < cols.size(); ++i) {
                int w = i + 1 < cols.size() ? c.S(cols[i].second) - c.S(6) : body.x + body.w - xs[i];
                std::u32string t = cell ? cell(row, (int)i) : U"";
                int adv = c.text(xs[i], y + c.S(1), t, PMF_SYSTEM, col, std::max(1, w));
                if (strike && strike(row) && !t.empty()) c.fill(xs[i], y + rh / 2, std::min(adv, w), 1, col);
            }
        }
        c.unclip();
        vs.vertical = true;
        vs.r = {r.x + r.w - sb, r.y, sb, r.h};
        vs.range = std::max(1, n);
        vs.page = rows;
        vs.pos = top;
        pmDrawScroll(c, vs);
    }
    bool key(const Key& k) {
        if (k.alt || k.ctrl) return false;
        int old = sel;
        switch (k.vk) {
            case VK_UP: sel = std::max(0, sel - 1); break;
            case VK_DOWN: sel = std::min(std::max(0, n - 1), sel + 1); break;
            case VK_PRIOR: sel = std::max(0, sel - std::max(1, rows - 1)); break;
            case VK_NEXT: sel = std::min(std::max(0, n - 1), sel + std::max(1, rows - 1)); break;
            case VK_HOME: sel = 0; break;
            case VK_END: sel = std::max(0, n - 1); break;
            default: return false;
        }
        (void)old;
        return true;
    }
    // 1: a row was clicked, 2: double-clicked; 0: elsewhere
    int mouse(Canvas* c, int x, int y, MouseEv ev) {
        if (vs.r.in(x, y)) {
            if (ev == ME_DOWN && c) {
                int h = pmScrollHit(*c, vs, x, y);
                if (h == -2) top = std::max(0, top - 1);
                else if (h == 2) top = std::min(std::max(0, n - rows), top + 1);
                else if (h == -1) top = std::max(0, top - rows);
                else if (h == 1) top = std::min(std::max(0, n - rows), top + rows);
                sel = std::clamp(sel, top, std::max(top, std::min(n - 1, top + rows - 1)));
            }
            return 0;
        }
        int hh = header ? rh + 2 : 0;
        if (!box.in(x, y) || y < box.y + hh) return 0;
        int row = top + (y - box.y - hh) / std::max(1, rh);
        if (row >= n) return 0;
        sel = row;
        return ev == ME_DBL ? 2 : 1;
    }
    void wheel(int lines) {
        top = std::clamp(top + lines, 0, std::max(0, n - rows));
        sel = std::clamp(sel, top, std::max(top, std::min(n - 1, top + rows - 1)));
    }
};

// a gray bar of buttons along the top of a window (OS/2 2.1 applets had push buttons in their client)
struct ButtonBar {
    struct B { std::u32string label; int cmd; PmRect r; };
    std::vector<B> b;
    int height(Canvas& c) const { return c.fontHeight(PMF_SYSTEM) + c.S(14); }
    void draw(Canvas& c, PmRect r) {
        c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
        c.fill(r.x, r.y + r.h - 1, r.w, 1, PM_GRAY);
        int x = r.x + c.S(6);
        for (B& k : b) {
            int w = c.textWidth(k.label, PMF_SYSTEM) + c.S(18);
            k.r = {x, r.y + c.S(4), w, r.h - c.S(8)};
            c.fill(k.r.x, k.r.y, k.r.w, k.r.h, PM_BUTTON);
            c.bevel(k.r.x, k.r.y, k.r.w, k.r.h, true, 2);
            c.textCentered(k.r.x, k.r.y + (k.r.h - c.fontHeight(PMF_SYSTEM)) / 2, k.r.w, k.label, PMF_SYSTEM, PM_BLACK);
            x += w + c.S(6);
        }
    }
    int hit(int x, int y) const {
        for (const B& k : b)
            if (k.r.in(x, y)) return k.cmd;
        return 0;
    }
};

// ================================================================ the folder
struct FolderItem {
    std::u32string label;
    int icon;
    std::string kind;
};
const std::vector<FolderItem>& folderItems() {
    static const std::vector<FolderItem> v = {
        {U"Activities List", IC_ACTIVITIES, "activities"}, {U"Alarms", IC_ALARMS, "alarms"},
        {U"Calculator", IC_CALC, "calc"}, {U"Calendar", IC_CALENDAR, "calendar"},
        {U"Clipboard Viewer", IC_CLIP, "clip"}, {U"Daily Planner", IC_DAILY, "daily"},
        {U"Database", IC_DATABASE, "database"}, {U"Enhanced Editor", IC_EPM, "epm"},
        {U"Monthly Planner", IC_MONTHLY, "monthly"}, {U"Notepad", IC_NOTEPAD, "notepad"},
        {U"Planner Archive", IC_PLANARCH, "planarch"}, {U"PM Chart", IC_CHART, "chart"},
        {U"Pulse", IC_PULSE, "pulse"}, {U"Seek and Scan Files", IC_SEEK, "seek"},
        {U"Spreadsheet", IC_SHEET, "sheet"}, {U"Sticky Pad", IC_STICKY, "sticky"},
        {U"System Editor", IC_SYSEDIT, "sysedit"}, {U"To-Do List", IC_TODO, "todo"},
        {U"To-Do List Archive", IC_TODOARCH, "todoarch"}, {U"Tune Editor", IC_TUNE, "tune"},
    };
    return v;
}

struct FolderWin : Applet {
    int sel = 0, top = 0, perRow = 1, rowsShown = 1;
    std::vector<PmRect> cells;
    PmScroll vs;
    std::vector<FolderItem> items;
    explicit FolderWin(Ctx& x) : Applet(x), items(folderItems()) {
        title = U"Productivity - Icon View";
        kind = "folder";
        icon = IC_FOLDER;
        hasMenu = false;
        r = {120, 16, 600, 390};
    }
    FolderWin(Ctx& x, const std::string& k, const std::u32string& t, std::vector<FolderItem> v, PmRect at) : Applet(x), items(std::move(v)) {
        title = t + U" - Icon View";
        kind = k;
        icon = IC_FOLDER;
        hasMenu = false;
        r = at;
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        const auto& v = items;
        int sb = c.S(16);
        int cw = c.S(130), ch = c.S(32) + c.fontHeight(PMF_SYSTEM) * 2 + c.S(12);
        perRow = std::max(1, (cl.w - sb - c.S(8)) / cw);
        rowsShown = std::max(1, (cl.h - c.S(8)) / ch);
        int nrows = ((int)v.size() + perRow - 1) / perRow;
        int sr = sel / perRow;
        if (sr < top) top = sr;
        if (sr >= top + rowsShown) top = sr - rowsShown + 1;
        top = std::clamp(top, 0, std::max(0, nrows - rowsShown));
        cells.assign(v.size(), PmRect{0, 0, 0, 0});
        c.clip(cl.x, cl.y, cl.w - sb, cl.h);
        for (int i = 0; i < (int)v.size(); ++i) {
            int row = i / perRow - top, col = i % perRow;
            if (row < 0 || row > rowsShown) continue;
            int x = cl.x + c.S(8) + col * cw, y = cl.y + c.S(8) + row * ch;
            cells[i] = {x, y, cw, ch};
            drawIcon(c, v[i].icon, x + (cw - c.S(32)) / 2, y, c.S(32));
            // the label, on up to two lines
            std::u32string t = v[i].label, l1 = t, l2;
            if (c.textWidth(t, PMF_SYSTEM) > cw - c.S(6)) {
                size_t sp = t.rfind(U' ');
                while (sp != std::u32string::npos && sp > 0 && c.textWidth(t.substr(0, sp), PMF_SYSTEM) > cw - c.S(6)) sp = t.rfind(U' ', sp - 1);
                if (sp != std::u32string::npos && sp > 0) {
                    l1 = t.substr(0, sp);
                    l2 = t.substr(sp + 1);
                }
            }
            int ly = y + c.S(35), fh = c.fontHeight(PMF_SYSTEM);
            bool s = i == sel;
            for (int k = 0; k < 2; ++k) {
                const std::u32string& L = k ? l2 : l1;
                if (L.empty()) continue;
                int tw = c.textWidth(L, PMF_SYSTEM);
                int lx = x + (cw - tw) / 2;
                if (s) c.fill(lx - c.S(2), ly + k * fh, tw + c.S(4), fh, active ? PM_SELECTION : PM_PALEGRAY);
                c.text(lx, ly + k * fh, L, PMF_SYSTEM, s && active ? PM_WHITE : PM_BLACK);
            }
        }
        c.unclip();
        vs.vertical = true;
        vs.r = {cl.x + cl.w - sb, cl.y, sb, cl.h};
        vs.range = std::max(1, nrows);
        vs.page = rowsShown;
        vs.pos = top;
        pmDrawScroll(c, vs);
    }
    void openSel() {
        const auto& v = items;
        if (sel >= 0 && sel < (int)v.size()) X.open(v[sel].kind, 0);
    }
    bool key(const Key& k) override {
        int n = (int)items.size();
        switch (k.vk) {
            case VK_LEFT: sel = std::max(0, sel - 1); return true;
            case VK_RIGHT: sel = std::min(n - 1, sel + 1); return true;
            case VK_UP: if (sel >= perRow) sel -= perRow; return true;
            case VK_DOWN: if (sel + perRow < n) sel += perRow; return true;
            case VK_HOME: sel = 0; return true;
            case VK_END: sel = n - 1; return true;
            case VK_RETURN: openSel(); return true;
        }
        return false;
    }
    bool ch(char32_t c) override {
        const auto& v = items;
        char32_t u = c >= U'a' && c <= U'z' ? c - 32 : c;
        for (int q = 1; q <= (int)v.size(); ++q) {
            int i = (sel + q) % (int)v.size();
            if (v[i].label[0] == u) {
                sel = i;
                return true;
            }
        }
        return false;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (vs.r.in(x, y)) {
            if (ev == ME_DOWN) top = y < vs.r.y + vs.r.h / 2 ? std::max(0, top - 1) : top + 1;
            return;
        }
        if (ev != ME_DOWN && ev != ME_DBL) return;
        for (int i = 0; i < (int)cells.size(); ++i)
            if (cells[i].w && cells[i].in(x, y)) {
                sel = i;
                if (ev == ME_DBL) openSel();
                return;
            }
    }
    void wheel(int n) override { top = std::max(0, top + n); }
};

// ================================================================ Calculator
struct CalcWin : Applet {
    Calc calc;
    struct Btn { const char32_t* label; char key; PmRect r; };
    std::vector<Btn> btns;
    int tapeTop = -1;  // -1: follow the end
    PmRect tapeBox;
    explicit CalcWin(Ctx& x) : Applet(x) {
        title = U"Calculator";
        kind = "calc";
        icon = IC_CALC;
        r = {-1, -1, 470, 340};
        minW = 400;
        minH = 300;
        btns = {{U"MC", 'Z'}, {U"MR", 'R'}, {U"M-", 'm'}, {U"M+", 'M'}, {U"C", 'C'},
                {U"7", '7'}, {U"8", '8'}, {U"9", '9'}, {U"÷", '/'}, {U"CE", 'E'},
                {U"4", '4'}, {U"5", '5'}, {U"6", '6'}, {U"×", '*'}, {U"Sqrt", 'S'},
                {U"1", '1'}, {U"2", '2'}, {U"3", '3'}, {U"-", '-'}, {U"%", '%'},
                {U"0", '0'}, {U".", '.'}, {U"+/-", 'N'}, {U"+", '+'}, {U"=", '='}};
        mb.menus = {{U"~Edit", {{U"~Copy", 1, U"Ctrl+Ins"}, {U"~Paste", 2, U"Shift+Ins"}}},
                    {U"~Tape", {{U"~Clear tape", 3}, {U"Copy tape to ~document", 4}, {U"~Total", 5, U"T"}}},
                    {U"~Help", {{U"~Keys", 6, U"F1"}}}};
    }
    uint32_t clientColor() const override { return PM_PALEGRAY; }
    void paint(Canvas& c, PmRect cl, bool active) override {
        int pad = c.S(10);
        int keysW = std::min(cl.w * 6 / 10, c.S(300));
        // the display
        PmRect disp{cl.x + pad, cl.y + pad, keysW - pad, c.S(40)};
        c.fill(disp.x, disp.y, disp.w, disp.h, 0xC8D8C0);
        c.bevel(disp.x - 1, disp.y - 1, disp.w + 2, disp.h + 2, false, 2);
        int big = c.createFont(L"Courier New", 18, true, false, false);
        std::u32string t = U8(calc.display());
        c.text(disp.x + disp.w - c.textWidth(t, big) - c.S(8), disp.y + (disp.h - c.fontHeight(big)) / 2, t, big, PM_BLACK);
        if (calc.memory()) c.text(disp.x + c.S(5), disp.y + c.S(3), U"M", PMF_SMALL, PM_BLACK);
        // the keys
        int gy = disp.y + disp.h + pad, gw = keysW - pad, gh = cl.y + cl.h - pad - gy;
        int bw = gw / 5, bh = std::max(c.S(18), gh / 5);
        for (int i = 0; i < (int)btns.size(); ++i) {
            Btn& b = btns[i];
            b.r = {disp.x + (i % 5) * bw, gy + (i / 5) * bh, bw - c.S(5), bh - c.S(5)};
            uint32_t face = (b.key >= '0' && b.key <= '9') || b.key == '.' ? 0xE8E8E8 : b.key == 'C' || b.key == 'E' ? 0xE0B0B0 : PM_BUTTON;
            c.fill(b.r.x, b.r.y, b.r.w, b.r.h, face);
            c.bevel(b.r.x, b.r.y, b.r.w, b.r.h, true, 2);
            c.textCentered(b.r.x, b.r.y + (b.r.h - c.fontHeight(PMF_SYSTEM_BOLD)) / 2, b.r.w, b.label, PMF_SYSTEM_BOLD, PM_BLACK);
        }
        // the paper tape
        tapeBox = {cl.x + keysW + pad, cl.y + pad, cl.w - keysW - 2 * pad, cl.h - 2 * pad};
        c.fill(tapeBox.x, tapeBox.y, tapeBox.w, tapeBox.h, 0xFFFFF0);
        c.bevel(tapeBox.x - 1, tapeBox.y - 1, tapeBox.w + 2, tapeBox.h + 2, false, 1);
        int lh = c.fontHeight(PMF_MONO);
        int rows = std::max(1, tapeBox.h / lh);
        int n = (int)calc.tape.size();
        int t0 = tapeTop < 0 ? std::max(0, n - rows) : std::clamp(tapeTop, 0, std::max(0, n - rows));
        c.clip(tapeBox.x, tapeBox.y, tapeBox.w, tapeBox.h);
        for (int i = 0; i < rows && t0 + i < n; ++i) {
            std::u32string ln = U8(calc.tape[t0 + i]);
            int tw = c.textWidth(ln, PMF_MONO);
            c.text(tapeBox.x + tapeBox.w - tw - c.S(6), tapeBox.y + i * lh, ln, PMF_MONO, ln.back() == U'*' || ln.back() == U'T' ? 0xC00000 : PM_BLACK);
        }
        c.unclip();
        (void)active;
    }
    void press(char k) {
        calc.key(k);
        tapeTop = -1;
    }
    void command(int id) override {
        switch (id) {
            case 1: {
                std::u32string t = U8(calc.display());
                if (!t.empty() && t.back() == U'.') t.pop_back();
                Editor& e = X.A.ed();
                (void)e;
                if (OpenClipboard((HWND)X.A.hwnd)) {
                    EmptyClipboard();
                    std::wstring w = toW(t);
                    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
                    if (h) {
                        memcpy(GlobalLock(h), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
                        GlobalUnlock(h);
                        SetClipboardData(CF_UNICODETEXT, h);
                    }
                    CloseClipboard();
                }
                break;
            }
            case 2: {
                std::u32string t = X.A.clipboardText();
                for (char32_t ch : t)
                    if ((ch >= U'0' && ch <= U'9') || ch == U'.') press((char)ch);
                break;
            }
            case 3: calc.tape.clear(); break;
            case 4: {
                std::u32string all;
                for (auto& l : calc.tape) all += U8(l) + U"\n";
                if (!all.empty()) all.pop_back();
                toDocument(all);
                break;
            }
            case 5: press('T'); break;
            case 6:
                tell(U"Calculator Keys", U"0-9 . + - * / and Enter (=) as on a desk calculator.\n"
                                         U"Esc  clear (C)      Delete  clear entry (CE)\n"
                                         U"Backspace  the last digit    N  change the sign\n"
                                         U"%  percent    S  square root    T  total on the tape\n"
                                         U"M  M+    Shift+M  M-    R  memory recall    Z  memory clear");
                break;
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl && k.vk == VK_INSERT) {
            command(1);
            return true;
        }
        if (k.shift && k.vk == VK_INSERT) {
            command(2);
            return true;
        }
        if (k.ctrl || k.alt) return false;
        switch (k.vk) {
            case VK_RETURN: press('='); return true;
            case VK_ESCAPE: press('C'); return true;
            case VK_DELETE: press('E'); return true;
            case VK_BACK: press('B'); return true;
            case VK_F1: command(6); return true;
            case VK_MULTIPLY: press('*'); return true;
            case VK_ADD: press('+'); return true;
            case VK_SUBTRACT: press('-'); return true;
            case VK_DIVIDE: press('/'); return true;
        }
        return false;
    }
    bool ch(char32_t c) override {
        if (c >= U'0' && c <= U'9') press((char)c);
        else if (c == U'.' || c == U',') press('.');
        else if (c == U'+' || c == U'-' || c == U'*' || c == U'/' || c == U'%' || c == U'=') press((char)c);
        else if (c == U'x' || c == U'X') press('*');
        else if (c == U'n' || c == U'N') press('N');
        else if (c == U's' || c == U'S') press('S');
        else if (c == U't' || c == U'T') press('T');
        else if (c == U'm') press('M');
        else if (c == U'M') press('m');
        else if (c == U'r' || c == U'R') press('R');
        else if (c == U'z' || c == U'Z') press('Z');
        else if (c == U'c' || c == U'C') press('C');
        else return false;
        return true;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        for (Btn& b : btns)
            if (b.r.in(x, y)) {
                press(b.key);
                return;
            }
    }
    void wheel(int n) override {
        int rows = 20;
        if (tapeTop < 0) tapeTop = std::max(0, (int)calc.tape.size() - rows);
        tapeTop = std::max(0, tapeTop + n);
    }
};

// ================================================================ Notepad
struct NotepadWin : Applet {
    int page = 0;
    PmEdit ed;
    PmRect prevR, nextR;
    explicit NotepadWin(Ctx& x) : Applet(x) {
        title = U"Notepad";
        kind = "notepad";
        icon = IC_NOTEPAD;
        r = {-1, -1, 420, 360};
        ed.ruled = true;
        ed.bg = 0xFFFFC0;
        ed.font = PMF_MONO;
        ed.clipGet = [this] { return X.A.clipboardText(); };
        ed.clipSet = [](const std::u32string& t) { setClip(t); };
        mb.menus = {{U"~Page", {{U"~New page", 1, U"Ctrl+N"}, {U"~Delete page", 2}, {U"", 0, U"", true},
                                {U"~Previous page", 3, U"Ctrl+PgUp"}, {U"Ne~xt page", 4, U"Ctrl+PgDn"}, {U"~Go to page...", 5},
                                {U"", 0, U"", true}, {U"Copy page to ~document", 6}, {U"", 0, U"", true}, {U"E~xit", 7, U"F3"}}},
                    {U"~Edit", {{U"Cu~t", 10, U"Shift+Del"}, {U"~Copy", 11, U"Ctrl+Ins"}, {U"~Paste", 12, U"Shift+Ins"},
                                {U"", 0, U"", true}, {U"Select ~all", 13, U"Ctrl+/"}, {U"~Find...", 14, U"Ctrl+F"}}},
                    {U"~Help", {{U"~About Notepad", 20}}}};
        load();
    }
    static void setClip(const std::u32string& t) {
        if (!OpenClipboard(nullptr)) return;
        EmptyClipboard();
        std::wstring w = toW(t);
        std::wstring crlf;
        for (wchar_t ch : w) {
            if (ch == L'\n') crlf += L'\r';
            crlf += ch;
        }
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (crlf.size() + 1) * sizeof(wchar_t));
        if (h) {
            memcpy(GlobalLock(h), crlf.c_str(), (crlf.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(h);
            SetClipboardData(CF_UNICODETEXT, h);
        }
        CloseClipboard();
    }
    void load() {
        auto& p = X.st.notes.pages;
        page = std::clamp(page, 0, (int)p.size() - 1);
        ed.setText(U8(p[page]));
    }
    void store() {
        X.st.notes.pages[page] = S8(ed.text());
        if (ed.changed) X.st.saveNotes();
        ed.changed = false;
    }
    void go(int p) {
        store();
        page = std::clamp(p, 0, (int)X.st.notes.pages.size() - 1);
        load();
    }
    std::u32string frameTitle() const override {
        return U"Notepad - Page " + U8(std::to_string(page + 1)) + U" of " + U8(std::to_string(X.st.notes.pages.size()));
    }
    uint32_t clientColor() const override { return 0xFFFFC0; }
    void paint(Canvas& c, PmRect cl, bool active) override {
        int fh = c.fontHeight(PMF_SYSTEM) + c.S(8);
        PmRect body{cl.x, cl.y, cl.w, cl.h - fh};
        ed.draw(c, body, active && !dlg);
        // the bottom edge: page number and the turned-up corners to flip pages
        PmRect bar{cl.x, cl.y + cl.h - fh, cl.w, fh};
        c.fill(bar.x, bar.y, bar.w, bar.h, 0xE8E0A0);
        c.fill(bar.x, bar.y, bar.w, 1, PM_GRAY);
        std::u32string pg = U"Page " + U8(std::to_string(page + 1)) + U" of " + U8(std::to_string(X.st.notes.pages.size()));
        c.textCentered(bar.x, bar.y + c.S(4), bar.w, pg, PMF_SYSTEM, PM_BLACK);
        int cw = c.S(26);
        prevR = {bar.x + c.S(4), bar.y + c.S(2), cw, fh - c.S(4)};
        nextR = {bar.x + bar.w - cw - c.S(4), bar.y + c.S(2), cw, fh - c.S(4)};
        for (int i = 0; i < 2; ++i) {
            PmRect q = i ? nextR : prevR;
            c.fill(q.x, q.y, q.w, q.h, PM_BUTTON);
            c.bevel(q.x, q.y, q.w, q.h, true, 1);
            arrow(c, q, i ? 1 : -1);
        }
    }
    void command(int id) override {
        auto& p = X.st.notes.pages;
        switch (id) {
            case 1:
                store();
                p.insert(p.begin() + page + 1, "");
                X.st.saveNotes();
                go(page + 1);
                break;
            case 2:
                dlg = askBox(U"Notepad", U"Delete page " + U8(std::to_string(page + 1)) + U"?", [this] {
                    auto& pp = X.st.notes.pages;
                    pp.erase(pp.begin() + page);
                    if (pp.empty()) pp.push_back("");
                    X.st.saveNotes();
                    page = std::min(page, (int)pp.size() - 1);
                    load();
                });
                break;
            case 3: go(page - 1); break;
            case 4:
                if (page + 1 >= (int)p.size() && !ed.text().empty()) {  // past the last page: a new one
                    store();
                    p.push_back("");
                    X.st.saveNotes();
                }
                go(page + 1);
                break;
            case 5: {
                FormSpec f;
                f.title = U"Go to Page";
                f.fields = {{U"Page number:", U8(std::to_string(page + 1))}};
                f.entryW = 80;
                dlg = formDialog(f, [this](const std::vector<std::u32string>& v, const std::vector<bool>&, int) -> std::u32string {
                    int n = atoi(S8(v[0]).c_str());
                    if (n < 1 || n > (int)X.st.notes.pages.size()) return U"There is no such page.";
                    go(n - 1);
                    return U"";
                });
                break;
            }
            case 6: toDocument(ed.text()); break;
            case 7: wantClose = true; break;
            case 10: ed.cut(); break;
            case 11: ed.copy(); break;
            case 12: ed.paste(); break;
            case 13: ed.selectAll(); break;
            case 14: {
                FormSpec f;
                f.title = U"Find";
                f.fields = {{U"Find:", lastFind}};
                dlg = formDialog(f, [this](const std::vector<std::u32string>& v, const std::vector<bool>&, int) -> std::u32string {
                    lastFind = v[0];
                    if (!findNext()) return U"\"" + v[0] + U"\" was not found.";
                    return U"";
                });
                break;
            }
            case 20:
                tell(U"Notepad", U"Pages of notes, saved as you go.\nCtrl+PgDn / Ctrl+PgUp turn the pages; the arrows\nat the bottom corners do the same.");
                break;
        }
    }
    std::u32string lastFind;
    bool findNext() {
        store();
        std::string t = lower(S8(lastFind));
        if (t.empty()) return false;
        auto& p = X.st.notes.pages;
        int n = (int)p.size();
        for (int k = 0; k < n; ++k) {
            int pg = (page + k) % n;
            std::string low = lower(p[pg]);
            size_t at = low.find(t);
            if (at == std::string::npos) continue;
            go(pg);
            // to the line and column of the match
            std::u32string pre = U8(p[pg].substr(0, at));
            int line = 0, col = 0;
            for (char32_t ch : pre) {
                if (ch == U'\n') {
                    ++line;
                    col = 0;
                } else ++col;
            }
            ed.cl = line;
            ed.cc = col;
            ed.al = line;
            ed.ac = col;
            ed.cc = col + (int)lastFind.size();
            return true;
        }
        return false;
    }
    bool key(const Key& k) override {
        if (k.ctrl && k.vk == VK_NEXT) {
            command(4);
            return true;
        }
        if (k.ctrl && k.vk == VK_PRIOR) {
            command(3);
            return true;
        }
        if (k.ctrl && k.vk == 'N') {
            command(1);
            return true;
        }
        if (k.ctrl && k.vk == 'F') {
            command(14);
            return true;
        }
        if (k.vk == VK_F3) return false;
        bool used = ed.key(k);
        if (ed.changed) store();
        return used;
    }
    bool ch(char32_t c) override {
        bool u = ed.ch(c);
        if (ed.changed) store();
        return u;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev == ME_DOWN && prevR.in(x, y)) {
            command(3);
            return;
        }
        if (ev == ME_DOWN && nextR.in(x, y)) {
            command(4);
            return;
        }
        ed.mouse(x, y, ev);
    }
    void wheel(int n) override { ed.wheel(n); }
    void closed() override { store(); }
};

// ================================================================ Sticky Pad notes
struct StickyWin : Applet {
    int idx;  // into X.st.stickies
    PmEdit ed;
    explicit StickyWin(Ctx& x, int i) : Applet(x), idx(i) {
        kind = "note";
        icon = IC_STICKY;
        const Sticky& s = X.st.stickies[i];
        r = {s.x, s.y, s.w, s.h};
        minW = 120;
        minH = 90;
        ed.font = PMF_SYSTEM;
        ed.bg = s.color;
        ed.setText(U8(s.text));
        ed.clipGet = [this] { return X.A.clipboardText(); };
        ed.clipSet = [](const std::u32string& t) { NotepadWin::setClip(t); };
        mb.menus = {{U"~Note", {{U"~Yellow", 1}, {U"~Pink", 2}, {U"~Green", 3}, {U"~Blue", 4}, {U"", 0, U"", true},
                                {U"Copy to ~document", 6}, {U"~Throw away", 5}}}};
    }
    std::u32string frameTitle() const override {
        std::u32string t = ed.L.empty() ? U"" : ed.L[0];
        if (t.size() > 24) t = t.substr(0, 24) + U"...";
        return t.empty() ? U"Sticky Pad note" : t;
    }
    uint32_t clientColor() const override { return ed.bg; }
    void sync() {
        if (idx < 0 || idx >= (int)X.st.stickies.size()) return;
        Sticky& s = X.st.stickies[idx];
        s.text = S8(ed.text());
        s.x = r.x;
        s.y = r.y;
        s.w = r.w;
        s.h = r.h;
        s.color = ed.bg;
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        ed.draw(c, cl, active && !dlg);
        Sticky& s = X.st.stickies[idx];
        if (s.x != r.x || s.y != r.y || s.w != r.w || s.h != r.h) {  // moved or sized
            sync();
            X.st.saveStickies();
        }
    }
    void command(int id) override {
        static const uint32_t cols[] = {0xFFFF80, 0xFFC0D0, 0xC0FFC0, 0xC0E0FF};
        if (id >= 1 && id <= 4) {
            ed.bg = cols[id - 1];
            sync();
            X.st.saveStickies();
        } else if (id == 6) toDocument(ed.text());
        else if (id == 5) {
            dlg = askBox(U"Sticky Pad", U"Throw this note away?", [this] {
                thrown = true;
                wantClose = true;
            });
        }
    }
    bool thrown = false;
    bool key(const Key& k) override {
        if (k.vk == VK_F3) return false;
        bool u = ed.key(k);
        if (ed.changed) {
            sync();
            X.st.saveStickies();
            ed.changed = false;
        }
        return u;
    }
    bool ch(char32_t c) override {
        bool u = ed.ch(c);
        if (ed.changed) {
            sync();
            X.st.saveStickies();
            ed.changed = false;
        }
        return u;
    }
    void mouse(int x, int y, MouseEv ev) override { ed.mouse(x, y, ev); }
    void closed() override {
        if (thrown) {
            auto& v = X.st.stickies;
            if (idx >= 0 && idx < (int)v.size()) v.erase(v.begin() + idx);
            // the other notes' indexes move down
            for (auto& w : X.desk.wins)
                if (w->kind == "note") {
                    StickyWin* sw = static_cast<StickyWin*>(w.get());
                    if (sw->idx > idx) --sw->idx;
                }
        } else sync();
        X.st.saveStickies();
    }
};

// ================================================================ Clipboard Viewer
struct ClipWin : Applet {
    PmEdit ed;
    DWORD seq = 0;
    explicit ClipWin(Ctx& x) : Applet(x) {
        title = U"Clipboard Viewer";
        kind = "clip";
        icon = IC_CLIP;
        r = {-1, -1, 420, 260};
        ed.readOnly = true;
        ed.font = PMF_MONO;
        ed.clipSet = [](const std::u32string& t) { NotepadWin::setClip(t); };
        mb.menus = {{U"~Edit", {{U"~Copy selection", 1, U"Ctrl+Ins"}, {U"~Paste into document", 2}, {U"C~lear clipboard", 3}}},
                    {U"~Display", {{U"~Refresh", 4, U"F5"}}}};
    }
    void tick() override {
        DWORD s = GetClipboardSequenceNumber();
        if (s != seq) {
            seq = s;
            ed.setText(X.A.clipboardText());
        }
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        if (ed.text().empty()) {
            c.textCentered(cl.x, cl.y + cl.h / 2 - c.S(8), cl.w, U"The clipboard is empty, or holds no text.", PMF_SYSTEM, PM_GRAY);
            return;
        }
        ed.draw(c, cl, active);
    }
    void command(int id) override {
        if (id == 1) ed.copy();
        else if (id == 2) {
            std::u32string t = ed.text();
            if (!t.empty()) toDocument(t);
        } else if (id == 3) {
            if (OpenClipboard(nullptr)) {
                EmptyClipboard();
                CloseClipboard();
            }
        } else if (id == 4) seq = 0;
    }
    bool key(const Key& k) override {
        if (k.vk == VK_F5) {
            seq = 0;
            return true;
        }
        if (k.vk == VK_F3) return false;
        return ed.key(k);
    }
    void mouse(int x, int y, MouseEv ev) override { ed.mouse(x, y, ev); }
    void wheel(int n) override { ed.wheel(n); }
};

}  // namespace

namespace {

// ================================================================ the planners
void drawSymbol(Canvas& c, int sym, int x, int y, int h) {
    if (sym <= SYM_NONE || sym >= SYM_COUNT) return;
    static const char32_t* g[] = {U"", U"T", U"M", U"L", U">", U"B", U"H"};
    static const uint32_t col[] = {0, 0x0060C0, 0x008000, 0xC08000, 0x606060, 0xC000C0, 0xC00000};
    int s = h - c.S(2);
    c.fill(x, y + c.S(1), s, s, col[sym]);
    c.textCentered(x, y + c.S(1) + (s - c.fontHeight(PMF_SMALL)) / 2, s, g[sym], PMF_SMALL, PM_WHITE);
}
std::vector<std::u32string> symbolItems() {
    std::vector<std::u32string> v;
    for (int i = 0; i < SYM_COUNT; ++i) v.push_back(U8(symbolName(i)));
    return v;
}
// the add / change form for a planner entry; done(entry) when OK
std::unique_ptr<PmDialog> entryDialog(const std::u32string& title, const PlanEntry& e0, std::function<std::u32string(const PlanEntry&)> done) {
    FormSpec f;
    f.title = title;
    f.fields = {{U"Date:", U8(dateText(e0.date))}, {U"Start time:", U8(timeText(e0.start))},
                {U"End time:", U8(timeText(e0.end))}, {U"Description:", U8(e0.text)}};
    f.checks = {{U"Sound an ~alarm at the start time", e0.alarm}, {U"~Completed", e0.done}};
    f.listLabel = U"Symbol:";
    f.listItems = symbolItems();
    f.listSel = e0.symbol;
    f.entryW = 300;
    f.focus = e0.text.empty() ? 1 : 3;
    PlanEntry base = e0;
    return formDialog(f, [base, done](const std::vector<std::u32string>& v, const std::vector<bool>& ck, int ls) -> std::u32string {
        PlanEntry e = base;
        int y, m, d;
        split(base.date ? base.date : today(), y, m, d);
        if (!parseDate(S8(v[0]), y, e.date)) return U"Type the date as mm-dd-yy.";
        if (!parseTime(S8(v[1]), e.start)) return U"The start time is not a time (9:30a, 14:00).";
        if (!parseTime(S8(v[2]), e.end)) return U"The end time is not a time.";
        if (e.end >= 0 && e.start < 0) return U"An entry with an end time needs a start time.";
        if (e.end >= 0 && e.end <= e.start) return U"The end time must be after the start time.";
        e.text = S8(v[3]);
        if (e.text.empty()) return U"Type a description.";
        e.alarm = ck[0] && e.start >= 0;
        e.done = ck[1];
        e.symbol = ls;
        return done(e);
    });
}

struct DailyWin : Applet {
    int date;
    ListView lv;
    PmRect prevR, nextR, todayR;
    std::vector<int> idx;
    Canvas* cv = nullptr;
    DailyWin(Ctx& x, int d) : Applet(x), date(d ? d : today()) {
        title = U"Daily Planner";
        kind = "daily";
        icon = IC_DAILY;
        r = {-1, -1, 520, 360};
        lv.cols = {{U"Start", 62}, {U"End", 62}, {U"", 46}, {U"Description", 200}};
        lv.cell = [this](int row, int col) -> std::u32string {
            const PlanEntry& e = X.st.planner.items[idx[row]];
            switch (col) {
                case 0: return U8(timeText(e.start));
                case 1: return U8(timeText(e.end));
                case 2: return U"";
                default: return U8(e.text);
            }
        };
        lv.strike = [this](int row) { return X.st.planner.items[idx[row]].done; };
        lv.color = [this](int row) {
            const PlanEntry& e = X.st.planner.items[idx[row]];
            return e.done ? PM_GRAY : e.start < 0 ? 0x000080 : PM_BLACK;
        };
        mb.menus = {{U"~Entry", {{U"~Add...", 1, U"Ins"}, {U"~Change...", 2, U"Enter"}, {U"~Delete", 3, U"Del"},
                                 {U"~Mark completed", 4, U"Space"}, {U"C~opy to date...", 5}, {U"", 0, U"", true},
                                 {U"Copy day to ~document", 6}, {U"", 0, U"", true}, {U"E~xit", 7, U"F3"}}},
                    {U"~View", {{U"~Previous day", 10, U"Left"}, {U"~Next day", 11, U"Right"}, {U"~Today", 12, U"T"},
                                {U"~Go to date...", 13, U"Ctrl+G"}, {U"", 0, U"", true}, {U"~Monthly Planner", 14},
                                {U"~Calendar", 15}, {U"Activities ~List", 16}}},
                    {U"~Archive", {{U"~Archive entries before today", 20}, {U"Open the Planner ~Archive", 21}}},
                    {U"~Help", {{U"~Keys", 30, U"F1"}}}};
    }
    std::u32string frameTitle() const override { return U"Daily Planner - " + U8(dateText(date)); }
    void paint(Canvas& c, PmRect cl, bool active) override {
        cv = &c;
        idx = X.st.planner.on(date);
        lv.n = (int)idx.size();
        int hh = c.fontHeight(PMF_SYSTEM_BOLD) + c.S(14);
        PmRect head{cl.x, cl.y, cl.w, hh};
        c.fill(head.x, head.y, head.w, head.h, 0x000080);
        std::u32string t = U8(longDate(date));
        c.textCentered(head.x, head.y + (hh - c.fontHeight(PMF_SYSTEM_BOLD)) / 2, head.w, t, PMF_SYSTEM_BOLD, PM_WHITE);
        int bw = c.S(28), bh = hh - c.S(6);
        prevR = {head.x + c.S(4), head.y + c.S(3), bw, bh};
        nextR = {head.x + head.w - bw - c.S(4), head.y + c.S(3), bw, bh};
        todayR = {nextR.x - c.S(60), head.y + c.S(3), c.S(54), bh};
        for (PmRect q : {prevR, nextR, todayR}) {
            c.fill(q.x, q.y, q.w, q.h, PM_BUTTON);
            c.bevel(q.x, q.y, q.w, q.h, true, 1);
        }
        int ty = prevR.y + (bh - c.fontHeight(PMF_SYSTEM)) / 2;
        arrow(c, prevR, -1);
        arrow(c, nextR, 1);
        c.textCentered(todayR.x, ty, todayR.w, U"Today", PMF_SYSTEM, PM_BLACK);
        PmRect body{cl.x, cl.y + hh, cl.w, cl.h - hh};
        lv.draw(c, body, active);
        // symbols in their column
        int rows = std::min(lv.rows + 1, lv.n - lv.top);
        int hdr = lv.rh + c.S(2);
        int sx = body.x + c.S(4 + 62 + 62);
        c.clip(body.x, body.y + hdr, body.w, body.h - hdr);
        for (int j = 0; j < rows; ++j) {
            const PlanEntry& e = X.st.planner.items[idx[lv.top + j]];
            int y = body.y + hdr + j * lv.rh;
            if (e.alarm) {  // a little bell
                bool s = lv.top + j == lv.sel && active;
                uint32_t col = s ? PM_WHITE : 0xA06000;
                int bx = sx + c.S(2), by = y + c.S(3), bh = lv.rh - c.S(7);
                for (int q = 0; q < bh; ++q) {
                    int half = c.S(2) + q * c.S(4) / std::max(1, bh);
                    c.fill(bx + c.S(7) - half, by + q, 2 * half, 1, col);
                }
                c.fill(bx + c.S(6), by + bh, c.S(3), c.S(2), col);
            }
            drawSymbol(c, e.symbol, sx + c.S(22), y, lv.rh);
        }
        c.unclip();
        if (!lv.n)
            c.textCentered(body.x, body.y + body.h / 2 - c.S(10), body.w - c.S(16), U"No entries. Press Ins to add one.", PMF_SYSTEM, PM_GRAY);
    }
    int cur() const { return lv.n && lv.sel < (int)idx.size() ? idx[lv.sel] : -1; }
    void setDate(int d) {
        date = d;
        lv.sel = lv.top = 0;
    }
    void add() {
        PlanEntry e;
        e.date = date;
        dlg = entryDialog(U"Add an Entry", e, [this](const PlanEntry& n) -> std::u32string {
            X.st.planner.add(n);
            X.st.savePlanner();
            if (n.date != date) setDate(n.date);
            idx = X.st.planner.on(date);
            for (int i = 0; i < (int)idx.size(); ++i)
                if (X.st.planner.items[idx[i]].text == n.text && X.st.planner.items[idx[i]].start == n.start) lv.sel = i;
            if (X.st.planner.overlaps(n, -1) && X.st.planner.on(n.date).size() > 1) {
                // tell, after the form closes
                X.A.notice = U"The new entry overlaps another one on that day.";
            }
            return U"";
        });
    }
    void change() {
        int i = cur();
        if (i < 0) return;
        PlanEntry old = X.st.planner.items[i];
        dlg = entryDialog(U"Change an Entry", old, [this, old](const PlanEntry& n) -> std::u32string {
            // the entry may have moved in the sorted list: find it again
            auto& it = X.st.planner.items;
            for (int k = 0; k < (int)it.size(); ++k)
                if (it[k].date == old.date && it[k].start == old.start && it[k].text == old.text) {
                    X.st.planner.remove(k);
                    break;
                }
            X.st.planner.add(n);
            X.st.savePlanner();
            if (n.date != date) setDate(n.date);
            return U"";
        });
    }
    void command(int id) override {
        int i = cur();
        switch (id) {
            case 1: add(); break;
            case 2: change(); break;
            case 3:
                if (i >= 0)
                    dlg = askBox(U"Daily Planner", U"Delete \"" + U8(X.st.planner.items[i].text) + U"\"?", [this, i] {
                        X.st.planner.remove(i);
                        X.st.savePlanner();
                    });
                break;
            case 4:
                if (i >= 0) {
                    X.st.planner.items[i].done = !X.st.planner.items[i].done;
                    X.st.savePlanner();
                }
                break;
            case 5:
                if (i >= 0) {
                    FormSpec f;
                    f.title = U"Copy to Date";
                    f.fields = {{U"Copy to:", U8(dateText(addDays(date, 7)))}};
                    f.entryW = 120;
                    dlg = formDialog(f, [this, i](const std::vector<std::u32string>& v, const std::vector<bool>&, int) -> std::u32string {
                        int d;
                        int y, m, dd;
                        split(date, y, m, dd);
                        if (!parseDate(S8(v[0]), y, d)) return U"Type the date as mm-dd-yy.";
                        PlanEntry e = X.st.planner.items[i];
                        e.date = d;
                        e.done = false;
                        X.st.planner.add(e);
                        X.st.savePlanner();
                        return U"";
                    });
                }
                break;
            case 6: {
                std::u32string t = U8(longDate(date));
                for (int k : X.st.planner.on(date)) {
                    const PlanEntry& e = X.st.planner.items[k];
                    std::string tm = e.start < 0 ? "" : timeText(e.start) + (e.end >= 0 ? "-" + timeText(e.end) : "");
                    t += U"\n" + U8(tm) + (tm.empty() ? U"" : U"  ") + U8(e.text) + (e.done ? U" (done)" : U"");
                }
                toDocument(t);
                break;
            }
            case 7: wantClose = true; break;
            case 10: setDate(addDays(date, -1)); break;
            case 11: setDate(addDays(date, 1)); break;
            case 12: setDate(today()); break;
            case 13: {
                FormSpec f;
                f.title = U"Go to Date";
                f.fields = {{U"Date:", U8(dateText(date))}};
                f.entryW = 120;
                dlg = formDialog(f, [this](const std::vector<std::u32string>& v, const std::vector<bool>&, int) -> std::u32string {
                    int d, y, m, dd;
                    split(date, y, m, dd);
                    if (!parseDate(S8(v[0]), y, d)) return U"Type the date as mm-dd-yy.";
                    setDate(d);
                    return U"";
                });
                break;
            }
            case 14: X.open("monthly", date); break;
            case 15: X.open("calendar", date); break;
            case 16: X.open("activities", 0); break;
            case 20: {
                int n = 0;
                for (const PlanEntry& e : X.st.planner.items) n += e.date < today();
                if (!n) {
                    tell(U"Daily Planner", U"There are no entries before today to archive.");
                    break;
                }
                dlg = askBox(U"Archive", U"Move the " + U8(std::to_string(n)) + U" entries before today to the Planner Archive?", [this] {
                    X.st.planner.archiveBefore(today());
                    X.st.savePlanner();
                });
                break;
            }
            case 21: X.open("planarch", 0); break;
            case 30:
                tell(U"Daily Planner Keys", U"Left / Right  previous / next day      T  today\n"
                                            U"Ins  add an entry      Enter  change it      Del  delete it\n"
                                            U"Space  mark it completed (or not)\n"
                                            U"Ctrl+G  go to a date      F3  close");
                break;
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl && k.vk == 'G') {
            command(13);
            return true;
        }
        if (k.ctrl || k.alt) return false;
        switch (k.vk) {
            case VK_INSERT: command(1); return true;
            case VK_RETURN: command(2); return true;
            case VK_DELETE: command(3); return true;
            case VK_SPACE: command(4); return true;
            case VK_LEFT: command(10); return true;
            case VK_RIGHT: command(11); return true;
            case VK_F1: command(30); return true;
        }
        return lv.key(k);
    }
    bool ch(char32_t c) override {
        if (c == U't' || c == U'T') {
            command(12);
            return true;
        }
        if (c == U'+') command(11);
        else if (c == U'-') command(10);
        else return false;
        return true;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev == ME_DOWN || ev == ME_DBL) {
            if (prevR.in(x, y)) return command(10);
            if (nextR.in(x, y)) return command(11);
            if (todayR.in(x, y)) return command(12);
        }
        int h = lv.mouse(cv, x, y, ev);
        if (h == 2) command(2);
        else if (!h && ev == ME_DBL && y > prevR.y + prevR.h) command(1);
    }
    void wheel(int n) override { lv.wheel(n); }
};

// a month grid: the Monthly Planner
struct MonthlyWin : Applet {
    int sel;
    std::vector<std::pair<PmRect, int>> cells;
    PmRect prevR, nextR;
    MonthlyWin(Ctx& x, int d) : Applet(x), sel(d ? d : today()) {
        title = U"Monthly Planner";
        kind = "monthly";
        icon = IC_MONTHLY;
        r = {-1, -1, 600, 430};
        mb.menus = {{U"~View", {{U"~Previous month", 1, U"PgUp"}, {U"~Next month", 2, U"PgDn"}, {U"~Today", 3, U"T"},
                                {U"", 0, U"", true}, {U"~Daily Planner", 4, U"Enter"}, {U"~Calendar", 5}, {U"", 0, U"", true}, {U"E~xit", 6, U"F3"}}},
                    {U"~Entry", {{U"~Add...", 7, U"Ins"}}}};
    }
    std::u32string frameTitle() const override {
        int y, m, d;
        split(sel, y, m, d);
        return U"Monthly Planner - " + U8(monthName(m)) + U" " + U8(std::to_string(y));
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        int y, m, d;
        split(sel, y, m, d);
        int hh = c.fontHeight(PMF_SYSTEM_BOLD) + c.S(12);
        c.fill(cl.x, cl.y, cl.w, hh, 0x800000);
        std::u32string t = U8(monthName(m)) + U" " + U8(std::to_string(y));
        c.textCentered(cl.x, cl.y + (hh - c.fontHeight(PMF_SYSTEM_BOLD)) / 2, cl.w, t, PMF_SYSTEM_BOLD, PM_WHITE);
        int bw = c.S(28);
        prevR = {cl.x + c.S(4), cl.y + c.S(3), bw, hh - c.S(6)};
        nextR = {cl.x + cl.w - bw - c.S(4), cl.y + c.S(3), bw, hh - c.S(6)};
        for (PmRect q : {prevR, nextR}) {
            c.fill(q.x, q.y, q.w, q.h, PM_BUTTON);
            c.bevel(q.x, q.y, q.w, q.h, true, 1);
        }
        arrow(c, prevR, -1);
        arrow(c, nextR, 1);
        // weekday names
        int dh = c.fontHeight(PMF_SMALL) + c.S(4);
        int gy = cl.y + hh, cw = cl.w / 7;
        c.fill(cl.x, gy, cl.w, dh, PM_PALEGRAY);
        for (int i = 0; i < 7; ++i) c.textCentered(cl.x + i * cw, gy + c.S(2), cw, U8(std::string(dayName(i)).substr(0, 3)), PMF_SMALL, PM_BLACK);
        gy += dh;
        int first = ymd(y, m, 1), lead = weekday(first), days = daysInMonth(y, m);
        int weeks = (lead + days + 6) / 7;
        int ch = (cl.y + cl.h - gy) / std::max(1, weeks);
        cells.clear();
        int td = today(), lh = c.fontHeight(PMF_SMALL);
        for (int i = 0; i < weeks * 7; ++i) {
            int dd = i - lead + 1;
            PmRect q{cl.x + (i % 7) * cw, gy + (i / 7) * ch, cw, ch};
            c.frame(q.x, q.y, q.w + 1, q.h + 1, PM_GRAY);
            if (dd < 1 || dd > days) {
                c.fill(q.x + 1, q.y + 1, q.w - 1, q.h - 1, 0xE8E8E8);
                continue;
            }
            int date = ymd(y, m, dd);
            cells.push_back({q, date});
            bool isSel = date == sel;
            if (isSel) c.fill(q.x + 1, q.y + 1, q.w - 1, q.h - 1, active ? 0xC0D0FF : 0xE0E0E0);
            std::u32string num = U8(std::to_string(dd));
            c.text(q.x + c.S(3), q.y + c.S(2), num, date == td ? PMF_SYSTEM_BOLD : PMF_SYSTEM, date == td ? 0xC00000 : PM_BLACK);
            c.clip(q.x + 1, q.y + 1, q.w - 2, q.h - 2);
            int ly = q.y + c.fontHeight(PMF_SYSTEM) + c.S(3);
            for (int k : X.st.planner.on(date)) {
                if (ly + lh > q.y + q.h) break;
                const PlanEntry& e = X.st.planner.items[k];
                std::u32string s = (e.start >= 0 ? U8(timeText(e.start)) + U" " : U"") + U8(e.text);
                c.text(q.x + c.S(3), ly, s, PMF_SMALL, e.done ? PM_GRAY : 0x000080, q.w - c.S(5));
                ly += lh;
            }
            c.unclip();
        }
    }
    void command(int id) override {
        switch (id) {
            case 1: sel = addMonths(sel, -1); break;
            case 2: sel = addMonths(sel, 1); break;
            case 3: sel = today(); break;
            case 4: X.open("daily", sel); break;
            case 5: X.open("calendar", sel); break;
            case 6: wantClose = true; break;
            case 7: {
                PlanEntry e;
                e.date = sel;
                dlg = entryDialog(U"Add an Entry", e, [this](const PlanEntry& n) -> std::u32string {
                    X.st.planner.add(n);
                    X.st.savePlanner();
                    sel = n.date;
                    return U"";
                });
                break;
            }
        }
    }
    bool key(const Key& k) override {
        if (k.alt) return false;
        switch (k.vk) {
            case VK_LEFT: sel = addDays(sel, -1); return true;
            case VK_RIGHT: sel = addDays(sel, 1); return true;
            case VK_UP: sel = addDays(sel, -7); return true;
            case VK_DOWN: sel = addDays(sel, 7); return true;
            case VK_PRIOR: command(1); return true;
            case VK_NEXT: command(2); return true;
            case VK_RETURN: command(4); return true;
            case VK_INSERT: command(7); return true;
        }
        return false;
    }
    bool ch(char32_t c) override {
        if (c == U't' || c == U'T') {
            command(3);
            return true;
        }
        return false;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (prevR.in(x, y)) return command(1);
        if (nextR.in(x, y)) return command(2);
        for (auto& q : cells)
            if (q.first.in(x, y)) {
                sel = q.second;
                if (ev == ME_DBL) command(4);
            }
    }
    void wheel(int n) override { command(n > 0 ? 2 : 1); }
};

// a year at a glance: the Calendar
struct CalendarWin : Applet {
    int sel;
    std::vector<std::pair<PmRect, int>> cells;
    CalendarWin(Ctx& x, int d) : Applet(x), sel(d ? d : today()) {
        title = U"Calendar";
        kind = "calendar";
        icon = IC_CALENDAR;
        r = {-1, -1, 620, 470};
        mb.menus = {{U"~View", {{U"~Previous year", 1, U"Ctrl+PgUp"}, {U"~Next year", 2, U"Ctrl+PgDn"}, {U"~Today", 3, U"T"},
                                {U"", 0, U"", true}, {U"~Daily Planner", 4, U"Enter"}, {U"~Monthly Planner", 5}, {U"", 0, U"", true},
                                {U"E~xit", 6, U"F3"}}}};
    }
    std::u32string frameTitle() const override { return U"Calendar - " + U8(std::to_string(sel / 10000)); }
    void paint(Canvas& c, PmRect cl, bool active) override {
        int year = sel / 10000;
        cells.clear();
        int mw = cl.w / 4, mh = cl.h / 3;
        int fh = c.fontHeight(PMF_SMALL), td = today();
        for (int m = 1; m <= 12; ++m) {
            int mx = cl.x + ((m - 1) % 4) * mw, my = cl.y + ((m - 1) / 4) * mh;
            c.fill(mx + c.S(4), my + c.S(4), mw - c.S(8), fh + c.S(4), m == sel / 100 % 100 ? 0x000080 : PM_PALEGRAY);
            c.textCentered(mx, my + c.S(6), mw, U8(monthName(m)), PMF_SMALL, m == sel / 100 % 100 ? PM_WHITE : PM_BLACK);
            int cw = (mw - c.S(8)) / 7, rh = std::max(fh, (mh - fh * 2 - c.S(14)) / 6);
            int gy = my + fh + c.S(10);
            static const char32_t* wd[] = {U"S", U"M", U"T", U"W", U"T", U"F", U"S"};
            for (int i = 0; i < 7; ++i) c.textCentered(mx + c.S(4) + i * cw, gy, cw, wd[i], PMF_SMALL, PM_GRAY);
            gy += fh;
            int lead = weekday(ymd(year, m, 1)), days = daysInMonth(year, m);
            for (int dd = 1; dd <= days; ++dd) {
                int i = lead + dd - 1;
                PmRect q{mx + c.S(4) + (i % 7) * cw, gy + (i / 7) * rh, cw, rh};
                int date = ymd(year, m, dd);
                cells.push_back({q, date});
                bool has = X.st.planner.countOn(date) > 0;
                if (date == sel) c.fill(q.x, q.y, q.w, q.h, active ? PM_SELECTION : PM_PALEGRAY);
                if (date == td) c.frame(q.x, q.y, q.w, q.h, 0xC00000);
                uint32_t col = date == sel && active ? PM_WHITE : has ? 0xC00000 : PM_BLACK;
                c.textCentered(q.x, q.y + (q.h - fh) / 2, q.w, U8(std::to_string(dd)), has ? PMF_SYSTEM_BOLD : PMF_SMALL, col);
            }
        }
    }
    void command(int id) override {
        switch (id) {
            case 1: sel = addMonths(sel, -12); break;
            case 2: sel = addMonths(sel, 12); break;
            case 3: sel = today(); break;
            case 4: X.open("daily", sel); break;
            case 5: X.open("monthly", sel); break;
            case 6: wantClose = true; break;
        }
    }
    bool key(const Key& k) override {
        if (k.alt) return false;
        if (k.ctrl && k.vk == VK_PRIOR) return command(1), true;
        if (k.ctrl && k.vk == VK_NEXT) return command(2), true;
        switch (k.vk) {
            case VK_LEFT: sel = addDays(sel, -1); return true;
            case VK_RIGHT: sel = addDays(sel, 1); return true;
            case VK_UP: sel = addDays(sel, -7); return true;
            case VK_DOWN: sel = addDays(sel, 7); return true;
            case VK_PRIOR: sel = addMonths(sel, -1); return true;
            case VK_NEXT: sel = addMonths(sel, 1); return true;
            case VK_RETURN: command(4); return true;
        }
        return false;
    }
    bool ch(char32_t c) override {
        if (c == U't' || c == U'T') return command(3), true;
        return false;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        for (auto& q : cells)
            if (q.first.in(x, y)) {
                sel = q.second;
                if (ev == ME_DBL) command(4);
            }
    }
    void wheel(int n) override { sel = addMonths(sel, n > 0 ? 1 : -1); }
};

// every planner entry in date order: the Activities List (and, with archive, the Planner Archive)
struct ActivitiesWin : Applet {
    bool archive, fromToday = true;
    ListView lv;
    std::vector<int> idx;
    std::u32string find;
    Canvas* cv = nullptr;
    ActivitiesWin(Ctx& x, bool arch) : Applet(x), archive(arch) {
        title = arch ? U"Planner Archive" : U"Activities List";
        kind = arch ? "planarch" : "activities";
        icon = arch ? IC_PLANARCH : IC_ACTIVITIES;
        r = {-1, -1, 560, 340};
        lv.cols = {{U"Date", 84}, {U"Day", 44}, {U"Time", 110}, {U"Description", 200}};
        lv.cell = [this](int row, int col) -> std::u32string {
            const PlanEntry& e = list()[idx[row]];
            switch (col) {
                case 0: return U8(dateText(e.date));
                case 1: return U8(std::string(dayName(weekday(e.date))).substr(0, 3));
                case 2: return e.start < 0 ? U"" : U8(timeText(e.start) + (e.end >= 0 ? " - " + timeText(e.end) : ""));
                default: return U8(e.text);
            }
        };
        lv.strike = [this](int row) { return list()[idx[row]].done; };
        lv.color = [this](int row) { return list()[idx[row]].date == today() ? 0xC00000 : PM_BLACK; };
        if (arch)
            mb.menus = {{U"~Entry", {{U"~Restore to the planner", 1, U"Enter"}, {U"~Delete", 2, U"Del"}, {U"Delete ~all...", 3},
                                     {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                        {U"~Find", {{U"~Find...", 4, U"Ctrl+F"}}}};
        else
            mb.menus = {{U"~View", {{U"~From today on", 5}, {U"~All entries", 6}, {U"", 0, U"", true},
                                    {U"~Daily Planner for this entry", 7, U"Enter"}, {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                        {U"~Find", {{U"~Find...", 4, U"Ctrl+F"}, {U"Find ~next", 8, U"F7"}}}};
        mb.onOpen = [this](int m) {
            if (!archive && m == 0) {
                mb.menus[0].items[0].checked = fromToday;
                mb.menus[0].items[1].checked = !fromToday;
            }
        };
    }
    const std::vector<PlanEntry>& list() const { return archive ? X.st.planner.archive : X.st.planner.items; }
    void build() {
        idx.clear();
        int td = today();
        const auto& L = list();
        for (int i = 0; i < (int)L.size(); ++i)
            if (archive || !fromToday || L[i].date >= td) idx.push_back(i);
        lv.n = (int)idx.size();
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        cv = &c;
        build();
        lv.draw(c, cl, active);
        if (!lv.n)
            c.textCentered(cl.x, cl.y + cl.h / 2, cl.w - c.S(16),
                           archive ? U"The archive is empty." : U"No planned activities.", PMF_SYSTEM, PM_GRAY);
    }
    void findNext(bool fromNext) {
        build();
        std::string t = lower(S8(find));
        for (int k = fromNext ? 1 : 0; k <= lv.n; ++k) {
            int i = (lv.sel + k) % std::max(1, lv.n);
            if (i < lv.n && lower(list()[idx[i]].text).find(t) != std::string::npos) {
                lv.sel = i;
                return;
            }
        }
        tell(title, U"\"" + find + U"\" was not found.");
    }
    void command(int id) override {
        build();
        int i = lv.n ? idx[std::clamp(lv.sel, 0, lv.n - 1)] : -1;
        switch (id) {
            case 1:
                if (i >= 0) {
                    X.st.planner.restore(i);
                    X.st.savePlanner();
                }
                break;
            case 2:
                if (i >= 0) {
                    X.st.planner.archive.erase(X.st.planner.archive.begin() + i);
                    X.st.savePlanner();
                }
                break;
            case 3:
                if (!X.st.planner.archive.empty())
                    dlg = askBox(U"Planner Archive", U"Delete every entry in the archive?", [this] {
                        X.st.planner.archive.clear();
                        X.st.savePlanner();
                    });
                break;
            case 4: {
                FormSpec f;
                f.title = U"Find";
                f.fields = {{U"Find:", find}};
                dlg = formDialog(f, [this](const std::vector<std::u32string>& v, const std::vector<bool>&, int) -> std::u32string {
                    find = v[0];
                    if (!find.empty()) findNext(false);
                    return U"";
                });
                break;
            }
            case 5: fromToday = true; break;
            case 6: fromToday = false; break;
            case 7:
                if (i >= 0) X.open("daily", list()[i].date);
                break;
            case 8:
                if (!find.empty()) findNext(true);
                break;
            case 9: wantClose = true; break;
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl && k.vk == 'F') return command(4), true;
        if (k.vk == VK_F7) return command(8), true;
        if (k.ctrl || k.alt) return false;
        if (k.vk == VK_RETURN) return command(archive ? 1 : 7), true;
        if (k.vk == VK_DELETE && archive) return command(2), true;
        return lv.key(k);
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (lv.mouse(cv, x, y, ev) == 2) command(archive ? 1 : 7);
    }
    void wheel(int n) override { lv.wheel(n); }
};

// ================================================================ To-Do List (and its archive)
struct TodoWin : Applet {
    bool archive;
    ListView lv;
    Canvas* cv = nullptr;
    TodoWin(Ctx& x, bool arch) : Applet(x), archive(arch) {
        title = arch ? U"To-Do List Archive" : U"To-Do List";
        kind = arch ? "todoarch" : "todo";
        icon = arch ? IC_TODOARCH : IC_TODO;
        r = {-1, -1, 500, 320};
        if (arch) lv.cols = {{U"Completed", 84}, {U"Priority", 60}, {U"Task", 240}};
        else lv.cols = {{U"Priority", 60}, {U"Due", 84}, {U"Task", 240}};
        lv.cell = [this](int row, int col) -> std::u32string {
            const Todo& t = items()[row];
            if (archive) {
                if (col == 0) return U8(dateText(t.doneDate));
                if (col == 1) return U8(std::to_string(t.prio));
                return U8(t.text);
            }
            if (col == 0) return U"   " + U8(std::to_string(t.prio));
            if (col == 1) return U8(dateText(t.due));
            return U8(t.text);
        };
        lv.color = [this](int row) -> uint32_t {
            if (archive) return PM_GRAY;
            const Todo& t = items()[row];
            int td = today();
            return t.due && t.due < td ? 0xC00000 : t.due == td ? 0x0000C0 : PM_BLACK;
        };
        if (arch)
            mb.menus = {{U"~Task", {{U"~Restore to the list", 1, U"Enter"}, {U"~Delete", 2, U"Del"}, {U"Delete ~all...", 3},
                                    {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}}};
        else
            mb.menus = {{U"~Task", {{U"~Add...", 10, U"Ins"}, {U"~Change...", 11, U"Enter"}, {U"~Delete", 12, U"Del"},
                                    {U"~Mark completed", 13, U"Space"}, {U"", 0, U"", true}, {U"Copy list to ~document", 14},
                                    {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                        {U"~View", {{U"Sort by ~priority", 20}, {U"Sort by ~due date", 21}, {U"Sort by ~task", 22},
                                    {U"", 0, U"", true}, {U"To-Do List ~Archive", 23}}},
                        {U"~Help", {{U"~Keys", 30, U"F1"}}}};
        mb.onOpen = [this](int m) {
            if (!archive && m == 1)
                for (int i = 0; i < 3; ++i) mb.menus[1].items[i].checked = X.st.todo.sortBy == i;
        };
    }
    std::vector<Todo>& items() const { return archive ? X.st.todo.archive : X.st.todo.items; }
    void paint(Canvas& c, PmRect cl, bool active) override {
        cv = &c;
        lv.n = (int)items().size();
        lv.draw(c, cl, active);
        if (!lv.n)
            c.textCentered(cl.x, cl.y + cl.h / 2, cl.w - c.S(16), archive ? U"No completed tasks." : U"Nothing to do. Press Ins to add a task.",
                           PMF_SYSTEM, PM_GRAY);
    }
    std::unique_ptr<PmDialog> form(const std::u32string& t, const Todo& t0, std::function<void(const Todo&)> done) {
        FormSpec f;
        f.title = t;
        f.fields = {{U"Task:", U8(t0.text)}, {U"Priority (1-9):", U8(std::to_string(t0.prio))}, {U"Due date:", U8(dateText(t0.due))}};
        f.entryW = 300;
        Todo base = t0;
        return formDialog(f, [base, done](const std::vector<std::u32string>& v, const std::vector<bool>&, int) -> std::u32string {
            Todo t = base;
            t.text = S8(v[0]);
            if (t.text.empty()) return U"Type the task.";
            int p = atoi(S8(v[1]).c_str());
            if (p < 1 || p > 9) return U"The priority is a number from 1 (highest) to 9.";
            t.prio = p;
            std::string due = S8(v[2]);
            if (due.find_first_not_of(' ') == std::string::npos) t.due = 0;
            else {
                int y, m, d;
                split(today(), y, m, d);
                if (!parseDate(due, y, t.due)) return U"Type the due date as mm-dd-yy, or leave it empty.";
            }
            done(t);
            return U"";
        });
    }
    void command(int id) override {
        auto& L = items();
        int i = L.empty() ? -1 : std::clamp(lv.sel, 0, (int)L.size() - 1);
        switch (id) {
            case 1:
                if (i >= 0) {
                    Todo t = L[i];
                    t.doneDate = 0;
                    X.st.todo.archive.erase(X.st.todo.archive.begin() + i);
                    X.st.todo.add(t);
                    X.st.saveTodo();
                }
                break;
            case 2:
                if (i >= 0) {
                    L.erase(L.begin() + i);
                    X.st.saveTodo();
                }
                break;
            case 3:
                if (!L.empty())
                    dlg = askBox(title, U"Delete every completed task?", [this] {
                        X.st.todo.archive.clear();
                        X.st.saveTodo();
                    });
                break;
            case 9: wantClose = true; break;
            case 10: {
                Todo t;
                t.created = today();
                dlg = form(U"Add a Task", t, [this](const Todo& n) {
                    lv.sel = X.st.todo.add(n);
                    X.st.saveTodo();
                });
                break;
            }
            case 11:
                if (i >= 0)
                    dlg = form(U"Change a Task", L[i], [this, i](const Todo& n) {
                        X.st.todo.items.erase(X.st.todo.items.begin() + i);
                        lv.sel = X.st.todo.add(n);
                        X.st.saveTodo();
                    });
                break;
            case 12:
                if (i >= 0)
                    dlg = askBox(title, U"Delete \"" + U8(L[i].text) + U"\"?", [this, i] {
                        X.st.todo.items.erase(X.st.todo.items.begin() + i);
                        X.st.saveTodo();
                    });
                break;
            case 13:
                if (i >= 0) {
                    X.st.todo.complete(i, today());
                    X.st.saveTodo();
                }
                break;
            case 14: {
                std::u32string t = U"To-Do List";
                for (const Todo& td : X.st.todo.items)
                    t += U"\n" + U8(std::to_string(td.prio)) + U"  " + U8(td.text) + (td.due ? U"  (due " + U8(dateText(td.due)) + U")" : U"");
                toDocument(t);
                break;
            }
            case 20: case 21: case 22:
                X.st.todo.sortBy = id - 20;
                X.st.todo.sort();
                X.st.saveTodo();
                break;
            case 23: X.open("todoarch", 0); break;
            case 30:
                tell(U"To-Do List Keys", U"Ins  add a task      Enter  change it      Del  delete it\n"
                                         U"Space  mark it completed (it moves to the archive)\n"
                                         U"Tasks past their due date show in red, today's in blue.");
                break;
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl || k.alt) return false;
        if (archive) {
            if (k.vk == VK_RETURN) return command(1), true;
            if (k.vk == VK_DELETE) return command(2), true;
        } else {
            switch (k.vk) {
                case VK_INSERT: command(10); return true;
                case VK_RETURN: command(11); return true;
                case VK_DELETE: command(12); return true;
                case VK_SPACE: command(13); return true;
                case VK_F1: command(30); return true;
            }
        }
        return lv.key(k);
    }
    void mouse(int x, int y, MouseEv ev) override {
        int h = lv.mouse(cv, x, y, ev);
        if (h == 2) command(archive ? 1 : 11);
        else if (!h && ev == ME_DBL && !archive) command(10);
    }
    void wheel(int n) override { lv.wheel(n); }
};

// ================================================================ Alarms
struct AlarmsWin : Applet {
    ListView lv;
    Canvas* cv = nullptr;
    explicit AlarmsWin(Ctx& x) : Applet(x) {
        title = U"Alarms";
        kind = "alarms";
        icon = IC_ALARMS;
        r = {-1, -1, 540, 330};
        lv.cols = {{U"On", 36}, {U"Time", 70}, {U"Repeat", 84}, {U"Date", 84}, {U"Message", 200}};
        lv.cell = [this](int row, int col) -> std::u32string {
            const Alarm& a = X.st.alarms.items[row];
            switch (col) {
                case 0: return a.on ? U"On" : U"Off";
                case 1: return U8(timeText(a.time));
                case 2: return U8(repeatName(a.repeat));
                case 3: return a.repeat == R_DAILY || a.repeat == R_WEEKDAYS ? U"" : U8(dateText(a.date));
                default: return U8(a.msg);
            }
        };
        lv.color = [this](int row) { return X.st.alarms.items[row].on ? PM_BLACK : PM_GRAY; };
        mb.menus = {{U"~Alarm", {{U"~Add...", 1, U"Ins"}, {U"~Change...", 2, U"Enter"}, {U"~Delete", 3, U"Del"},
                                 {U"Turn ~on / off", 4, U"Space"}, {U"", 0, U"", true}, {U"~Test the sound", 5}, {U"", 0, U"", true},
                                 {U"E~xit", 9, U"F3"}}}};
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        cv = &c;
        int big = c.createFont(L"Courier New", 20, true, false, false);
        int hh = c.fontHeight(big) + c.fontHeight(PMF_SMALL) + c.S(14);
        c.fill(cl.x, cl.y, cl.w, hh, 0x102040);
        c.textCentered(cl.x, cl.y + c.S(4), cl.w, U8(clockText()), big, 0x80FF80);
        c.textCentered(cl.x, cl.y + c.S(6) + c.fontHeight(big), cl.w, U8(longDate(today())), PMF_SMALL, 0xC0C0C0);
        // the next alarm
        long long next = 0;
        for (const Alarm& a : X.st.alarms.items) {
            long long n = nextAlarm(a, today(), nowMinute() + 1);
            if (n && (!next || n < next)) next = n;
        }
        PmRect body{cl.x, cl.y + hh, cl.w, cl.h - hh - c.fontHeight(PMF_SMALL) - c.S(6)};
        lv.n = (int)X.st.alarms.items.size();
        lv.draw(c, body, active);
        std::u32string foot = U"Next alarm: ";
        if (next) {
            int d = (int)(next / 10000), t = (int)(next % 10000);
            foot += U8(dateText(d) + " " + timeText(t / 100 * 60 + t % 100));
        } else foot += U"none";
        int fy = body.y + body.h;
        c.fill(cl.x, fy, cl.w, cl.y + cl.h - fy, PM_PALEGRAY);
        c.text(cl.x + c.S(6), fy + c.S(3), foot, PMF_SMALL, PM_BLACK);
        if (!lv.n) c.textCentered(body.x, body.y + body.h / 2, body.w, U"No alarms set. Press Ins to add one.", PMF_SYSTEM, PM_GRAY);
    }
    std::unique_ptr<PmDialog> form(const std::u32string& t, const Alarm& a0, std::function<void(const Alarm&)> done) {
        FormSpec f;
        f.title = t;
        f.fields = {{U"Time:", U8(timeText(a0.time))}, {U"Date:", U8(dateText(a0.date ? a0.date : today()))}, {U"Message:", U8(a0.msg)}};
        f.checks = {{U"Alarm ~on", a0.on}, {U"~Beep", a0.sound != 0}};
        f.listLabel = U"Repeat:";
        for (int i = 0; i < R_COUNT; ++i) f.listItems.push_back(U8(repeatName(i)));
        f.listSel = a0.repeat;
        f.entryW = 280;
        Alarm base = a0;
        return formDialog(f, [base, done](const std::vector<std::u32string>& v, const std::vector<bool>& ck, int ls) -> std::u32string {
            Alarm a = base;
            int t;
            if (!parseTime(S8(v[0]), t) || t < 0) return U"Type the time, such as 7:30a or 19:30.";
            a.time = t;
            int y, m, d;
            split(today(), y, m, d);
            if (!parseDate(S8(v[1]), y, a.date)) return U"Type the date as mm-dd-yy.";
            a.msg = S8(v[2]);
            a.on = ck[0];
            a.sound = ck[1] ? 1 : 0;
            a.repeat = ls;
            if (a.repeat == R_ONCE && a.on && (long long)a.date * 10000 + a.time / 60 * 100 + a.time % 60 <=
                                                  (long long)today() * 10000 + nowMinute() / 60 * 100 + nowMinute() % 60)
                return U"That time has passed. Choose a later time or a repeat.";
            a.fired = 0;
            done(a);
            return U"";
        });
    }
    void command(int id) override {
        auto& L = X.st.alarms.items;
        int i = L.empty() ? -1 : std::clamp(lv.sel, 0, (int)L.size() - 1);
        switch (id) {
            case 1: {
                Alarm a;
                a.time = (nowMinute() / 15 + 2) * 15 % (24 * 60);
                a.date = today();
                dlg = form(U"Add an Alarm", a, [this](const Alarm& n) {
                    X.st.alarms.items.push_back(n);
                    lv.sel = (int)X.st.alarms.items.size() - 1;
                    X.st.saveAlarms();
                });
                break;
            }
            case 2:
                if (i >= 0)
                    dlg = form(U"Change an Alarm", L[i], [this, i](const Alarm& n) {
                        X.st.alarms.items[i] = n;
                        X.st.saveAlarms();
                    });
                break;
            case 3:
                if (i >= 0) {
                    L.erase(L.begin() + i);
                    X.st.saveAlarms();
                }
                break;
            case 4:
                if (i >= 0) {
                    L[i].on = !L[i].on;
                    X.st.saveAlarms();
                }
                break;
            case 5:
                std::thread([] {
                    for (int k = 0; k < 3; ++k) Beep(1200, 150), Sleep(80);
                }).detach();
                break;
            case 9: wantClose = true; break;
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl || k.alt) return false;
        switch (k.vk) {
            case VK_INSERT: command(1); return true;
            case VK_RETURN: command(2); return true;
            case VK_DELETE: command(3); return true;
            case VK_SPACE: command(4); return true;
        }
        return lv.key(k);
    }
    void mouse(int x, int y, MouseEv ev) override {
        int h = lv.mouse(cv, x, y, ev);
        if (h == 2) command(2);
        else if (!h && ev == ME_DBL) command(1);
    }
    void wheel(int n) override { lv.wheel(n); }
};

}  // namespace

namespace {

// ================================================================ Database
struct DatabaseWin : Applet {
    CardFile db;
    std::wstring path;
    ListView lv;
    Canvas* cv = nullptr;
    std::u32string find;
    PmRect cardR;
    explicit DatabaseWin(Ctx& x) : Applet(x) {
        kind = "database";
        icon = IC_DATABASE;
        r = {-1, -1, 600, 360};
        minW = 420;
        path = pathIn(L"ADDRESS.DB");
        std::string t = readAll(path);
        if (t.empty() || !db.load(t)) sample();
        lv.cols = {{U"", 400}};
        lv.cell = [this](int row, int) -> std::u32string {
            const auto& rec = db.recs[row];
            std::u32string s = rec.empty() ? U"" : U8(rec[0]);
            return s.empty() ? U"(blank card)" : s;
        };
        mb.menus = {{U"~File", {{U"~New...", 1}, {U"~Open...", 2}, {U"Save ~as...", 3}, {U"~Export as CSV", 4}, {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                    {U"~Record", {{U"~Add...", 10, U"Ins"}, {U"~Change...", 11, U"Enter"}, {U"~Delete", 12, U"Del"}, {U"", 0, U"", true},
                                  {U"Copy card to ~document", 13}, {U"Copy ~phone number", 14}}},
                    {U"~Search", {{U"~Find...", 20, U"Ctrl+F"}, {U"Find ~next", 21, U"F7"}, {U"", 0, U"", true}, {U"~Sort...", 22}}},
                    {U"F~ields", {{U"~Define field names...", 30}}}};
    }
    void sample() {
        db = CardFile();
        db.add({"Bell, Wayne", "WWIV Software Services", "", "Los Angeles, CA", "", "", "", "Wrote WWIV"});
        db.add({"Sample, Pat", "IBM Personal Systems", "1133 Westchester Ave.", "White Plains, NY 10604", "914-555-0100", "914-555-0101",
                "", "Ask about OS/2 2.1"});
        db.sortBy(0);
    }
    void save() { writeAll(path, db.save()); }
    std::u32string frameTitle() const override { return U"Database - " + baseName(path); }
    void paint(Canvas& c, PmRect cl, bool active) override {
        cv = &c;
        lv.n = (int)db.recs.size();
        lv.cols[0].first = db.labels.empty() ? U"" : U8(db.labels[0]);
        int lw = std::max(c.S(150), cl.w * 2 / 5);
        lv.draw(c, {cl.x, cl.y, lw, cl.h}, active);
        // the card
        PmRect area{cl.x + lw, cl.y, cl.w - lw, cl.h};
        c.fill(area.x, area.y, area.w, area.h, PM_DESKTOP);
        cardR = {area.x + c.S(12), area.y + c.S(12), area.w - c.S(24), area.h - c.S(24)};
        c.fill(cardR.x + c.S(4), cardR.y + c.S(4), cardR.w, cardR.h, PM_DARKGRAY);
        c.fill(cardR.x, cardR.y, cardR.w, cardR.h, 0xFFFFF4);
        c.frame(cardR.x, cardR.y, cardR.w, cardR.h, PM_BLACK);
        int lh = c.fontHeight(PMF_SYSTEM) + c.S(6);
        c.fill(cardR.x, cardR.y + lh + c.S(4), cardR.w, c.S(2), 0xE04040);
        if (db.recs.empty()) {
            c.textCentered(cardR.x, cardR.y + cardR.h / 2, cardR.w, U"No cards. Press Ins to add one.", PMF_SYSTEM, PM_GRAY);
            return;
        }
        int i = std::clamp(lv.sel, 0, (int)db.recs.size() - 1);
        const auto& rec = db.recs[i];
        int labW = 0;
        for (auto& l : db.labels) labW = std::max(labW, c.textWidth(U8(l) + U":", PMF_SYSTEM));
        labW += c.S(12);
        int y = cardR.y + c.S(4);
        for (int f = 0; f < db.fields(); ++f) {
            if (y + lh > cardR.y + cardR.h) break;
            if (f > 0) c.fill(cardR.x + c.S(4), y + lh - c.S(2), cardR.w - c.S(8), 1, 0xA0C0FF);
            c.text(cardR.x + c.S(8), y + c.S(2), U8(db.labels[f]) + U":", PMF_SYSTEM, 0x404080);
            std::string v = f < (int)rec.size() ? rec[f] : "";
            c.text(cardR.x + labW, y + c.S(2), U8(v), f == 0 ? PMF_SYSTEM_BOLD : PMF_SYSTEM, PM_BLACK, cardR.w - labW - c.S(6));
            y += lh + (f == 0 ? c.S(6) : 0);
        }
        std::u32string n = U8(std::to_string(i + 1)) + U" of " + U8(std::to_string(db.recs.size()));
        c.text(cardR.x + cardR.w - c.textWidth(n, PMF_SMALL) - c.S(6), cardR.y + cardR.h - c.fontHeight(PMF_SMALL) - c.S(4), n, PMF_SMALL, PM_GRAY);
    }
    std::unique_ptr<PmDialog> form(const std::u32string& t, const std::vector<std::string>& r0, std::function<void(const std::vector<std::string>&)> done) {
        FormSpec f;
        f.title = t;
        for (int i = 0; i < db.fields(); ++i) f.fields.push_back({U8(db.labels[i]) + U":", U8(i < (int)r0.size() ? r0[i] : "")});
        f.labelW = 130;
        f.entryW = 300;
        return formDialog(f, [done](const std::vector<std::u32string>& v, const std::vector<bool>&, int) -> std::u32string {
            std::vector<std::string> r;
            bool any = false;
            for (auto& s : v) {
                r.push_back(S8(s));
                any = any || !s.empty();
            }
            if (!any) return U"The card is empty.";
            done(r);
            return U"";
        });
    }
    void select(const std::vector<std::string>& rec) {
        for (int i = 0; i < (int)db.recs.size(); ++i)
            if (db.recs[i] == rec) lv.sel = i;
    }
    void command(int id) override {
        int i = db.recs.empty() ? -1 : std::clamp(lv.sel, 0, (int)db.recs.size() - 1);
        switch (id) {
            case 1:
                dlg = fileNameDialog(U"New Database", L".DB", U"", [this](const std::wstring& p) {
                    db = CardFile();
                    path = p;
                    save();
                    lv.sel = 0;
                });
                break;
            case 2:
                dlg = fileNameDialog(U"Open Database", L".DB", baseName(path), [this](const std::wstring& p) {
                    CardFile n;
                    std::string t = readAll(p);
                    if (t.empty() || !n.load(t)) {
                        tell(U"Database", U"That is not a database file.");
                        return;
                    }
                    db = n;
                    path = p;
                    lv.sel = 0;
                });
                break;
            case 3:
                dlg = fileNameDialog(U"Save Database as", L".DB", baseName(path), [this](const std::wstring& p) {
                    path = p;
                    save();
                });
                break;
            case 4: {
                std::wstring p = path.substr(0, path.size() - 3) + L".CSV";
                if (writeAll(p, db.toCSV())) tell(U"Database", U"Exported to\n" + fromW(p));
                break;
            }
            case 9: wantClose = true; break;
            case 10:
                dlg = form(U"Add a Card", {}, [this](const std::vector<std::string>& r) {
                    db.add(r);
                    lv.sel = (int)db.recs.size() - 1;
                    save();
                });
                break;
            case 11:
                if (i >= 0)
                    dlg = form(U"Change a Card", db.recs[i], [this, i](const std::vector<std::string>& r) {
                        db.recs[i] = r;
                        db.recs[i].resize(db.labels.size());
                        save();
                    });
                break;
            case 12:
                if (i >= 0)
                    dlg = askBox(U"Database", U"Delete the card for \"" + U8(db.recs[i][0]) + U"\"?", [this, i] {
                        db.remove(i);
                        save();
                    });
                break;
            case 13:
                if (i >= 0) {
                    std::u32string t;
                    for (int f = 0; f < db.fields() && f < (int)db.recs[i].size(); ++f) {
                        if (db.recs[i][f].empty() || lower(db.labels[f]) == "notes") continue;
                        if (!t.empty()) t += U"\n";
                        t += U8(db.recs[i][f]);
                    }
                    toDocument(t);
                }
                break;
            case 14: {
                std::string ph = db.phone(i);
                if (ph.empty()) tell(U"Database", U"This card has no phone number.");
                else {
                    NotepadWin::setClip(U8(ph));
                    X.A.notice = U"Copied " + U8(ph);
                }
                break;
            }
            case 20: {
                FormSpec f;
                f.title = U"Find";
                f.fields = {{U"Find:", find}};
                dlg = formDialog(f, [this](const std::vector<std::u32string>& v, const std::vector<bool>&, int) -> std::u32string {
                    find = v[0];
                    int k = db.find(S8(find), lv.sel);
                    if (k < 0) return U"\"" + find + U"\" is not on any card.";
                    lv.sel = k;
                    return U"";
                });
                break;
            }
            case 21: {
                int k = db.find(S8(find), lv.sel + 1);
                if (k < 0) tell(U"Database", U"\"" + find + U"\" is not on any card.");
                else lv.sel = k;
                break;
            }
            case 22: {
                std::vector<std::u32string> items;
                for (auto& l : db.labels) items.push_back(U8(l));
                dlg = listDialog(U"Sort", U"Sort the cards by:", items, 0, [this](int f) {
                    std::vector<std::string> cur;
                    if (!db.recs.empty()) cur = db.recs[std::clamp(lv.sel, 0, (int)db.recs.size() - 1)];
                    db.sortBy(f);
                    select(cur);
                    save();
                });
                break;
            }
            case 30: {
                FormSpec f;
                f.title = U"Define Field Names";
                for (int k = 0; k < 8; ++k) f.fields.push_back({U"Field " + U8(std::to_string(k + 1)) + U":", U8(k < db.fields() ? db.labels[k] : "")});
                f.labelW = 70;
                f.entryW = 220;
                dlg = formDialog(f, [this](const std::vector<std::u32string>& v, const std::vector<bool>&, int) -> std::u32string {
                    std::vector<std::string> L;
                    for (auto& s : v) L.push_back(S8(s));
                    while (!L.empty() && L.back().empty()) L.pop_back();
                    if (L.empty()) return U"Name at least one field.";
                    for (auto& s : L)
                        if (s.empty()) return U"Fill in the names in order, without gaps.";
                    db.labels = L;
                    for (auto& r : db.recs) r.resize(L.size());
                    save();
                    return U"";
                });
                break;
            }
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl && k.vk == 'F') return command(20), true;
        if (k.vk == VK_F7) return command(21), true;
        if (k.ctrl || k.alt) return false;
        switch (k.vk) {
            case VK_INSERT: command(10); return true;
            case VK_RETURN: command(11); return true;
            case VK_DELETE: command(12); return true;
        }
        return lv.key(k);
    }
    bool ch(char32_t c) override {  // a letter jumps to the next card starting with it
        if (c < U'A' || db.recs.empty()) return false;
        char32_t u = c >= U'a' && c <= U'z' ? c - 32 : c;
        int n = (int)db.recs.size();
        for (int q = 1; q <= n; ++q) {
            int i = (lv.sel + q) % n;
            std::u32string s = U8(db.recs[i][0]);
            if (!s.empty() && (s[0] == u || s[0] == c)) {
                lv.sel = i;
                return true;
            }
        }
        return true;
    }
    void mouse(int x, int y, MouseEv ev) override {
        int h = lv.mouse(cv, x, y, ev);
        if (h == 2 || (ev == ME_DBL && cardR.in(x, y))) command(11);
    }
    void wheel(int n) override { lv.wheel(n); }
};

// ================================================================ Spreadsheet and PM Chart
struct SheetClip {
    std::vector<std::tuple<int, int, std::string>> cells;  // offset and contents
    bool has = false;
};
SheetClip& sheetClip() {
    static SheetClip c;
    return c;
}

struct SheetWin : Applet {
    sheet::Sheet sh;
    pmsheet::View v;
    std::wstring path;
    bool dirty = false;
    std::u32string msg;
    PmRect gridR;
    Canvas* cv = nullptr;
    bool dragging = false;
    explicit SheetWin(Ctx& x) : Applet(x) {
        kind = "sheet";
        icon = IC_SHEET;
        r = {-1, -1, 600, 380};
        v.worksStyle = true;
        mb.menus = {{U"~File", {{U"~New", 1}, {U"~Open...", 2}, {U"~Save", 3, U"Ctrl+S"}, {U"Save ~as...", 4}, {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                    {U"~Edit", {{U"Cu~t", 10, U"Shift+Del"}, {U"~Copy", 11, U"Ctrl+Ins"}, {U"~Paste", 12, U"Shift+Ins"}, {U"C~lear", 13, U"Del"},
                                {U"", 0, U"", true}, {U"Insert ~row", 14}, {U"~Delete row", 15}, {U"Insert co~lumn", 16}, {U"Delete col~umn", 17}}},
                    {U"F~ormat", {{U"~General", 20}, {U"~Fixed (2 decimals)", 21}, {U"~Currency", 22}, {U"~Percent", 23}, {U"C~omma", 24},
                                  {U"~Date", 25}, {U"", 0, U"", true}, {U"Column ~width...", 26}}},
                    {U"~Chart", {{U"~Chart the selection in PM Chart", 30}}},
                    {U"~Help", {{U"~Formulas", 40, U"F1"}}}};
        newSheet();
    }
    void newSheet() {
        sh = sheet::Sheet();
        v = pmsheet::View();
        v.worksStyle = true;
        path.clear();
        dirty = false;
    }
    std::u32string frameTitle() const override {
        return U"Spreadsheet - " + (path.empty() ? U"Untitled" : baseName(path)) + (dirty ? U" *" : U"");
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        cv = &c;
        int lh = c.fontHeight(PMF_SYSTEM) + c.S(10);
        PmRect bar{cl.x, cl.y, cl.w, lh};
        c.fill(bar.x, bar.y, bar.w, bar.h, PM_PALEGRAY);
        c.fill(bar.x, bar.y + bar.h - 1, bar.w, 1, PM_GRAY);
        int pad = c.S(4), bh = lh - 2 * pad;
        PmRect ab{bar.x + pad, bar.y + pad, c.S(80), bh};
        c.fill(ab.x, ab.y, ab.w, ab.h, PM_WHITE);
        c.bevel(ab.x, ab.y, ab.w, ab.h, false);
        int ty = ab.y + (bh - c.fontHeight(PMF_SYSTEM)) / 2;
        c.text(ab.x + c.S(4), ty, U8(v.sel ? v.selText() : sheet::cellName(v.curC, v.curR)), PMF_SYSTEM, PM_BLACK, ab.w - c.S(8));
        PmRect cb{ab.x + ab.w + pad, bar.y + pad, bar.w - ab.w - 3 * pad, bh};
        c.fill(cb.x, cb.y, cb.w, cb.h, PM_WHITE);
        c.bevel(cb.x, cb.y, cb.w, cb.h, false);
        if (v.mode != pmsheet::M_READY) {
            c.clip(cb.x + 1, cb.y + 1, cb.w - 2, cb.h - 2);
            c.text(cb.x + c.S(4), ty, v.buf, PMF_SYSTEM, PM_BLACK);
            if (c.caretOn && active && !dlg) c.fill(cb.x + c.S(4) + c.textWidth(v.buf.substr(0, v.caret), PMF_SYSTEM), cb.y + c.S(3), std::max(1, c.S(1)), cb.h - c.S(6), PM_BLACK);
            c.unclip();
        } else c.text(cb.x + c.S(4), ty, msg.empty() ? v.contents(sh) : msg, PMF_SYSTEM, msg.empty() ? PM_BLACK : 0x800000, cb.w - c.S(8));
        gridR = {cl.x, cl.y + lh, cl.w, cl.h - lh};
        v.draw(c, sh, gridR, active && !dlg);
    }
    void doSave(const std::wstring& p) {
        if (writeAll(p, sh.saveWK1())) {
            path = p;
            dirty = false;
        } else tell(U"Spreadsheet", U"The file could not be saved.");
    }
    void copySel(bool cut) {
        sheet::Range rg = v.selection();
        SheetClip& k = sheetClip();
        k.cells.clear();
        k.has = true;
        std::u32string text;
        for (int row = rg.r1; row <= rg.r2; ++row) {
            for (int col = rg.c1; col <= rg.c2; ++col) {
                std::string ct = sh.contents(col, row);
                if (!ct.empty()) k.cells.emplace_back(col - rg.c1, row - rg.r1, ct);
                sheet::Value val = sh.value(col, row);
                std::string t = val.t == sheet::V_NUM ? sh.display(col, row, 30) : val.t == sheet::V_STR ? val.s : "";
                size_t a = t.find_first_not_of(' ');
                t = a == std::string::npos ? "" : t.substr(a);
                text += U8(t) + (col < rg.c2 ? U"\t" : U"");
            }
            text += U"\r\n";
        }
        NotepadWin::setClip(text);
        if (cut) {
            sh.eraseRange(rg);
            sh.changed();
            dirty = true;
        }
    }
    void paste() {
        SheetClip& k = sheetClip();
        if (!k.has) return;
        std::string err;
        for (auto& t : k.cells) {
            std::string ct = std::get<2>(t);
            sh.enter(v.curC + std::get<0>(t), v.curR + std::get<1>(t), ct, err);
        }
        sh.changed();
        dirty = true;
    }
    void command(int id) override {
        sheet::Range rg = v.selection();
        switch (id) {
            case 1:
                if (dirty) dlg = askBox(U"Spreadsheet", U"Discard the changes to this spreadsheet?", [this] { newSheet(); });
                else newSheet();
                break;
            case 2:
                dlg = fileNameDialog(U"Open Spreadsheet", L".WK1", U"", [this](const std::wstring& p) {
                    std::string data = readAll(p), err;
                    sheet::Sheet n;
                    if (data.empty() || !n.loadWK1(data, err)) {
                        tell(U"Spreadsheet", U"That file could not be read." + (err.empty() ? U"" : U"\n" + U8(err)));
                        return;
                    }
                    sh = n;
                    v = pmsheet::View();
                    v.worksStyle = true;
                    path = p;
                    dirty = false;
                });
                break;
            case 3:
                if (path.empty()) command(4);
                else doSave(path);
                break;
            case 4:
                dlg = fileNameDialog(U"Save Spreadsheet as", L".WK1", path.empty() ? U"" : baseName(path), [this](const std::wstring& p) { doSave(p); });
                break;
            case 9: wantClose = true; break;
            case 10: copySel(true); break;
            case 11: copySel(false); break;
            case 12: paste(); break;
            case 13:
                sh.eraseRange(rg);
                sh.changed();
                dirty = true;
                break;
            case 14: sh.insertRows(rg.r1, rg.rows()); sh.changed(); dirty = true; break;
            case 15: sh.deleteRows(rg.r1, rg.rows()); sh.changed(); dirty = true; break;
            case 16: sh.insertCols(rg.c1, rg.cols()); sh.changed(); dirty = true; break;
            case 17: sh.deleteCols(rg.c1, rg.cols()); sh.changed(); dirty = true; break;
            case 20: case 21: case 22: case 23: case 24: case 25: {
                static const uint8_t f[] = {sheet::F_GENERAL, sheet::F_FIXED | 2, sheet::F_CURRENCY | 2, sheet::F_PERCENT | 1, sheet::F_COMMA | 0, sheet::F_D4};
                sh.formatRange(rg, f[id - 20]);
                dirty = true;
                break;
            }
            case 26: {
                FormSpec fs;
                fs.title = U"Column Width";
                fs.fields = {{U"Width (characters):", U8(std::to_string(sh.colWidth(v.curC)))}};
                fs.entryW = 60;
                fs.labelW = 140;
                dlg = formDialog(fs, [this, rg](const std::vector<std::u32string>& val, const std::vector<bool>&, int) -> std::u32string {
                    int w = atoi(S8(val[0]).c_str());
                    if (w < 1 || w > 72) return U"The width is 1 to 72 characters.";
                    for (int col = rg.c1; col <= rg.c2; ++col) sh.setWidth(col, w);
                    dirty = true;
                    return U"";
                });
                break;
            }
            case 30: {
                if (rg.rows() < 2 && rg.cols() < 2) rg = sh.extent();
                X.open("chart:sheet", 0);
                if (PmWin* w = X.desk.active()) chartFrom(w, rg);
                break;
            }
            case 40:
                tell(U"Spreadsheet Formulas", U"Type a number, text, or a formula that starts with =\n"
                                              U"    =B2*C2     =SUM(B2:B9)     =AVG(B2:B9)     =MAX(...)\n"
                                              U"While typing a formula, the arrow keys point at cells.\n"
                                              U"Shift+arrows select a range; Del clears it; F2 edits a cell.");
                break;
        }
    }
    void chartFrom(PmWin* w, const sheet::Range& rg);
    bool key(const Key& k) override {
        msg.clear();
        bool ready = v.mode == pmsheet::M_READY;
        if (ready && k.ctrl && !k.alt) {
            switch (k.vk) {
                case VK_INSERT: case 'C': command(11); return true;
                case 'X': command(10); return true;
                case 'V': command(12); return true;
                case 'S': command(3); return true;
            }
        }
        if (ready && !k.ctrl && !k.alt) {
            if (k.vk == VK_DELETE && k.shift) return command(10), true;
            if (k.vk == VK_INSERT && k.shift) return command(12), true;
            if (k.vk == VK_DELETE) return command(13), true;
            if (k.vk == VK_F1) return command(40), true;
            if (k.vk == VK_F3) return false;
        }
        bool changed = false;
        bool used = v.key(k, sh, msg, changed);
        if (changed) {
            dirty = true;
            sh.changed();
        }
        return used;
    }
    bool ch(char32_t c) override {
        if (c == U'/' && v.mode == pmsheet::M_READY) return true;
        v.ch(c, sh);
        return true;
    }
    void mouse(int x, int y, MouseEv ev) override {
        bool changed = false;
        if (ev == ME_DOWN || ev == ME_DBL) {
            if (cv && v.scrollHit(*cv, x, y)) return;
            dragging = v.mouse(x, y, false, sh, msg, changed) && v.mode == pmsheet::M_READY;
        } else if (ev == ME_MOVE && dragging) v.mouse(x, y, true, sh, msg, changed);
        else if (ev == ME_UP) dragging = false;
        if (changed) {
            dirty = true;
            sh.changed();
        }
    }
    void wheel(int n) override { v.wheel(n); }
    bool canClose() override {
        if (!dirty) return true;
        dlg = pmMessageBox(U"Spreadsheet", U"Save the changes to " + (path.empty() ? U"Untitled" : baseName(path)) + U"?",
                           {U"~Save", U"~Discard", U"Cancel"}, [this](int b) {
                               if (b == 0) {
                                   if (path.empty()) {
                                       dlg = fileNameDialog(U"Save Spreadsheet as", L".WK1", U"", [this](const std::wstring& p) {
                                           doSave(p);
                                           if (!dirty) wantClose = true;
                                       });
                                       return;
                                   }
                                   doSave(path);
                                   if (!dirty) wantClose = true;
                               } else if (b == 1) {
                                   dirty = false;
                                   wantClose = true;
                               }
                           });
        return false;
    }
};

struct ChartWin : Applet {
    sheet::Sheet sh;
    pmsheet::View v;
    std::wstring path;
    bool showData = false, dragging = false;
    std::u32string msg;
    Canvas* cv = nullptr;
    PmRect gridR;
    explicit ChartWin(Ctx& x) : Applet(x) {
        kind = "chart";
        icon = IC_CHART;
        r = {-1, -1, 580, 420};
        v.worksStyle = true;
        mb.menus = {{U"~File", {{U"~New", 1}, {U"~Open...", 2}, {U"Save ~as...", 3}, {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                    {U"~View", {{U"~Chart", 10}, {U"~Data and chart", 11, U"Tab"}}},
                    {U"~Type", {{U"~Bar", 20}, {U"~Line", 21}, {U"~Stacked bar", 22}, {U"~Pie", 23}, {U"~XY (scatter)", 24}}},
                    {U"~Options", {{U"~Titles...", 30}, {U"~Horizontal grid", 31}, {U"~Vertical grid", 32}, {U"C~olor", 33}}}};
        mb.onOpen = [this](int m) {
            if (m == 1) {
                mb.menus[1].items[0].checked = !showData;
                mb.menus[1].items[1].checked = showData;
            }
            if (m == 2) {
                static const int t[] = {sheet::G_BAR, sheet::G_LINE, sheet::G_STACKED, sheet::G_PIE, sheet::G_XY};
                for (int i = 0; i < 5; ++i) mb.menus[2].items[i].checked = sh.graph.type == t[i];
            }
            if (m == 3) {
                mb.menus[3].items[1].checked = sh.graph.gridH;
                mb.menus[3].items[2].checked = sh.graph.gridV;
                mb.menus[3].items[3].checked = sh.graph.color;
            }
        };
        sample();
    }
    void sample() {
        sh = sheet::Sheet();
        std::string err;
        const char* rows[][4] = {{"", "Sales", "Costs", "Profit"}, {"Q1", "120", "80", "=B2-C2"}, {"Q2", "150", "95", "=B3-C3"},
                                 {"Q3", "170", "100", "=B4-C4"}, {"Q4", "210", "120", "=B5-C5"}};
        for (int rr = 0; rr < 5; ++rr)
            for (int cc = 0; cc < 4; ++cc) {
                std::string t = rows[rr][cc];
                if (t.empty()) continue;
                if (t[0] == '=') t = pmsheet::fromWorks(t);
                else if (rr == 0 || cc == 0) t = "'" + t;
                sh.enter(cc, rr, t, err);
            }
        sh.recalc();
        sh.graph = sheet::GraphSet();
        sh.graph.type = sheet::G_BAR;
        sh.graph.title1 = "Quarterly Results";
        pmsheet::autoGraph(sh, sh.extent());
        sh.graph.type = sheet::G_BAR;
        sh.graph.title1 = "Quarterly Results";
        path.clear();
    }
    void regraph() {  // the data changed: chart all of it, keeping the type and titles
        sheet::GraphSet keep = sh.graph;
        pmsheet::autoGraph(sh, sh.extent());
        sh.graph.type = keep.type;
        sh.graph.title1 = keep.title1;
        sh.graph.title2 = keep.title2;
        sh.graph.xtitle = keep.xtitle;
        sh.graph.ytitle = keep.ytitle;
        sh.graph.gridH = keep.gridH;
        sh.graph.gridV = keep.gridV;
        sh.graph.color = keep.color;
    }
    std::u32string frameTitle() const override { return U"PM Chart - " + (path.empty() ? U"Untitled" : baseName(path)); }
    void paint(Canvas& c, PmRect cl, bool active) override {
        cv = &c;
        if (showData) {
            int gh = cl.h * 2 / 5;
            gridR = {cl.x, cl.y, cl.w, gh};
            v.draw(c, sh, gridR, active && !dlg);
            c.fill(cl.x, cl.y + gh, cl.w, c.S(3), PM_PALEGRAY);
            pmsheet::drawChart(c, sh, {cl.x, cl.y + gh + c.S(3), cl.w, cl.h - gh - c.S(3)});
        } else {
            gridR = {0, 0, 0, 0};
            pmsheet::drawChart(c, sh, cl);
        }
    }
    void command(int id) override {
        switch (id) {
            case 1: sample(); sh.graph.title1 = "Untitled"; break;
            case 2:
                dlg = fileNameDialog(U"Open Chart", L".WK1", U"", [this](const std::wstring& p) {
                    std::string data = readAll(p), err;
                    sheet::Sheet n;
                    if (data.empty() || !n.loadWK1(data, err)) {
                        tell(U"PM Chart", U"That file could not be read.");
                        return;
                    }
                    sh = n;
                    if (!sh.graph.hasX && !sh.graph.has[0]) {
                        pmsheet::autoGraph(sh, sh.extent());
                        sh.graph.type = sheet::G_BAR;
                    }
                    path = p;
                });
                break;
            case 3:
                dlg = fileNameDialog(U"Save Chart as", L".WK1", path.empty() ? U"" : baseName(path), [this](const std::wstring& p) {
                    if (writeAll(p, sh.saveWK1())) path = p;
                });
                break;
            case 9: wantClose = true; break;
            case 10: showData = false; break;
            case 11: showData = true; break;
            case 20: sh.graph.type = sheet::G_BAR; break;
            case 21: sh.graph.type = sheet::G_LINE; break;
            case 22: sh.graph.type = sheet::G_STACKED; break;
            case 23: sh.graph.type = sheet::G_PIE; break;
            case 24: sh.graph.type = sheet::G_XY; break;
            case 30: {
                FormSpec f;
                f.title = U"Chart Titles";
                f.fields = {{U"Title:", U8(sh.graph.title1)}, {U"Subtitle:", U8(sh.graph.title2)},
                            {U"X-axis title:", U8(sh.graph.xtitle)}, {U"Y-axis title:", U8(sh.graph.ytitle)}};
                dlg = formDialog(f, [this](const std::vector<std::u32string>& val, const std::vector<bool>&, int) -> std::u32string {
                    sh.graph.title1 = S8(val[0]);
                    sh.graph.title2 = S8(val[1]);
                    sh.graph.xtitle = S8(val[2]);
                    sh.graph.ytitle = S8(val[3]);
                    return U"";
                });
                break;
            }
            case 31: sh.graph.gridH = !sh.graph.gridH; break;
            case 32: sh.graph.gridV = !sh.graph.gridV; break;
            case 33: sh.graph.color = !sh.graph.color; break;
        }
    }
    bool key(const Key& k) override {
        if (k.vk == VK_TAB && !k.ctrl && !k.alt) {
            showData = !showData;
            return true;
        }
        if (!showData) return false;
        if (k.vk == VK_F3 && v.mode == pmsheet::M_READY) return false;
        bool changed = false;
        msg.clear();
        bool used = v.key(k, sh, msg, changed);
        if (changed) {
            sh.changed();
            regraph();
        }
        return used;
    }
    bool ch(char32_t c) override {
        if (!showData) return false;
        bool wasEntry = v.mode != pmsheet::M_READY;
        v.ch(c, sh);
        (void)wasEntry;
        return true;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (!showData || !gridR.in(x, y)) return;
        bool changed = false;
        if (ev == ME_DOWN || ev == ME_DBL) {
            if (cv && v.scrollHit(*cv, x, y)) return;
            dragging = v.mouse(x, y, false, sh, msg, changed) && v.mode == pmsheet::M_READY;
        } else if (ev == ME_MOVE && dragging) v.mouse(x, y, true, sh, msg, changed);
        else if (ev == ME_UP) dragging = false;
        if (changed) {
            sh.changed();
            regraph();
        }
    }
    void wheel(int n) override {
        if (showData) v.wheel(n);
    }
};

void SheetWin::chartFrom(PmWin* w, const sheet::Range& rg) {
    if (!w || w->kind != "chart") return;
    ChartWin* cw = static_cast<ChartWin*>(w);
    cw->sh = sheet::Sheet();
    // the chosen range, copied as values to A1
    std::string err;
    for (int row = rg.r1; row <= rg.r2; ++row)
        for (int col = rg.c1; col <= rg.c2; ++col) {
            sheet::Value val = sh.value(col, row);
            if (val.t == sheet::V_NUM) {
                char b[64];
                snprintf(b, sizeof b, "%.15g", val.n);
                cw->sh.enter(col - rg.c1, row - rg.r1, b, err);
            } else if (val.t == sheet::V_STR && !val.s.empty()) cw->sh.enter(col - rg.c1, row - rg.r1, "'" + val.s, err);
        }
    cw->sh.recalc();
    pmsheet::autoGraph(cw->sh, cw->sh.extent());
    cw->sh.graph.type = sheet::G_BAR;
    cw->sh.graph.title1 = path.empty() ? "Spreadsheet" : S8(baseName(path));
    cw->path.clear();
}

}  // namespace

namespace {

// ================================================================ Seek and Scan Files
struct SeekWin : Applet {
    Seek seek;
    std::u32string pattern = U"*.TXT", text, where;
    bool subdirs = true, everStarted = false;
    ListView lv;
    Canvas* cv = nullptr;
    explicit SeekWin(Ctx& x) : Applet(x) {
        title = U"Seek and Scan Files";
        kind = "seek";
        icon = IC_SEEK;
        r = {-1, -1, 620, 360};
        auto drives = listDrives();
        where = drives.empty() ? U"C:\\" : fromW(drives[0]);
        lv.cols = {{U"File", 300}, {U"Line", 50}, {U"Text", 300}};
        lv.cell = [this](int row, int col) -> std::u32string {
            const SeekHit& h = seek.hits[row];
            if (col == 0) return U8(h.path);
            if (col == 1) return h.line ? U8(std::to_string(h.line)) : U"";
            return U8(h.text);
        };
        mb.menus = {{U"~Search", {{U"~New search...", 1, U"Ctrl+N"}, {U"~Stop", 2, U"Esc"}, {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                    {U"~Selected", {{U"Open in ~System Editor", 10, U"Enter"}, {U"Open in ~Enhanced Editor", 11},
                                    {U"Open with its ~program", 12}, {U"", 0, U"", true}, {U"~Copy file name", 13},
                                    {U"Copy the ~list to the document", 14}}}};
    }
    void tick() override {
        if (seek.running()) seek.step(800);
    }
    void criteria() {
        FormSpec f;
        f.title = U"Seek and Scan Files";
        f.fields = {{U"File name to search for:", pattern}, {U"Text to search for:", text}, {U"Search in (drives, folders):", where}};
        f.checks = {{U"Search ~subdirectories", subdirs}};
        f.labelW = 190;
        f.entryW = 280;
        dlg = formDialog(f, [this](const std::vector<std::u32string>& v, const std::vector<bool>& ck, int) -> std::u32string {
            if (v[2].empty()) return U"Say where to search, such as C:\\ or C:\\;D:\\DOCS";
            pattern = v[0].empty() ? U"*" : v[0];
            text = v[1];
            where = v[2];
            subdirs = ck[0];
            std::vector<std::string> roots;
            std::string w = S8(where), cur;
            for (char ch : w + ";") {
                if (ch == ';') {
                    while (!cur.empty() && cur.back() == ' ') cur.pop_back();
                    size_t a = cur.find_first_not_of(' ');
                    if (a != std::string::npos) {
                        cur = cur.substr(a);
                        if (cur.size() == 2 && cur[1] == ':') cur += '\\';
                        roots.push_back(cur);
                    }
                    cur.clear();
                } else cur += ch;
            }
            seek.start(roots, S8(pattern), S8(text), subdirs);
            everStarted = true;
            lv.sel = lv.top = 0;
            return U"";
        });
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        cv = &c;
        if (!everStarted && !dlg) criteria();
        int sh = c.fontHeight(PMF_SYSTEM) + c.S(8);
        c.fill(cl.x, cl.y, cl.w, sh, PM_PALEGRAY);
        c.fill(cl.x, cl.y + sh - 1, cl.w, 1, PM_GRAY);
        std::u32string st;
        if (seek.running()) st = U"Searching " + U8(seek.current);
        else if (everStarted)
            st = U8(std::to_string(seek.matched)) + U" file(s) found" + (text.empty() ? U"" : U", " + U8(std::to_string(seek.hits.size())) + U" line(s)") +
                 U" in " + U8(std::to_string(seek.files)) + U" files, " + U8(std::to_string(seek.dirs)) + U" directories searched.";
        else st = U"Choose New search from the Search menu.";
        c.text(cl.x + c.S(6), cl.y + c.S(4), st, PMF_SYSTEM, PM_BLACK, cl.w - c.S(12));
        lv.n = (int)seek.hits.size();
        if (text.empty()) lv.cols = {{U"File", 600}};
        else lv.cols = {{U"File", 280}, {U"Line", 50}, {U"Text", 300}};
        lv.draw(c, {cl.x, cl.y + sh, cl.w, cl.h - sh}, active);
    }
    const SeekHit* cur() const { return seek.hits.empty() ? nullptr : &seek.hits[std::clamp(lv.sel, 0, (int)seek.hits.size() - 1)]; }
    void openIn(int look) {
        const SeekHit* h = cur();
        if (!h) return;
        std::wstring err;
        if (!X.A.open(utf8ToWide(h->path), h->line, err)) {
            tell(U"Seek and Scan Files", U"The file could not be opened.\n" + fromW(err));
            return;
        }
        X.open(look == TH_EPM ? "epm" : "sysedit", 0);
    }
    static std::wstring utf8ToWide(const std::string& s) { return toW(fromUtf8(s)); }
    void command(int id) override {
        const SeekHit* h = cur();
        switch (id) {
            case 1: criteria(); break;
            case 2: seek.stop(); break;
            case 9: wantClose = true; break;
            case 10: openIn(TH_OS2E); break;
            case 11: openIn(TH_EPM); break;
            case 12:
                if (h) X.A.openWithShell(utf8ToWide(h->path));
                break;
            case 13:
                if (h) NotepadWin::setClip(U8(h->path));
                break;
            case 14: {
                std::u32string t = U"Seek and Scan Files: " + pattern + (text.empty() ? U"" : U" containing \"" + text + U"\"");
                for (const SeekHit& k : seek.hits) t += U"\n" + U8(k.path) + (k.line ? U" (" + U8(std::to_string(k.line)) + U"): " + U8(k.text) : U"");
                toDocument(t);
                break;
            }
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl && k.vk == 'N') return command(1), true;
        if (k.ctrl || k.alt) return false;
        if (k.vk == VK_ESCAPE && seek.running()) return command(2), true;
        if (k.vk == VK_RETURN) return command(10), true;
        return lv.key(k);
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (lv.mouse(cv, x, y, ev) == 2) command(10);
    }
    void wheel(int n) override { lv.wheel(n); }
};

// ================================================================ Pulse
struct PulseWin : Applet {
    std::vector<float> samples;
    ULONGLONG lastIdle = 0, lastTotal = 0;
    DWORD lastTick = 0;
    bool fill = true;
    explicit PulseWin(Ctx& x) : Applet(x) {
        title = U"Pulse";
        kind = "pulse";
        icon = IC_PULSE;
        r = {-1, -1, 380, 200};
        minW = 160;
        minH = 100;
        mb.menus = {{U"~Options", {{U"~Fill", 1}, {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}}};
        mb.onOpen = [this](int) { mb.menus[0].items[0].checked = fill; };
    }
    void tick() override {
        DWORD now = GetTickCount();
        if (now - lastTick < 500) return;
        lastTick = now;
        FILETIME fi, fk, fu;
        if (!GetSystemTimes(&fi, &fk, &fu)) return;
        auto u = [](FILETIME f) { return (ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime; };
        ULONGLONG idle = u(fi), total = u(fk) + u(fu);  // kernel time includes idle time
        if (lastTotal) {
            ULONGLONG dt = total - lastTotal, di = idle - lastIdle;
            float load = dt ? 1.0f - (float)di / (float)dt : 0;
            samples.push_back(std::clamp(load, 0.0f, 1.0f));
            if (samples.size() > 2000) samples.erase(samples.begin(), samples.begin() + 1000);
        }
        lastIdle = idle;
        lastTotal = total;
    }
    uint32_t clientColor() const override { return PM_BLACK; }
    std::u32string frameTitle() const override {
        if (samples.empty()) return U"Pulse";
        return U"Pulse - " + U8(std::to_string((int)std::lround(samples.back() * 100))) + U"%";
    }
    void paint(Canvas& c, PmRect cl, bool) override {
        for (int i = 1; i < 10; ++i) c.fill(cl.x, cl.y + cl.h * i / 10, cl.w, 1, i == 5 ? 0x004000 : 0x002800);
        int step = std::max(2, c.S(3));
        int n = std::min((int)samples.size(), cl.w / step + 1);
        int px = -1, py = -1;
        for (int i = 0; i < n; ++i) {
            float s = samples[samples.size() - 1 - i];
            int x = cl.x + cl.w - 1 - i * step, y = cl.y + cl.h - 1 - (int)(s * (cl.h - 2));
            if (fill) c.fill(x - step + 1, y, step, cl.y + cl.h - y, 0x006000);
            if (px >= 0) c.line(px, py, x, y, 0x00FF00);
            px = x;
            py = y;
        }
    }
    void command(int id) override {
        if (id == 1) fill = !fill;
        if (id == 9) wantClose = true;
    }
};

// ================================================================ Tune Editor
struct TuneWin : Applet {
    Tune tune;
    std::wstring path;
    int sel = -1, len = 4, left = 0;
    bool dirty = false;
    std::shared_ptr<std::atomic<int>> playing = std::make_shared<std::atomic<int>>(-1);
    std::shared_ptr<std::atomic<bool>> stopFlag = std::make_shared<std::atomic<bool>>(false);
    std::vector<std::pair<PmRect, int>> noteRects;
    explicit TuneWin(Ctx& x) : Applet(x) {
        kind = "tune";
        icon = IC_TUNE;
        r = {-1, -1, 620, 300};
        mb.menus = {{U"~File", {{U"~New", 1}, {U"~Open...", 2}, {U"~Save", 3}, {U"Save ~as...", 4}, {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                    {U"~Edit", {{U"~Delete note", 10, U"Del"}, {U"~Rest", 11, U"R"}}},
                    {U"~Note", {{U"~Whole", 21, U"1"}, {U"~Half", 22, U"2"}, {U"~Quarter", 24, U"4"}, {U"~Eighth", 28, U"8"}, {U"~Sixteenth", 36, U"6"}}},
                    {U"~Play", {{U"~Play", 40, U"Space"}, {U"~Stop", 41}, {U"~Tempo...", 42}}},
                    {U"~Help", {{U"~Keys", 50, U"F1"}}}};
        mb.onOpen = [this](int m) {
            if (m == 2) {
                static const int l[] = {1, 2, 4, 8, 16};
                for (int i = 0; i < 5; ++i) mb.menus[2].items[i].checked = len == l[i];
            }
        };
        std::string t = readAll(pathIn(L"SAMPLE.TUN"));
        if (t.empty() || !tune.load(t)) {
            tune.title = "Sample";
            int notes[] = {0, 4, 7, 12, 7, 4, 0};
            int lens[] = {8, 8, 8, 4, 8, 8, 2};
            for (int i = 0; i < 7; ++i) tune.notes.push_back({notes[i], lens[i]});
        }
        sel = tune.notes.empty() ? -1 : 0;
    }
    ~TuneWin() override { *stopFlag = true; }
    std::u32string frameTitle() const override {
        return U"Tune Editor - " + (path.empty() ? U8(tune.title) : baseName(path)) + (dirty ? U" *" : U"");
    }
    // treble staff position of a pitch: 0 = middle C (a ledger line below the staff); returns half-spaces
    static int staffStep(int pitch, bool* sharp) {
        static const int letter[] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
        static const bool sh[] = {false, true, false, true, false, false, true, false, true, false, true, false};
        int oct = (int)std::floor(pitch / 12.0), k = ((pitch % 12) + 12) % 12;
        if (sharp) *sharp = sh[k];
        return oct * 7 + letter[k];
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        int gap = c.S(10);                      // between staff lines
        int bottom = cl.y + cl.h / 2 + 2 * gap; // the E4 line
        int x0 = cl.x + c.S(60), nw = c.S(34);
        for (int i = 0; i < 5; ++i) c.fill(cl.x + c.S(10), bottom - i * gap, cl.w - c.S(20), 1, PM_BLACK);
        {   // a treble clef, drawn: the spiral around the G line, the stem and the tail
            int gx = cl.x + c.S(26), gy = bottom - gap;  // the G4 line
            auto pt = [&](double a, double rad, int& x, int& y) {
                x = gx + (int)std::lround(std::cos(a) * rad);
                y = gy + (int)std::lround(std::sin(a) * rad);
            };
            int px = 0, py = 0;
            for (int i = 0; i <= 60; ++i) {  // an opening spiral
                double a = -1.2 + i * 0.13, rad = gap * (0.35 + i * 0.022);
                int x, y;
                pt(a, rad, x, y);
                if (i) {
                    c.line(px, py, x, y, PM_BLACK);
                    c.line(px + 1, py, x + 1, y, PM_BLACK);
                }
                px = x;
                py = y;
            }
            c.line(px, py, gx + gap / 2, bottom - 5 * gap, PM_BLACK);
            c.line(px + 1, py, gx + gap / 2 + 1, bottom - 5 * gap, PM_BLACK);
            c.line(gx + gap / 2, bottom - 5 * gap, gx, bottom + gap, PM_BLACK);
            c.line(gx + gap / 2 + 1, bottom - 5 * gap, gx + 1, bottom + gap, PM_BLACK);
            c.fill(gx - c.S(4), bottom + gap - c.S(2), c.S(5), c.S(5), PM_BLACK);
        }
        int shown = std::max(1, (cl.w - c.S(80)) / nw);
        if (sel >= 0) {
            if (sel < left) left = sel;
            if (sel >= left + shown) left = sel - shown + 1;
        }
        int pl = playing->load();
        noteRects.clear();
        for (int i = left; i < (int)tune.notes.size() && i < left + shown; ++i) {
            const Note& n = tune.notes[i];
            int x = x0 + (i - left) * nw;
            bool isSel = i == sel, isPl = i == pl;
            uint32_t col = isPl ? 0x00A000 : isSel && active ? 0x0000E0 : PM_BLACK;
            if (isSel) c.fill(x - c.S(6), cl.y + c.S(4), nw - c.S(4), cl.h - c.S(8), 0xE0E8FF);
            noteRects.push_back({{x - c.S(6), cl.y, nw, cl.h}, i});
            if (n.pitch <= -100) {  // a rest
                int ry = bottom - 2 * gap;
                if (n.len == 1) c.fill(x, ry - gap, c.S(12), gap / 2, col);
                else if (n.len == 2) c.fill(x, ry - gap / 2, c.S(12), gap / 2, col);
                else {  // quarter: a zigzag; eighth and sixteenth: a slash with flags
                    if (n.len == 4) {
                        c.line(x + c.S(2), ry - gap - c.S(6), x + c.S(9), ry - gap, col);
                        c.line(x + c.S(9), ry - gap, x + c.S(3), ry - gap / 2, col);
                        c.line(x + c.S(3), ry - gap / 2, x + c.S(10), ry + gap / 2, col);
                        c.line(x + c.S(10), ry + gap / 2, x + c.S(4), ry + gap, col);
                    } else {
                        c.line(x + c.S(10), ry - gap, x + c.S(4), ry + gap, col);
                        for (int f = 0; f < (n.len == 16 ? 2 : 1); ++f) c.fill(x + c.S(2) + f * c.S(2), ry - gap + f * c.S(6), c.S(4), c.S(4), col);
                    }
                }
                continue;
            }
            bool sharp;
            int step = staffStep(n.pitch, &sharp);
            int y = bottom - (step - 2) * gap / 2;  // E4 (step 2) is on the bottom line
            // ledger lines
            for (int s = 0; s >= step - 1 && s <= 0; s -= 2) (void)s;
            if (step <= 0)
                for (int s = 0; s >= step; s -= 2) c.fill(x - c.S(4), bottom - (s - 2) * gap / 2, c.S(20), 1, PM_BLACK);
            if (step >= 12)
                for (int s = 12; s <= step; s += 2) c.fill(x - c.S(4), bottom - (s - 2) * gap / 2, c.S(20), 1, PM_BLACK);
            int hw = c.S(12), hh = gap;
            // the head: an ellipse made of spans
            for (int yy = -hh / 2; yy <= hh / 2; ++yy) {
                double f = 1.0 - (2.0 * yy / hh) * (2.0 * yy / hh);
                int half = (int)(hw / 2 * std::sqrt(std::max(0.0, f)));
                if (n.len <= 2) {  // hollow
                    c.fill(x + hw / 2 - half, y + yy, 2, 1, col);
                    c.fill(x + hw / 2 + half - 1, y + yy, 2, 1, col);
                } else c.fill(x + hw / 2 - half, y + yy, 2 * half + 1, 1, col);
            }
            if (n.len <= 2) {
                c.fill(x + c.S(2), y - hh / 2, hw - c.S(4), 1, col);
                c.fill(x + c.S(2), y + hh / 2, hw - c.S(4), 1, col);
            }
            if (sharp) c.text(x - c.S(12), y - c.fontHeight(PMF_SYSTEM) / 2, U"#", PMF_SYSTEM_BOLD, col);
            if (n.len >= 2) {
                bool up = step < 6;
                int sx = up ? x + hw : x;
                int sy0 = up ? y - 3 * gap - gap / 2 : y, sy1 = up ? y : y + 3 * gap + gap / 2;
                c.fill(sx, sy0, std::max(1, c.S(1)), sy1 - sy0, col);
                int flags = n.len == 8 ? 1 : n.len == 16 ? 2 : 0;
                for (int f = 0; f < flags; ++f) {
                    int fy = up ? sy0 + f * c.S(6) : sy1 - f * c.S(6);
                    c.line(sx, fy, sx + c.S(8), fy + (up ? c.S(10) : -c.S(10)), col);
                }
            }
        }
        // the cursor's note name and the settings
        std::u32string info = U"Note length: 1/" + U8(std::to_string(len)) + U"     Tempo: " + U8(std::to_string(tune.tempo)) +
                              U"     " + (sel >= 0 && sel < (int)tune.notes.size() ? U8(Tune::pitchName(tune.notes[sel].pitch)) : U"");
        c.text(cl.x + c.S(10), cl.y + cl.h - c.fontHeight(PMF_SMALL) - c.S(6), info, PMF_SMALL, PM_GRAY);
        c.text(cl.x + c.S(10), cl.y + c.S(6), U"A-G add a note   Up/Down pitch   1 2 4 8 6 length   R rest   Space play", PMF_SMALL, PM_GRAY);
    }
    void insertNote(int pitch) {
        Note n{pitch, len};
        int at = sel < 0 ? 0 : sel + 1;
        tune.notes.insert(tune.notes.begin() + at, n);
        sel = at;
        dirty = true;
        if (pitch > -100) {  // let it be heard
            int ms = std::min(400, tune.ms(n));
            std::thread([pitch, ms] { Beep((DWORD)Tune::freq(pitch), ms); }).detach();
        }
    }
    void play() {
        if (playing->load() >= 0) {
            *stopFlag = true;
            return;
        }
        *stopFlag = false;
        Tune t = tune;
        auto pl = playing;
        auto stop = stopFlag;
        std::thread([t, pl, stop] {
            for (int i = 0; i < (int)t.notes.size() && !*stop; ++i) {
                *pl = i;
                const Note& n = t.notes[i];
                int ms = t.ms(n);
                if (n.pitch <= -100) Sleep(ms);
                else Beep((DWORD)Tune::freq(n.pitch), ms * 9 / 10), Sleep(ms / 10);
            }
            *pl = -1;
        }).detach();
    }
    void doSave(const std::wstring& p) {
        if (writeAll(p, tune.save())) {
            path = p;
            dirty = false;
        } else tell(U"Tune Editor", U"The tune could not be saved.");
    }
    void setLen(int l) {
        len = l;
        if (sel >= 0 && sel < (int)tune.notes.size()) {
            tune.notes[sel].len = l;
            dirty = true;
        }
    }
    void command(int id) override {
        switch (id) {
            case 1:
                tune = Tune();
                path.clear();
                sel = -1;
                dirty = false;
                break;
            case 2:
                dlg = fileNameDialog(U"Open Tune", L".TUN", U"", [this](const std::wstring& p) {
                    Tune t;
                    if (!t.load(readAll(p))) {
                        tell(U"Tune Editor", U"That is not a tune file.");
                        return;
                    }
                    tune = t;
                    path = p;
                    sel = tune.notes.empty() ? -1 : 0;
                    left = 0;
                    dirty = false;
                });
                break;
            case 3:
                if (path.empty()) command(4);
                else doSave(path);
                break;
            case 4:
                dlg = fileNameDialog(U"Save Tune as", L".TUN", path.empty() ? U"" : baseName(path), [this](const std::wstring& p) {
                    tune.title = S8(baseName(p));
                    doSave(p);
                });
                break;
            case 9: wantClose = true; break;
            case 10:
                if (sel >= 0 && sel < (int)tune.notes.size()) {
                    tune.notes.erase(tune.notes.begin() + sel);
                    sel = std::min(sel, (int)tune.notes.size() - 1);
                    dirty = true;
                }
                break;
            case 11: insertNote(-100); break;
            case 21: case 22: case 24: case 28: case 36: setLen(id == 36 ? 16 : id - 20); break;
            case 40: play(); break;
            case 41: *stopFlag = true; break;
            case 42: {
                FormSpec f;
                f.title = U"Tempo";
                f.fields = {{U"Quarter notes a minute:", U8(std::to_string(tune.tempo))}};
                f.labelW = 170;
                f.entryW = 60;
                dlg = formDialog(f, [this](const std::vector<std::u32string>& v, const std::vector<bool>&, int) -> std::u32string {
                    int t = atoi(S8(v[0]).c_str());
                    if (t < 20 || t > 400) return U"The tempo is 20 to 400.";
                    tune.tempo = t;
                    dirty = true;
                    return U"";
                });
                break;
            }
            case 50:
                tell(U"Tune Editor Keys", U"A B C D E F G  add that note after the selected one\n"
                                          U"Up / Down  raise / lower the selected note a half step   Shift: an octave\n"
                                          U"Left / Right  select the previous / next note\n"
                                          U"1 2 4 8 6  whole, half, quarter, eighth, sixteenth\n"
                                          U"R  a rest     Del  delete the note     Space  play / stop");
                break;
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl || k.alt) return false;
        int n = (int)tune.notes.size();
        switch (k.vk) {
            case VK_LEFT: if (sel > 0) --sel; return true;
            case VK_RIGHT: if (sel + 1 < n) ++sel; return true;
            case VK_HOME: sel = n ? 0 : -1; return true;
            case VK_END: sel = n - 1; return true;
            case VK_UP: case VK_DOWN:
                if (sel >= 0 && sel < n && tune.notes[sel].pitch > -100) {
                    int d = (k.vk == VK_UP ? 1 : -1) * (k.shift ? 12 : 1);
                    tune.notes[sel].pitch = std::clamp(tune.notes[sel].pitch + d, -24, 36);
                    dirty = true;
                    int p = tune.notes[sel].pitch;
                    std::thread([p] { Beep((DWORD)Tune::freq(p), 200); }).detach();
                }
                return true;
            case VK_DELETE: command(10); return true;
            case VK_BACK:
                if (sel >= 0) command(10);
                if (sel > 0) --sel;
                return true;
            case VK_SPACE: command(40); return true;
            case VK_F1: command(50); return true;
        }
        return false;
    }
    bool ch(char32_t c) override {
        static const int pitchOf[] = {9, 11, 0, 2, 4, 5, 7};  // A B C D E F G in octave 4
        char32_t u = c >= U'a' && c <= U'z' ? c - 32 : c;
        if (u >= U'A' && u <= U'G') {
            int base = pitchOf[u - U'A'];
            // the octave of the selected note, so a melody stays in its range
            if (sel >= 0 && sel < (int)tune.notes.size() && tune.notes[sel].pitch > -100) {
                int ref = tune.notes[sel].pitch, best = base;
                for (int o = -2; o <= 2; ++o)
                    if (std::abs(base + 12 * o - ref) < std::abs(best - ref)) best = base + 12 * o;
                base = best;
            }
            insertNote(base);
            return true;
        }
        switch (c) {
            case U'R': case U'r': insertNote(-100); return true;
            case U'1': setLen(1); return true;
            case U'2': setLen(2); return true;
            case U'4': setLen(4); return true;
            case U'8': setLen(8); return true;
            case U'6': setLen(16); return true;
            case U'#':
                if (sel >= 0 && tune.notes[sel].pitch > -100) {
                    ++tune.notes[sel].pitch;
                    dirty = true;
                }
                return true;
        }
        return false;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        for (auto& q : noteRects)
            if (q.first.in(x, y)) sel = q.second;
    }
    void wheel(int n) override { left = std::max(0, left + n); }
    void closed() override {
        *stopFlag = true;
        if (path.empty() && dirty) writeAll(pathIn(L"SAMPLE.TUN"), tune.save());
    }
};

// ================================================================ OS/2 and DOS windows (command prompts)
const uint32_t kVgaPal[16] = {0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                              0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF};

struct CmdWin : Applet {
    bool dos;
    os2cmd::Shell sh;
    std::vector<std::u32string> buf;   // finished lines
    std::u32string partial;            // the line being written (the prompt, a question)
    std::u32string input;
    int caret = 0;
    bool insertMode = true;
    std::vector<std::u32string> history;
    int histAt = -1;
    int back = 0;                      // rows scrolled back
    int cols = 80, rows = 25;
    bool ready = false;
    std::shared_ptr<ExtRun> ext;
    CmdWin(Ctx& x, bool dosSession, bool full) : Applet(x), dos(dosSession), sh(winFs(), dosSession) {
        kind = dos ? "doswin" : "os2win";
        icon = dos ? IC_DOSWIN : IC_OS2WIN;
        hasMenu = false;
        r = {-1, -1, 648, 432};
        minW = 200;
        minH = 120;
        maximized = full;
        sh.out = [this](const std::string& t) { put(U8(t)); };
        sh.cls = [this] {
            buf.clear();
            partial.clear();
        };
        sh.clock = [](int& d, int& m, int& s) {
            SYSTEMTIME t;
            GetLocalTime(&t);
            d = t.wYear * 10000 + t.wMonth * 100 + t.wDay;
            m = t.wHour * 60 + t.wMinute;
            s = t.wSecond;
        };
        sh.external = [this](const std::string& line) {
            ext = startExternal(line, sh.cwd());
            if (!ext) return false;
            return true;
        };
        sh.launch = [this](const std::string& what, const std::string& args) { launch(what, args); };
        // start in the user's documents folder, as a fresh window on the C: drive would be at C:\ .
        wchar_t prof[MAX_PATH];
        DWORD n = GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
        if (n && n < MAX_PATH && prof[1] == L':') {
            std::string p = toUtf8(fromW(prof));
            sh.drive = (char)toupper(p[0]);
            sh.curDir[sh.drive] = p.substr(2);
        }
        if (dos) put(U"\nIBM Operating System/2 DOS session\n\n");
        prompt();
    }
    std::u32string frameTitle() const override {
        return dos ? (maximized ? U"DOS Full Screen" : U"DOS Window") : (maximized ? U"OS/2 Full Screen" : U"OS/2 Window");
    }
    uint32_t clientColor() const override { return PM_BLACK; }
    void put(const std::u32string& t) {
        for (char32_t ch : t) {
            if (ch == U'\r') continue;
            if (ch == U'\n') {
                buf.push_back(partial);
                partial.clear();
            } else if (ch == U'\t') {
                do partial += U' ';
                while (partial.size() % 8);
            } else if (ch >= 32) partial += ch;
        }
        if (buf.size() > 2000) buf.erase(buf.begin(), buf.begin() + 500);
        back = 0;
    }
    void prompt() {
        if (sh.exitRequested) {
            wantClose = true;
            return;
        }
        put(U8(sh.promptText()));
        ready = true;
    }
    void startIn(const std::string& dir) {  // a prompt opened on a folder (Drives: Command prompt here)
        if (dir.size() < 3 || dir[1] != ':') return;
        sh.drive = (char)toupper(dir[0]);
        sh.curDir[sh.drive] = dir.substr(2);
        buf.clear();
        partial.clear();
        if (dos) put(U"\nIBM Operating System/2 DOS session\n\n");
        prompt();
    }
    void launch(const std::string& what, const std::string& args) {
        std::string a = args;
        while (!a.empty() && a.back() == ' ') a.pop_back();
        if (what == "START") {
            if (a.empty()) {
                X.open(dos ? "doswin" : "os2win", 0);
                return;
            }
            std::string prog = a.substr(0, a.find(' '));
            std::string rest = a.find(' ') == std::string::npos ? "" : a.substr(a.find(' ') + 1);
            if (const LookInfo* l = lookByKey(toW(U8(prog)))) {  // START WP51: a RetroWrite look
                X.open("look:" + std::to_string(l->id), 0);
                return;
            }
            std::wstring dir = toW(U8(sh.cwd()));
            HINSTANCE h = ShellExecuteW(nullptr, L"open", toW(U8(prog)).c_str(), rest.empty() ? nullptr : toW(U8(rest)).c_str(),
                                        dir.c_str(), SW_SHOWNORMAL);
            if ((INT_PTR)h <= 32) put(U"SYS0002: The system cannot find the file specified.\n");
            return;
        }
        std::string look = what == "E" ? "sysedit" : what == "EPM" ? "epm" : "dosedit";
        if (!a.empty()) {
            std::string p = sh.resolve(a);
            os2cmd::FsEntry e;
            std::wstring err;
            if (!winFs().stat(p, e)) {  // a new file: create it empty, as E did
                if (!winFs().write(p, "", false)) {
                    put(U"SYS0003: The system cannot find the path specified.\n");
                    return;
                }
            }
            if (!X.A.open(toW(U8(p)), 0, err)) {
                put(U"SYS0005: " + fromW(err) + U"\n");
                return;
            }
        }
        X.open(look, 0);
    }
    void tick() override {
        if (!ext) return;
        std::string got;
        {
            std::lock_guard<std::mutex> g(ext->m);
            got.swap(ext->pending);
        }
        if (!got.empty()) put(fromOem(got));
        if (ext->done) {
            {
                std::lock_guard<std::mutex> g(ext->m);
                got.swap(ext->pending);
            }
            if (!got.empty()) put(fromOem(got));
            ext->close();
            ext.reset();
            if (!partial.empty()) put(U"\n");
            prompt();
        }
    }
    void run() {
        std::u32string line = input;
        put(line + U"\n");
        input.clear();
        caret = 0;
        ready = false;
        if (!line.empty() && (history.empty() || history.back() != line)) history.push_back(line);
        histAt = -1;
        sh.exec(S8(line));
        if (!sh.asking.empty() || ext) return;  // waits for the answer / the program
        prompt();
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        int px = std::max(1, (int)std::lround(c.scale));
        int cw = 8 * px, chh = 16 * px;
        cols = std::max(20, cl.w / cw);
        rows = std::max(4, cl.h / chh);
        // the help line, then the text (the last rows of the buffer and the line being typed)
        int top = 0;
        if (sh.helpLine()) {
            std::u32string hl = U" Ctrl+W = Window List";
            std::u32string r2 = U"Type HELP = help ";
            while ((int)(hl.size() + r2.size()) < cols) hl += U' ';
            hl += r2;
            for (int i = 0; i < cols && i < (int)hl.size(); ++i) gem::glyph(c, cl.x + i * cw, cl.y, hl[i], kVgaPal[11], px);
            top = 1;
        }
        // visual rows: every line wrapped at the width
        std::vector<std::u32string> vis;
        auto addLine = [&](const std::u32string& l) {
            if (l.empty()) {
                vis.push_back(U"");
                return;
            }
            for (size_t a = 0; a < l.size(); a += cols) vis.push_back(l.substr(a, cols));
        };
        for (const auto& l : buf) addLine(l);
        std::u32string cur = partial + (ready ? input : U"");
        size_t curStart = vis.size();
        addLine(cur);
        int avail = rows - top;
        int maxBack = std::max(0, (int)vis.size() - avail);
        back = std::clamp(back, 0, maxBack);
        int first = std::max(0, (int)vis.size() - avail - back);
        for (int rr = 0; rr < avail && first + rr < (int)vis.size(); ++rr) {
            const std::u32string& v = vis[first + rr];
            for (int i = 0; i < (int)v.size() && i < cols; ++i) gem::glyph(c, cl.x + i * cw, cl.y + (top + rr) * chh, v[i], kVgaPal[7], px);
        }
        // the cursor: an underline (insert) or a block (overtype)
        if (active && c.caretOn && back == 0 && (ready || !sh.asking.empty())) {
            int pos = (int)partial.size() + (ready ? caret : 0);
            int vr = (int)curStart + pos / cols - first, vc = pos % cols;
            if (vr >= 0 && vr < avail) {
                int x = cl.x + vc * cw, y = cl.y + (top + vr) * chh;
                if (insertMode) c.fill(x, y + 13 * px, cw, 2 * px, kVgaPal[7]);
                else c.fill(x, y + 8 * px, cw, 8 * px, kVgaPal[7]);
            }
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl && !k.alt && (k.vk == 'C' || k.vk == VK_CANCEL)) {  // Ctrl+C / Ctrl+Break
            if (ext && ext->proc) {
                ext->kill();
                put(U"^C\n");
                return true;
            }
            if (!sh.asking.empty()) {
                sh.asking.clear();
                sh.answer = nullptr;
                put(U"^C\n");
                prompt();
                return true;
            }
            if (ready) {
                put(input + U"^C\n");
                input.clear();
                caret = 0;
                prompt();
            }
            return true;
        }
        if (k.ctrl || k.alt) return false;
        if (k.vk == VK_PRIOR) {
            back += std::max(1, rows - 2);
            return true;
        }
        if (k.vk == VK_NEXT) {
            back = std::max(0, back - std::max(1, rows - 2));
            return true;
        }
        if (!ready) return true;  // while a program runs, keys are swallowed (F3 too)
        switch (k.vk) {
            case VK_RETURN: run(); return true;
            case VK_ESCAPE: input.clear(); caret = 0; return true;
            case VK_LEFT: caret = std::max(0, caret - 1); return true;
            case VK_RIGHT:  // at the end, Right brings the next character of the last command (as F1 in OS/2)
                if (caret < (int)input.size()) ++caret;
                else if (!history.empty() && caret < (int)history.back().size()) {
                    input += history.back()[caret];
                    ++caret;
                }
                return true;
            case VK_HOME: caret = 0; return true;
            case VK_END: caret = (int)input.size(); return true;
            case VK_INSERT: insertMode = !insertMode; return true;
            case VK_BACK:
                if (caret > 0) input.erase((size_t)--caret, 1);
                return true;
            case VK_DELETE:
                if (caret < (int)input.size()) input.erase((size_t)caret, 1);
                return true;
            case VK_F3:  // the rest of the last command
                if (!history.empty() && history.back().size() > input.size()) {
                    input += history.back().substr(input.size());
                    caret = (int)input.size();
                }
                return true;
            case VK_UP:
            case VK_DOWN: {
                if (history.empty()) return true;
                int n = (int)history.size();
                if (k.vk == VK_UP) histAt = histAt < 0 ? n - 1 : std::max(0, histAt - 1);
                else histAt = histAt < 0 ? -1 : histAt + 1 >= n ? -1 : histAt + 1;
                input = histAt < 0 ? U"" : history[histAt];
                caret = (int)input.size();
                return true;
            }
        }
        return false;
    }
    bool ch(char32_t c) override {
        if (!sh.asking.empty()) {
            if (c == U'y' || c == U'Y' || c == U'n' || c == U'N') {
                partial.clear();
                buf.push_back(U8(sh.asking) + std::u32string(1, c >= U'a' ? c - 32 : c));
                auto f = sh.answer;
                sh.asking.clear();
                sh.answer = nullptr;
                if (f) f(c == U'y' || c == U'Y');
                prompt();
            }
            return true;
        }
        if (!ready || c < 32) return true;
        back = 0;
        if (insertMode || caret >= (int)input.size()) input.insert((size_t)caret, 1, c);
        else input[caret] = c;
        ++caret;
        return true;
    }
    void wheel(int n) override { back = std::max(0, back - n * 3); }
    bool canClose() override {
        if (ext && ext->proc) ext->kill();
        return true;
    }
};

// ================================================================ a drive, in a details view
struct DriveWin : Applet {
    std::string path;                  // "C:\DIR"
    std::vector<os2cmd::FsEntry> items;
    ListView lv;
    Canvas* cv = nullptr;
    bool stale = true;
    DriveWin(Ctx& x, char d) : Applet(x) {
        path = std::string(1, d) + ":\\";
        kind = std::string("drive:") + d;
        icon = IC_DRIVE;
        r = {-1, -1, 560, 380};
        lv.cols = {{U"", 22}, {U"Name", 260}, {U"Size", 90}, {U"Date", 74}, {U"Time", 60}};
        lv.cell = [this](int row, int col) -> std::u32string {
            const os2cmd::FsEntry& e = items[row];
            switch (col) {
                case 1: return U8(e.name);
                case 2: return e.dir ? U"" : U8(std::to_string(e.size));
                case 3: return e.name == ".." ? U"" : U8(os2cmd::dateText(e.date));
                case 4: return e.name == ".." ? U"" : U8(os2cmd::timeText(e.minutes));
            }
            return U"";
        };
        mb.menus = {{U"~File", {{U"~Open", 1, U"Enter"}, {U"Open in ~Enhanced Editor", 2}, {U"Open with its ~program", 3}, {U"", 0, U"", true},
                                {U"~Command prompt here", 4}, {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                    {U"~View", {{U"~Refresh", 5, U"F5"}, {U"~Up one level", 6, U"Backspace"}}}};
    }
    std::u32string frameTitle() const override { return U"Drive " + U8(path.substr(0, 1)) + U" - Details View - " + U8(path); }
    void load() {
        items.clear();
        winFs().list(path, items);
        std::sort(items.begin(), items.end(), [](const os2cmd::FsEntry& a, const os2cmd::FsEntry& b) {
            if (a.dir != b.dir) return a.dir;
            return os2cmd::upper(a.name) < os2cmd::upper(b.name);
        });
        if (path.size() > 3) {
            os2cmd::FsEntry up;
            up.name = "..";
            up.dir = true;
            items.insert(items.begin(), up);
        }
        lv.n = (int)items.size();
        stale = false;
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        cv = &c;
        if (stale) load();
        lv.n = (int)items.size();
        lv.draw(c, cl, active);
        int hdr = lv.rh + c.S(2);
        c.clip(cl.x, cl.y + hdr, cl.w, cl.h - hdr);
        for (int j = 0; j < lv.rows + 1 && lv.top + j < lv.n; ++j)
            drawIcon(c, items[lv.top + j].dir ? IC_DIR : IC_FILE, cl.x + c.S(3), cl.y + hdr + j * lv.rh, std::min(lv.rh, c.S(16)));
        c.unclip();
    }
    void openSel(int how) {
        if (items.empty()) return;
        const os2cmd::FsEntry& e = items[std::clamp(lv.sel, 0, (int)items.size() - 1)];
        if (e.dir) {
            if (e.name == "..") return command(6);
            path = path.size() == 3 ? path + e.name : path + "\\" + e.name;
            lv.sel = lv.top = 0;
            stale = true;
            return;
        }
        std::string p = path.size() == 3 ? path + e.name : path + "\\" + e.name;
        if (how == 3) {
            X.A.openWithShell(toW(U8(p)));
            return;
        }
        std::wstring err;
        if (!X.A.open(toW(U8(p)), 0, err)) {
            tell(U"Drives", U"The file could not be opened.\n" + fromW(err));
            return;
        }
        X.open(how == 2 ? "epm" : "sysedit", 0);
    }
    void command(int id) override {
        switch (id) {
            case 1: openSel(1); break;
            case 2: openSel(2); break;
            case 3: openSel(3); break;
            case 4: X.open("os2win:" + path, 0); break;
            case 5: stale = true; break;
            case 6:
                if (path.size() > 3) {
                    std::string leaf = path.substr(path.find_last_of('\\') + 1);
                    size_t s = path.find_last_of('\\');
                    path = s <= 2 ? path.substr(0, 3) : path.substr(0, s);
                    load();
                    for (int i = 0; i < (int)items.size(); ++i)
                        if (items[i].name == leaf) lv.sel = i;
                }
                break;
            case 9: wantClose = true; break;
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl || k.alt) return false;
        if (k.vk == VK_RETURN) return command(1), true;
        if (k.vk == VK_BACK) return command(6), true;
        if (k.vk == VK_F5) return command(5), true;
        return lv.key(k);
    }
    bool ch(char32_t c) override {  // a letter jumps to the next name starting with it
        if (c <= U' ' || items.empty()) return false;
        char32_t u = c >= U'a' && c <= U'z' ? c - 32 : c;
        int n = (int)items.size();
        for (int q = 1; q <= n; ++q) {
            int i = (lv.sel + q) % n;
            std::u32string nm = U8(items[i].name);
            char32_t f = nm.empty() ? 0 : (nm[0] >= U'a' && nm[0] <= U'z' ? nm[0] - 32 : nm[0]);
            if (f == u) {
                lv.sel = i;
                return true;
            }
        }
        return true;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (lv.mouse(cv, x, y, ev) == 2) command(1);
    }
    void wheel(int n) override { lv.wheel(n); }
};

// ================================================================ System Setup: the clock and the colour palette
struct ClockWin : Applet {
    explicit ClockWin(Ctx& x) : Applet(x) {
        title = U"System Clock";
        kind = "clock";
        icon = IC_CLOCK;
        hasMenu = false;
        r = {-1, -1, 240, 270};
        minW = 120;
        minH = 140;
    }
    void paint(Canvas& c, PmRect cl, bool) override {
        SYSTEMTIME t;
        GetLocalTime(&t);
        int fh = c.fontHeight(PMF_SYSTEM) + c.S(6);
        int size = std::min(cl.w, cl.h - fh) - c.S(16);
        int cx = cl.x + cl.w / 2, cy = cl.y + c.S(8) + size / 2, rad = size / 2;
        // the face: hour marks
        for (int i = 0; i < 60; ++i) {
            double a = i * 3.14159265 / 30;
            int len = i % 5 ? c.S(2) : c.S(7);
            int x0 = cx + (int)(std::sin(a) * rad), y0 = cy - (int)(std::cos(a) * rad);
            int x1 = cx + (int)(std::sin(a) * (rad - len)), y1 = cy - (int)(std::cos(a) * (rad - len));
            c.line(x0, y0, x1, y1, i % 5 ? PM_GRAY : PM_BLACK);
            if (!(i % 15)) c.line(x0 + 1, y0, x1 + 1, y1, PM_BLACK);
        }
        auto hand = [&](double frac, double len, int thick, uint32_t col) {
            double a = frac * 2 * 3.14159265;
            int x1 = cx + (int)(std::sin(a) * rad * len), y1 = cy - (int)(std::cos(a) * rad * len);
            for (int d = -thick / 2; d <= thick / 2; ++d) {
                c.line(cx + d, cy, x1 + d, y1, col);
                c.line(cx, cy + d, x1, y1 + d, col);
            }
        };
        hand(((t.wHour % 12) + t.wMinute / 60.0) / 12.0, 0.55, c.S(4), PM_BLACK);
        hand((t.wMinute + t.wSecond / 60.0) / 60.0, 0.8, c.S(3), PM_BLACK);
        hand(t.wSecond / 60.0, 0.85, 1, 0xC00000);
        c.fill(cx - c.S(2), cy - c.S(2), c.S(5), c.S(5), PM_BLACK);
        c.textCentered(cl.x, cl.y + cl.h - fh, cl.w, U8(longDate(today())), PMF_SYSTEM, PM_BLACK);
    }
};

struct PaletteWin : Applet {
    std::vector<std::pair<PmRect, uint32_t>> swatches;
    static const std::vector<uint32_t>& colors() {
        static const std::vector<uint32_t> v = {0x408080, 0x008080, 0x000080, 0x004080, 0x800080, 0x800000, 0x808000, 0x008000,
                                                0x404040, 0x808080, 0xC0C0C0, 0xFFFFFF, 0x000000, 0x80A0C0, 0xC0A080, 0x306030};
        return v;
    }
    explicit PaletteWin(Ctx& x) : Applet(x) {
        title = U"Color Palette";
        kind = "palette";
        icon = IC_PALETTE;
        hasMenu = false;
        r = {-1, -1, 320, 250};
    }
    uint32_t clientColor() const override { return PM_PALEGRAY; }
    void paint(Canvas& c, PmRect cl, bool) override {
        c.text(cl.x + c.S(10), cl.y + c.S(8), U"Click a colour for the desktop:", PMF_SYSTEM, PM_BLACK);
        swatches.clear();
        int s = c.S(48), g = c.S(10), x0 = cl.x + c.S(14), y0 = cl.y + c.S(32);
        for (int i = 0; i < (int)colors().size(); ++i) {
            PmRect q{x0 + (i % 4) * (s + g), y0 + (i / 4) * (s / 2 + g), s, s / 2};
            c.fill(q.x, q.y, q.w, q.h, colors()[i]);
            c.bevel(q.x - 1, q.y - 1, q.w + 2, q.h + 2, false, 1);
            if (colors()[i] == X.desk.color) c.frame(q.x - 3, q.y - 3, q.w + 6, q.h + 6, PM_BLACK, 2);
            swatches.push_back({q, colors()[i]});
        }
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN) return;
        for (auto& q : swatches)
            if (q.first.in(x, y)) {
                X.desk.color = q.second;
                X.A.setOpt("os2desk.color", (int)q.second);
            }
    }
    bool key(const Key& k) override {
        auto& v = colors();
        int i = 0;
        for (int j = 0; j < (int)v.size(); ++j)
            if (v[j] == X.desk.color) i = j;
        int n = (int)v.size();
        if (k.vk == VK_RIGHT) i = (i + 1) % n;
        else if (k.vk == VK_LEFT) i = (i + n - 1) % n;
        else if (k.vk == VK_DOWN) i = (i + 4) % n;
        else if (k.vk == VK_UP) i = (i + n - 4) % n;
        else return false;
        X.desk.color = v[i];
        X.A.setOpt("os2desk.color", (int)v[i]);
        return true;
    }
};

// ================================================================ Help
// One topic per window kind, written the way OS/2's help panels were: what it is for, how to use
// it, then its keys. "## " starts a heading; a blank line separates paragraphs.
struct HelpTopic {
    const char* kind;
    const char32_t* title;
    const char32_t* text;
};
const std::vector<HelpTopic>& helpTopics() {
    static const std::vector<HelpTopic> v = {
        {"desktop", U"Using the Desktop",
         U"The desktop holds icons for the things you use most and the windows you have open. "
         U"Double-click an icon, or select it with the arrow keys and press Enter, to open it.\n\n"
         U"## Windows\n"
         U"Drag a window by its title bar to move it, and by its border to size it. The buttons at the right of the "
         U"title bar minimize and maximize it; a minimized window waits as an icon along the bottom of the desktop. "
         U"Click the box at the left of the title bar for the system menu, or double-click it to close the window.\n\n"
         U"## Keys\n"
         U"F1  help for the window you are in\n"
         U"Ctrl+W  the Window List: every open window\n"
         U"Ctrl+Tab  the next window      Ctrl+Shift+Tab  the previous one\n"
         U"Alt+Space  the system menu      Alt+F7 / Alt+F8  move / size with the arrow keys\n"
         U"Alt+F9  minimize      Alt+F10  maximize      Alt+F5  restore\n"
         U"F10  the menu bar      Alt+letter  a menu      F3 or Alt+F4  close the window\n"
         U"Right-click the desktop for its menu.\n\n"
         U"OS/2 used Ctrl+Esc for the Window List and Alt+Esc for the next window. Windows keeps those keys for "
         U"itself, so Ctrl+W and Ctrl+Tab do the same here."},
        {"folder", U"Productivity Folder",
         U"The Productivity folder holds the small programs (applets) that came with OS/2 2.1. Double-click an "
         U"icon, or select it and press Enter, to open that applet. Typing a letter selects the next icon whose "
         U"name starts with it.\n\n"
         U"## The applets\n"
         U"Planning: Daily Planner, Monthly Planner, Calendar, Activities List, Planner Archive, To-Do List, "
         U"To-Do List Archive and Alarms.\n"
         U"Notes: Notepad and Sticky Pad.\n"
         U"Data: Database, Spreadsheet and PM Chart.\n"
         U"Tools: Calculator, Seek and Scan Files, Pulse, Clipboard Viewer and Tune Editor.\n"
         U"System Editor and Enhanced Editor switch RetroWrite to those looks, with your document.\n\n"
         U"Everything the applets keep is saved as you go, in %APPDATA%\\RetroWrite\\Productivity.\n\n"
         U"## Keys\n"
         U"Arrows  select an icon      Enter  open it      a letter  the next icon with that letter"},
        {"daily", U"Daily Planner",
         U"The Daily Planner keeps your appointments and notes one day at a time. Each entry has a start and end "
         U"time (or none, for a note about the whole day), a description, an optional symbol, and can sound an "
         U"alarm at its start time.\n\n"
         U"## Adding and changing entries\n"
         U"Press Ins (or choose Add from the Entry menu) and fill in the times and description. Times can be typed "
         U"as 9:30a, 2p or 14:00. An entry that overlaps another one is still added; the status line tells you.\n"
         U"Press Enter to change the selected entry, Del to delete it, and Space to mark it completed: it stays in "
         U"the planner, struck through. Copy to date puts a copy on another day.\n\n"
         U"## Other days\n"
         U"Left and Right go to the previous and next day, T to today, Ctrl+G to any date. The View menu opens the "
         U"Monthly Planner, the Calendar and the Activities List.\n\n"
         U"## The archive\n"
         U"Archive entries before today (Archive menu) moves past days into the Planner Archive, where they can be "
         U"looked at or restored.\n\n"
         U"## Keys\n"
         U"Ins  add      Enter  change      Del  delete      Space  completed\n"
         U"Left / Right  previous / next day      T  today      Ctrl+G  go to a date"},
        {"monthly", U"Monthly Planner",
         U"The Monthly Planner shows a month at a time, with each day's Daily Planner entries written in its box.\n\n"
         U"## Keys\n"
         U"Arrows  move a day or a week      PgUp / PgDn  previous / next month      T  today\n"
         U"Enter or double-click  that day in the Daily Planner      Ins  add an entry on the selected day"},
        {"calendar", U"Calendar",
         U"The Calendar shows a whole year. Days that have Daily Planner entries are in bold red; today has a red "
         U"box.\n\n"
         U"## Keys\n"
         U"Arrows  a day or a week      PgUp / PgDn  a month      Ctrl+PgUp / Ctrl+PgDn  a year\n"
         U"T  today      Enter or double-click  that day in the Daily Planner"},
        {"activities", U"Activities List",
         U"The Activities List shows every Daily Planner entry in date order, from today on (or all of them, "
         U"from the View menu), so you can see what is coming up.\n\n"
         U"## Keys\n"
         U"Enter or double-click  that day in the Daily Planner      Ctrl+F  find      F7  find next"},
        {"planarch", U"Planner Archive",
         U"The Planner Archive keeps the entries the Daily Planner moved out of its past days.\n\n"
         U"## Keys\n"
         U"Enter  restore the entry to the Daily Planner      Del  delete it      Ctrl+F  find"},
        {"todo", U"To-Do List",
         U"The To-Do List keeps the things you have to do, each with a priority from 1 (highest) to 9 and an "
         U"optional due date. Tasks past their due date show in red, tasks due today in blue.\n\n"
         U"## Using it\n"
         U"Press Ins to add a task, Enter to change it, Del to delete it. When it is done, press Space: it moves "
         U"to the To-Do List Archive with the date you finished it. The View menu sorts the list by priority, due "
         U"date or task; Copy list to document puts the list into your RetroWrite document.\n\n"
         U"## Keys\n"
         U"Ins  add      Enter  change      Del  delete      Space  completed"},
        {"todoarch", U"To-Do List Archive",
         U"The To-Do List Archive lists the tasks you have completed, newest first, with the date each was done.\n\n"
         U"## Keys\n"
         U"Enter  put the task back on the To-Do List      Del  delete it"},
        {"alarms", U"Alarms",
         U"Alarms shows the time and sounds alarms. Each alarm has a time, a message and how often it repeats: "
         U"once, daily, on weekdays, weekly, monthly or yearly (the date sets the first day, and the weekday or "
         U"day of the month it repeats on).\n\n"
         U"When an alarm goes off, a message appears and the speaker beeps. Snooze sets it again in five minutes. "
         U"Daily Planner entries marked with an alarm go off at their start time the same way.\n\n"
         U"Alarms go off while RetroWrite is showing this look, with or without the Alarms window open.\n\n"
         U"## Keys\n"
         U"Ins  add      Enter  change      Del  delete      Space  turn the alarm on or off"},
        {"notepad", U"Notepad",
         U"The Notepad is a pad of pages for notes. Type on the page; everything is saved as you type.\n\n"
         U"## Pages\n"
         U"Ctrl+PgDn and Ctrl+PgUp turn the pages, as do the arrows at the bottom corners. Turning past the last "
         U"page starts a new one. The Page menu adds, deletes and goes to pages, and copies a page into your "
         U"RetroWrite document.\n\n"
         U"## Keys\n"
         U"Ctrl+PgDn / Ctrl+PgUp  next / previous page      Ctrl+N  new page      Ctrl+F  find\n"
         U"Shift+arrows  select      Shift+Del  cut      Ctrl+Ins  copy      Shift+Ins  paste"},
        {"note", U"Sticky Pad Notes",
         U"A sticky note stays on the desktop until you throw it away - it is there again the next time you open "
         U"this look. Type on it; drag it by its title bar; size it by its border.\n\n"
         U"The Note menu changes its colour, copies it into your RetroWrite document, or throws it away."},
        {"sticky", U"Sticky Pad",
         U"Opening the Sticky Pad tears off a new note and puts it on the desktop. Type your note on it. Notes "
         U"stay on the desktop until you throw them away (Note menu)."},
        {"database", U"Database",
         U"The Database is a card file: a list of names on the left and the selected card on the right. Each "
         U"card has up to eight fields, which you can rename (Fields menu) - it starts as an address book.\n\n"
         U"## Using it\n"
         U"Press Ins to add a card and Enter to change one; Del deletes it. Typing a letter jumps to the next "
         U"card starting with it. Find looks for text on any card; Sort orders the cards by any field.\n"
         U"Copy card to document puts the card into your RetroWrite document as an address; Copy phone number "
         U"puts the number on the clipboard. The File menu keeps several databases (.DB files) and exports one "
         U"as a CSV file for a mail merge.\n\n"
         U"## Keys\n"
         U"Ins  add      Enter  change      Del  delete      Ctrl+F  find      F7  find next"},
        {"sheet", U"Spreadsheet",
         U"The Spreadsheet is a worksheet of cells. Type a number, a label, or a formula that starts with =.\n\n"
         U"## Formulas\n"
         U"=B2*C2      =SUM(B2:B9)      =AVG(B2:B9)      =MAX(B2:B9)      =MIN(B2:B9)\n"
         U"While you type a formula, the arrow keys point at cells and put their address into it.\n\n"
         U"## Using it\n"
         U"Shift+arrows select a range. The Edit menu cuts, copies, pastes, clears and inserts or deletes rows and "
         U"columns; Format sets how numbers look and how wide the columns are. Chart draws the selection in PM "
         U"Chart. Files are saved as Lotus 1-2-3 .WK1 worksheets, which the 1-2-3 and Quattro looks open too.\n\n"
         U"## Keys\n"
         U"Arrows  move      Home  A1      F2  edit the cell      Del  clear      Esc  cancel typing\n"
         U"Ctrl+S  save      Shift+Del / Ctrl+Ins / Shift+Ins  cut / copy / paste"},
        {"chart", U"PM Chart",
         U"PM Chart draws a chart of a small table of data: the first column labels the categories and the first "
         U"row names the series.\n\n"
         U"Press Tab to show the data under the chart and change it; the chart follows. The Type menu chooses "
         U"bar, line, stacked bar, pie or XY charts; Options sets the titles, grid lines and colour. From the "
         U"Spreadsheet, Chart draws the cells you selected.\n\n"
         U"## Keys\n"
         U"Tab  show or hide the data"},
        {"calc", U"Calculator",
         U"The Calculator works like a desk calculator with a paper tape. Click its keys or type them.\n\n"
         U"The tape on the right prints each number with what was done to it: x for times, * for a total. "
         U"The Tape menu clears it, prints a total, or copies the whole tape into your RetroWrite document.\n\n"
         U"## Keys\n"
         U"0-9 .  digits      + - * /  operations      Enter or =  equals\n"
         U"Esc  clear (C)      Del  clear the entry (CE)      Backspace  the last digit\n"
         U"%  percent      N  change the sign      S  square root      T  total on the tape\n"
         U"M  memory plus      Shift+M  memory minus      R  memory recall      Z  memory clear\n"
         U"Ctrl+Ins  copy the display      Shift+Ins  paste a number"},
        {"seek", U"Seek and Scan Files",
         U"Seek and Scan Files searches your disks for files by name - and, if you give it text, for files that "
         U"contain the text, showing each line where it is found.\n\n"
         U"## Searching\n"
         U"File name accepts wildcards: *.TXT, REPORT?.DOC, or several separated by ; (*.TXT;*.INI). Search in "
         U"takes drives and folders separated by ; (C:\\;D:\\DOCS). The search runs while you keep working; "
         U"Esc stops it.\n\n"
         U"## Using what it finds\n"
         U"Enter opens the selected file at that line in the System Editor; the Selected menu opens it in the "
         U"Enhanced Editor or the program Windows uses for it, copies its name, or copies the whole list into "
         U"your RetroWrite document.\n\n"
         U"## Keys\n"
         U"Ctrl+N  new search      Esc  stop      Enter  open in the System Editor"},
        {"pulse", U"Pulse",
         U"Pulse graphs how busy the processor is, newest on the right. The title bar shows the current load. "
         U"Options turns the filled graph on or off."},
        {"clip", U"Clipboard Viewer",
         U"The Clipboard Viewer shows the text on the clipboard and follows it as it changes. The Edit menu "
         U"copies part of it, pastes it into your RetroWrite document, or clears the clipboard."},
        {"tune", U"Tune Editor",
         U"The Tune Editor writes short tunes on a staff and plays them through the speaker.\n\n"
         U"## Writing a tune\n"
         U"Type a letter A-G to add that note after the selected one, in the length shown at the bottom (1 whole, "
         U"2 half, 4 quarter, 8 eighth, 6 sixteenth). Up and Down raise and lower the selected note a half step "
         U"(with Shift, an octave). R adds a rest. Tunes are saved as .TUN files.\n\n"
         U"## Keys\n"
         U"A-G  add a note      R  rest      Up / Down  pitch      Left / Right  select\n"
         U"1 2 4 8 6  note length      Del  delete the note      Space  play / stop"},
        {"os2system", U"OS/2 System Folder",
         U"The OS/2 System folder holds the parts of the system: Command Prompts (OS/2 and DOS windows), the "
         U"Productivity folder of applets, System Setup (the clock and the desktop colours) and Drives (your disks).\n\n"
         U"## Keys\n"
         U"Arrows  select      Enter  open      a letter  the next object with that letter"},
        {"cmdprompts", U"Command Prompts",
         U"Command Prompts holds the command-line sessions: an OS/2 window, OS/2 full screen, a DOS window and DOS "
         U"full screen. Each opens a new session; several can be open at once."},
        {"os2win", U"OS/2 Window",
         U"An OS/2 window is a command prompt: type a command and press Enter. The prompt shows the current "
         U"directory, [C:\\]. The commands work on your real disks.\n\n"
         U"## Commands\n"
         U"Built in, as in OS/2's CMD.EXE: CD, DIR, COPY, MOVE, DEL, REN, MD, RD, TYPE, VOL, VER, DATE, TIME, ECHO, "
         U"SET, PATH, PROMPT, CLS, HELP and EXIT. Type HELP for the list and HELP DIR for one command. A drive letter "
         U"and colon (D:) changes drives; > and >> send a command's output to a file.\n"
         U"E file edits the file in the System Editor, EPM file in the Enhanced Editor. START program runs a Windows "
         U"program; START WP51 (any look's name) switches RetroWrite to that look. Any other command is run by "
         U"Windows' own command processor and its output appears here; programs that need a keyboard of their own "
         U"cannot be used.\n\n"
         U"## Keys\n"
         U"Enter  run the command      Esc  clear the line\n"
         U"Up / Down  earlier commands      F3  the rest of the last command\n"
         U"Left / Right / Home / End  move in the line      Ins  insert or overtype\n"
         U"PgUp / PgDn  look back at earlier output\n"
         U"Ctrl+C  stop a running program      EXIT  close the window"},
        {"doswin", U"DOS Window",
         U"A DOS window is the command prompt of a DOS session, with the C:\\> prompt. It has the same commands as "
         U"an OS/2 window; EDIT file edits the file in the MS-DOS Editor look.\n\n"
         U"## Keys\n"
         U"Enter  run the command      Esc  clear the line      F3  the last command again\n"
         U"Up / Down  earlier commands      PgUp / PgDn  earlier output      EXIT  close"},
        {"drives", U"Drives",
         U"Drives holds an object for each of your disks. Open one to see its files and directories."},
        {"drive", U"Drive - Details View",
         U"The details view lists a directory: its subdirectories first, then its files, with their sizes, dates "
         U"and times.\n\n"
         U"Enter opens a directory, or opens a file in the System Editor (File menu: the Enhanced Editor, or the "
         U"program Windows uses for it). Command prompt here opens an OS/2 window in this directory.\n\n"
         U"## Keys\n"
         U"Enter  open      Backspace  up one level      F5  refresh      a letter  jump to a name"},
        {"setup", U"System Setup",
         U"System Setup holds the System Clock, the Color Palette for the desktop, and RetroWrite's own settings "
         U"and looks."},
        {"clock", U"System Clock",
         U"The System Clock shows the time with hands, and today's date."},
        {"palette", U"Color Palette",
         U"Click a colour (or use the arrow keys) to change the desktop's colour. The choice is kept."},
        {"info", U"Information",
         U"The Information folder holds Start Here, the Command Reference, the Master Help Index (the help for every "
         U"part of this desktop) and RetroWrite Help (every look)."},
        {"starthere", U"Start Here",
         U"Welcome to the OS/2 2.1 desktop. Everything on it is an object: double-click one to open it.\n\n"
         U"Open OS/2 System for the Command Prompts, the Productivity applets, System Setup and your Drives. "
         U"Information holds the help. Windows can be moved, sized, minimized and maximized; Ctrl+W lists the open "
         U"windows, and F1 is help for the one in front.\n\n"
         U"To work on a document, open the System Editor or the Enhanced Editor from the Productivity folder, or type "
         U"E or EPM and a file name at a command prompt. Ctrl+Shift+L picks any other RetroWrite look."},
        {"cmdref", U"Command Reference",
         U"## Directories\n"
         U"CD [path]  show or change the directory (CD.. goes up, D: changes drives)\n"
         U"MD path  make a directory      RD path  remove an empty one\n"
         U"DIR [path] [/W] [/B]  list files (/W wide, /B names only)\n\n"
         U"## Files\n"
         U"COPY from [to]  copy files      MOVE from to  move them\n"
         U"DEL name  delete files (asks first for *.*)      REN name newname  rename\n"
         U"TYPE file  show a text file      command > file  output into a file\n\n"
         U"## The session\n"
         U"CLS  clear the screen      EXIT  close the window\n"
         U"VER  the OS/2 version      VOL  a disk's label      DATE / TIME\n"
         U"SET name=value  environment      PATH  where programs are found\n"
         U"PROMPT text  the prompt ($p directory, $g >, $i help line)\n"
         U"HELP [command]  syntax      HELP ON / OFF  the help line\n\n"
         U"## Programs\n"
         U"E file  System Editor      EPM file  Enhanced Editor      EDIT file  MS-DOS Editor (DOS)\n"
         U"START program  run a Windows program, or START a look's name (START WP51)\n"
         U"Anything else is run by Windows' command processor."},
        {"shredder", U"Shredder",
         U"In OS/2 you dragged objects onto the Shredder to delete them. Here the desktop's objects are part of "
         U"RetroWrite, so the Shredder only stands guard; delete files at a command prompt with DEL."},
        {"help", U"Using Help",
         U"Press F1 in any window for help with it. The help window shows one topic at a time; the Index lists "
         U"them all. Back returns to the topic you came from. Copy to document puts the topic's text into your "
         U"RetroWrite document.\n\n"
         U"## Keys\n"
         U"Up / Down / PgUp / PgDn  scroll      I  the index      Backspace  back      Esc or F3  close"},
    };
    return v;
}
int helpIndexOf(const std::string& kind0) {
    std::string kind = kind0.compare(0, 6, "drive:") == 0 ? "drive" : kind0;
    if (kind == "os2full") kind = "os2win";
    if (kind == "dosfull") kind = "doswin";
    const auto& v = helpTopics();
    for (int i = 0; i < (int)v.size(); ++i)
        if (kind == v[i].kind) return i;
    return 0;
}

struct HelpWin : Applet {
    int topic = 0;
    bool index = false;
    std::vector<int> back;
    int top = 0, lines = 0, rows = 1;
    int jumpKeys = 0;  // scroll to the "Keys" heading at the next paint
    ListView lv;
    Canvas* cv = nullptr;
    ButtonBar bar;
    explicit HelpWin(Ctx& x) : Applet(x) {
        kind = "help";
        icon = IC_DOC;
        r = {-1, -1, 520, 400};
        hasMenu = false;
        bar.b = {{U"Index", 1, {}}, {U"Back", 2, {}}, {U"Copy to document", 3, {}}, {U"Close", 4, {}}};
        lv.header = false;
        lv.cols = {{U"", 500}};
        lv.cell = [](int row, int) -> std::u32string { return helpTopics()[row].title; };
    }
    std::u32string frameTitle() const override {
        return index ? U"Help Index" : U"Help for " + std::u32string(helpTopics()[topic].title);
    }
    void show(int t, bool keys) {
        if (!index && t != topic) back.push_back(topic);
        topic = std::clamp(t, 0, (int)helpTopics().size() - 1);
        index = false;
        top = 0;
        jumpKeys = keys ? 1 : 0;
    }
    // the topic laid out to the width: (font, text) per line
    std::vector<std::pair<int, std::u32string>> layout(Canvas& c, int width) {
        std::vector<std::pair<int, std::u32string>> out;
        std::u32string t = helpTopics()[topic].text;
        size_t a = 0;
        while (a <= t.size()) {
            size_t e = t.find(U'\n', a);
            std::u32string para = t.substr(a, e == std::u32string::npos ? std::u32string::npos : e - a);
            int font = PMF_SYSTEM;
            if (para.compare(0, 3, U"## ") == 0) {
                font = PMF_SYSTEM_BOLD;
                para = para.substr(3);
            }
            if (para.empty()) out.push_back({font, U""});
            while (!para.empty()) {  // wrap at spaces
                size_t fit = para.size();
                while (fit > 0 && c.textWidth(para.substr(0, fit), font) > width) {
                    size_t sp = para.rfind(U' ', fit - 1);
                    fit = sp == std::u32string::npos || sp == 0 ? fit - 1 : sp;
                }
                if (fit == 0) fit = 1;
                out.push_back({font, para.substr(0, fit)});
                para = para.substr(fit);
                while (!para.empty() && para[0] == U' ') para.erase(0, 1);
            }
            if (e == std::u32string::npos) break;
            a = e + 1;
        }
        return out;
    }
    void paint(Canvas& c, PmRect cl, bool active) override {
        cv = &c;
        int bh = bar.height(c);
        bar.draw(c, {cl.x, cl.y, cl.w, bh});
        PmRect body{cl.x, cl.y + bh, cl.w, cl.h - bh};
        if (index) {
            lv.n = (int)helpTopics().size();
            lv.draw(c, body, active);
            return;
        }
        int pad = c.S(12), lh = c.fontHeight(PMF_SYSTEM) + c.S(2);
        auto L = layout(c, body.w - 2 * pad - c.S(16));
        lines = (int)L.size();
        rows = std::max(1, (body.h - 2 * pad) / lh);
        if (jumpKeys) {
            for (int i = 0; i < lines; ++i)
                if (L[i].first == PMF_SYSTEM_BOLD && L[i].second == U"Keys") top = i;
            jumpKeys = 0;
        }
        top = std::clamp(top, 0, std::max(0, lines - rows));
        c.clip(body.x, body.y, body.w - c.S(16), body.h);
        int y = body.y + pad;
        c.text(body.x + pad, y, helpTopics()[topic].title, c.createFont(L"Helvetica", 14, true, false, false), 0x000080);
        int th = c.fontHeight(c.createFont(L"Helvetica", 14, true, false, false)) + c.S(8);
        if (top == 0) y += th;
        else y = body.y + pad;
        for (int i = top; i < lines && y < body.y + body.h; ++i) {
            uint32_t col = L[i].first == PMF_SYSTEM_BOLD ? 0x000080 : PM_BLACK;
            if (L[i].first == PMF_SYSTEM_BOLD) y += c.S(4);
            c.text(body.x + pad, y, L[i].second, L[i].first, col);
            y += lh;
        }
        c.unclip();
        PmScroll vs;
        vs.vertical = true;
        vs.r = {body.x + body.w - c.S(16), body.y, c.S(16), body.h};
        vs.range = std::max(1, lines);
        vs.page = rows;
        vs.pos = top;
        pmDrawScroll(c, vs);
    }
    void command(int id) override {
        switch (id) {
            case 1:
                index = true;
                lv.sel = topic;
                break;
            case 2:
                if (index) index = false;
                else if (!back.empty()) {
                    topic = back.back();
                    back.pop_back();
                    top = 0;
                }
                break;
            case 3: {
                std::u32string t = std::u32string(helpTopics()[topic].title) + U"\n\n";
                for (char32_t ch : std::u32string(helpTopics()[topic].text)) t += ch;
                std::u32string o;
                size_t a = 0;  // drop the "## " heading marks
                while (a < t.size()) {
                    if (t.compare(a, 3, U"## ") == 0 && (a == 0 || t[a - 1] == U'\n')) a += 3;
                    o += t[a++];
                }
                toDocument(o);
                break;
            }
            case 4: wantClose = true; break;
        }
    }
    bool key(const Key& k) override {
        if (k.ctrl || k.alt) return false;
        if (index) {
            if (k.vk == VK_RETURN) {
                show(lv.sel, false);
                return true;
            }
            if (k.vk == VK_ESCAPE || k.vk == VK_BACK) {
                index = false;
                return true;
            }
            return lv.key(k);
        }
        switch (k.vk) {
            case VK_UP: top = std::max(0, top - 1); return true;
            case VK_DOWN: top = std::min(std::max(0, lines - rows), top + 1); return true;
            case VK_PRIOR: top = std::max(0, top - rows); return true;
            case VK_NEXT: top = std::min(std::max(0, lines - rows), top + rows); return true;
            case VK_HOME: top = 0; return true;
            case VK_END: top = std::max(0, lines - rows); return true;
            case VK_BACK: command(2); return true;
            case VK_ESCAPE: wantClose = true; return true;
        }
        return false;
    }
    bool ch(char32_t c) override {
        if (!index && (c == U'i' || c == U'I')) {
            command(1);
            return true;
        }
        if (index) {  // a letter jumps to the next topic starting with it
            char32_t u = c >= U'a' && c <= U'z' ? c - 32 : c;
            int n = (int)helpTopics().size();
            for (int q = 1; q <= n; ++q) {
                int i = (lv.sel + q) % n;
                if (helpTopics()[i].title[0] == u) {
                    lv.sel = i;
                    return true;
                }
            }
        }
        return false;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev == ME_DOWN || ev == ME_DBL)
            if (int b = bar.hit(x, y)) {
                command(b);
                return;
            }
        if (index && lv.mouse(cv, x, y, ev) == 2) show(lv.sel, false);
    }
    void wheel(int n) override {
        if (index) lv.wheel(n);
        else top = std::clamp(top + n, 0, std::max(0, lines - rows));
    }
};

// the Help menu every applet ends with
enum { H_INDEX = 9001, H_GENERAL, H_KEYS, H_USING, H_ABOUT };
PmMenu helpMenu() {
    return {U"~Help", {{U"Help ~index", H_INDEX}, {U"~General help", H_GENERAL, U"F1"}, {U"~Keys help", H_KEYS},
                       {U"~Using help", H_USING}, {U"", 0, U"", true}, {U"~Product information", H_ABOUT}}};
}

// ================================================================ the look
class Productivity : public Theme {
public:
    Productivity(App& a, bool wpsDesktop) : A(a), X{a, st, desk, nullptr, nullptr}, wps(wpsDesktop) {
        st.load();
        X.open = [this](const std::string& k, int arg) { open(k, arg); };
        desk.drawIcon = drawIcon;
        desk.color = (uint32_t)A.opt("os2desk.color", (int)PM_DESKTOP);
        if (wps)  // the OS/2 2.1 desktop as it came: OS/2 System, Information, the Master Help Index, the Shredder
            desk.icons = {{U"OS/2 System", IC_FOLDER, 24, 20, [this] { open("os2system", 0); }},
                          {U"Information", IC_INFO, 24, 100, [this] { open("info", 0); }},
                          {U"Master Help Index", IC_BOOK, 24, 180, [this] { open("helpindex", 0); }},
                          {U"OS/2 Window", IC_OS2WIN, 24, 260, [this] { open("os2win", 0); }},
                          {U"Shredder", IC_SHREDDER, 24, 340, [this] { open("shredder", 0); }},
                          {U"Looks", IC_LOOKS, 24, 420, [this] { A.openLookPicker(); }},
                          {U"Games", IC_FOLDER, 120, 20, [this] { open("games", 0); }}};
        else
            desk.icons = {{U"Productivity", IC_FOLDER, 24, 20, [this] { open("folder", 0); }},
                          {U"Daily Planner", IC_DAILY, 24, 100, [this] { open("daily", 0); }},
                          {U"To-Do List", IC_TODO, 24, 180, [this] { open("todo", 0); }},
                          {U"System Editor", IC_SYSEDIT, 24, 260, [this] { open("sysedit", 0); }},
                          {U"Looks", IC_LOOKS, 24, 340, [this] { A.openLookPicker(); }}};
        desk.deskMenu = {{U"~Window list", 1, U"Ctrl+W"}, {U"~Help", 5, U"F1"}, {U"", 0, U"", true}, {U"~Productivity", 2},
                         {U"~OS/2 Window", 6}, {U"OS/2 ~System", 7},
                         {U"RetroWrite ~looks...", 3, U"Ctrl+Shift+L"}, {U"RetroWrite ~settings...", 4, U"Ctrl+Shift+O"}};
        desk.onCommand = [this](PmWin* w, int id) {
            if (id < H_INDEX || id > H_ABOUT) return false;
            if (id == H_ABOUT) {
                w->dlg = msgBox(U"Product Information", wps ? U"OS/2 2.1 Workplace Shell, in RetroWrite\n\nA re-creation of IBM's OS/2 2.1 desktop."
                                                        : U"OS/2 2.1 Productivity applets, in RetroWrite"
                                                          U"\n\nA re-creation of the applets in IBM's OS/2 2.1 Productivity folder.");
                return true;
            }
            if (id == H_INDEX) {
                help(false);
                if (PmWin* h = desk.find("help")) static_cast<HelpWin*>(h)->command(1);
                return true;
            }
            if (id == H_USING) {
                openHelp(helpIndexOf("help"), false);
                return true;
            }
            help(id == H_KEYS);
            return true;
        };
        desk.deskCommand = [this](int id) {
            if (id == 1) desk.windowList();
            else if (id == 2) open("folder", 0);
            else if (id == 3) A.openLookPicker();
            else if (id == 4) A.openSettings();
            else if (id == 5) openHelp(helpIndexOf("desktop"), false);
            else if (id == 6) open("os2win", 0);
            else if (id == 7) open("os2system", 0);
        };
        // the sticky notes stay on the desktop; the folder opens on top
        for (int i = 0; i < (int)st.stickies.size(); ++i) {
            auto sw = std::make_unique<StickyWin>(X, i);
            addHelpMenu(sw.get());
            desk.add(std::move(sw), true);
        }
        if (wps) open("starthere", 0);
        else open("folder", 0);
        SYSTEMTIME t;
        GetLocalTime(&t);
        lastMinute = (long long)today() * 10000 + nowMinute();
    }
    ~Productivity() override {
        for (auto& w : desk.wins) w->closed();
        desk.wins.clear();
    }
    const wchar_t* name() const override { return wps ? L"OS/2 Desktop" : L"OS/2 Productivity"; }
    bool idle() const override { return desk.idle(); }
    void onActivate() override {}

    void paint(Canvas& c) override {
        checkAlarms();
        if (!A.notice.empty()) {
            noticeText = A.notice;
            noticeUntil = GetTickCount() + 5000;
            A.notice.clear();
        }
        desk.statusText = GetTickCount() < noticeUntil ? noticeText
                                                       : U"F1: help   Double-click an icon to open it.   Ctrl+W: Window List   Ctrl+Tab: next window   F3: close";
        desk.paint(c);
    }
    void onKey(const Key& k) override {
        if (k.vk == VK_F1 && !k.ctrl && !k.alt && !k.shift && helpAllowed()) {
            help(false);
            return;
        }
        desk.key(k);
        afterEvent();
    }
    void onChar(char32_t c) override {
        desk.ch(c);
        afterEvent();
    }
    void onMouse(int x, int y, MouseEv ev) override {
        desk.mouse(x, y, ev);
        afterEvent();
    }
    void onWheel(int lines) override { desk.wheel(lines); }
    bool requestClose() override {
        for (auto& w : desk.wins) w->closed();
        return true;
    }

private:
    App& A;
    Store st;
    PmDesk desk;
    Ctx X;
    int pendingLook = -1;
    bool wps;
    long long lastMinute = 0;
    std::u32string noticeText;
    DWORD noticeUntil = 0;
    std::vector<std::u32string> alarmQueue;

    void afterEvent() {
        if (pendingLook >= 0) {
            int id = pendingLook;
            pendingLook = -1;
            A.switchTheme(id);  // this look is gone after this
        }
    }

    void open(const std::string& kind, int arg) {
        if (kind == "sysedit") {
            pendingLook = TH_OS2E;
            return;
        }
        if (kind == "epm") {
            pendingLook = TH_EPM;
            return;
        }
        if (kind == "dosedit") {
            pendingLook = TH_DOSEDIT;
            return;
        }
        if (kind.compare(0, 5, "look:") == 0) {
            pendingLook = atoi(kind.c_str() + 5);
            return;
        }
        if (kind == "settings") return A.openSettings();
        if (kind == "looks") return A.openLookPicker();
        if (kind == "rwhelp") return A.openHelp();
        if (kind == "helpindex") {
            openHelp(helpIndexOf("desktop"), false);
            if (PmWin* h = desk.find("help")) static_cast<HelpWin*>(h)->command(1);
            return;
        }
        if (kind == "starthere" || kind == "cmdref") return openHelp(helpIndexOf(kind), false);
        if (kind == "shredder") {
            desk.dlg = msgBox(U"Shredder", U"Drop objects here to delete them.\nHere the desktop's objects belong to RetroWrite,\n"
                                           U"so delete files at a command prompt with DEL.");
            return;
        }
        // command prompts: a new session each time
        if (kind == "os2win" || kind == "os2full" || kind == "doswin" || kind == "dosfull" || kind.compare(0, 7, "os2win:") == 0) {
            bool d = kind == "doswin" || kind == "dosfull";
            auto cw = std::make_unique<CmdWin>(X, d, kind == "os2full" || kind == "dosfull");
            if (kind.compare(0, 7, "os2win:") == 0) cw->startIn(kind.substr(7));
            desk.add(std::move(cw));
            return;
        }
        // the system folders
        static const std::map<std::string, std::pair<std::u32string, std::vector<FolderItem>>> folders = {
            {"os2system", {U"OS/2 System", {{U"Command Prompts", IC_FOLDER, "cmdprompts"}, {U"Productivity", IC_FOLDER, "folder"},
                                             {U"System Setup", IC_FOLDER, "setup"}, {U"Games", IC_FOLDER, "games"},
                                             {U"Drives", IC_DRIVE, "drives"}}}},
            {"games", {U"Games", {{U"Klondike Solitaire", IC_CARDS, "klondike"}, {U"Mahjongg Solitaire", IC_MAHJONGG, "mahjongg"},
                                  {U"OS/2 Chess", IC_CHESS, "chess"}, {U"Reversi", IC_REVERSI, "reversi"},
                                  {U"Scramble", IC_SCRAMBLE, "scramble"}}}},
            {"cmdprompts", {U"Command Prompts", {{U"OS/2 Window", IC_OS2WIN, "os2win"}, {U"OS/2 Full Screen", IC_OS2FULL, "os2full"},
                                                 {U"DOS Window", IC_DOSWIN, "doswin"}, {U"DOS Full Screen", IC_DOSFULL, "dosfull"}}}},
            {"setup", {U"System Setup", {{U"System Clock", IC_CLOCK, "clock"}, {U"Color Palette", IC_PALETTE, "palette"},
                                         {U"RetroWrite Settings", IC_LOOKS, "settings"}, {U"Looks", IC_LOOKS, "looks"}}}},
            {"info", {U"Information", {{U"Start Here", IC_BOOK, "starthere"}, {U"Command Reference", IC_BOOK, "cmdref"},
                                       {U"Master Help Index", IC_BOOK, "helpindex"}, {U"RetroWrite Help", IC_INFO, "rwhelp"}}}},
        };
        if (kind == "drives" && !desk.find("drives")) {
            std::vector<FolderItem> v;
            DWORD m = GetLogicalDrives();
            for (int i = 0; i < 26; ++i)
                if (m >> i & 1) {
                    char dl = (char)('A' + i);
                    wchar_t root[] = {(wchar_t)dl, L':', L'\\', 0};
                    UINT t = GetDriveTypeW(root);
                    if (t == DRIVE_NO_ROOT_DIR) continue;
                    v.push_back({U"Drive " + std::u32string(1, (char32_t)dl), IC_DRIVE, std::string("drive:") + dl});
                }
            auto fw = std::make_unique<FolderWin>(X, "drives", U"Drives", v, PmRect{-1, -1, 480, 240});
            desk.add(std::move(fw));
            return;
        }
        if (auto gw = makeOs2Game(kind)) {  // the Games folder (games.cpp)
            if (PmWin* have = desk.find(kind)) {
                desk.activate(have);
                return;
            }
            static const std::map<std::string, int> gameIcon = {{"klondike", IC_CARDS}, {"mahjongg", IC_MAHJONGG}, {"chess", IC_CHESS},
                                                                {"reversi", IC_REVERSI}, {"scramble", IC_SCRAMBLE}};
            gw->icon = gameIcon.at(kind);
            desk.add(std::move(gw));
            return;
        }
        auto fit = folders.find(kind);
        if (fit != folders.end() && !desk.find(kind)) {
            desk.add(std::make_unique<FolderWin>(X, kind, fit->second.first, fit->second.second, PmRect{-1, -1, 560, 260}));
            return;
        }
        if (kind.compare(0, 6, "drive:") == 0 && !desk.find(kind)) {
            auto dw = std::make_unique<DriveWin>(X, kind[6]);
            addHelpMenu(dw.get());
            desk.add(std::move(dw));
            return;
        }
        if (kind == "sticky") {
            Sticky s;
            int n = (int)st.stickies.size();
            PmRect d = desk.area();
            s.x = std::max(20, d.w - 220 - (n % 6) * 24);
            s.y = 30 + (n % 6) * 24;
            st.stickies.push_back(s);
            st.saveStickies();
            auto sw = std::make_unique<StickyWin>(X, (int)st.stickies.size() - 1);
            addHelpMenu(sw.get());
            desk.add(std::move(sw));
            return;
        }
        bool fresh = kind.compare(0, 6, "chart:") == 0;
        std::string k = fresh ? "chart" : kind;
        if (!fresh)
            if (PmWin* w = desk.find(k)) {
                desk.restore(w);
                if (arg) {
                    if (k == "daily") static_cast<DailyWin*>(w)->setDate(arg);
                    if (k == "monthly") static_cast<MonthlyWin*>(w)->sel = arg;
                    if (k == "calendar") static_cast<CalendarWin*>(w)->sel = arg;
                }
                return;
            }
        std::unique_ptr<PmWin> w;
        if (k == "folder") w = std::make_unique<FolderWin>(X);
        else if (k == "calc") w = std::make_unique<CalcWin>(X);
        else if (k == "notepad") w = std::make_unique<NotepadWin>(X);
        else if (k == "clip") w = std::make_unique<ClipWin>(X);
        else if (k == "daily") w = std::make_unique<DailyWin>(X, arg);
        else if (k == "monthly") w = std::make_unique<MonthlyWin>(X, arg);
        else if (k == "calendar") w = std::make_unique<CalendarWin>(X, arg);
        else if (k == "activities") w = std::make_unique<ActivitiesWin>(X, false);
        else if (k == "planarch") w = std::make_unique<ActivitiesWin>(X, true);
        else if (k == "todo") w = std::make_unique<TodoWin>(X, false);
        else if (k == "todoarch") w = std::make_unique<TodoWin>(X, true);
        else if (k == "alarms") w = std::make_unique<AlarmsWin>(X);
        else if (k == "database") w = std::make_unique<DatabaseWin>(X);
        else if (k == "sheet") w = std::make_unique<SheetWin>(X);
        else if (k == "chart") w = std::make_unique<ChartWin>(X);
        else if (k == "seek") w = std::make_unique<SeekWin>(X);
        else if (k == "pulse") w = std::make_unique<PulseWin>(X);
        else if (k == "tune") w = std::make_unique<TuneWin>(X);
        else if (k == "clock") w = std::make_unique<ClockWin>(X);
        else if (k == "palette") w = std::make_unique<PaletteWin>(X);
        if (w) {
            addHelpMenu(w.get());
            desk.add(std::move(w));
        }
    }
    // every applet's last menu is the standard Help menu (replacing a Help menu of its own)
    static void addHelpMenu(PmWin* w) {
        if (!w->hasMenu) return;
        auto& m = w->mb.menus;
        if (!m.empty() && m.back().label == U"~Help") m.back() = helpMenu();
        else m.push_back(helpMenu());
    }
    bool helpAllowed() {
        if (desk.dlg) return false;
        PmWin* w = desk.deskFocus ? nullptr : desk.active();
        return !w || (!w->dlg && !w->mb.isActive());
    }
    // F1: help for the active window (the desktop when none)
    void help(bool keys) {
        PmWin* w = desk.deskFocus ? nullptr : desk.active();
        std::string k = w ? w->kind : "desktop";
        if (k == "help") k = "help";
        openHelp(helpIndexOf(k), keys);
    }
    void openHelp(int topic, bool keys) {
        HelpWin* h = static_cast<HelpWin*>(desk.find("help"));
        if (!h) {
            auto w = std::make_unique<HelpWin>(X);
            h = w.get();
            desk.add(std::move(w));
        } else desk.restore(h);
        h->back.clear();
        h->index = false;
        h->show(topic, keys);
    }

    // alarms and planner entries with an alarm, once a minute
    void checkAlarms() {
        int d = today(), m = nowMinute();
        long long now = (long long)d * 10000 + m;
        if (now == lastMinute) {
            showNextAlarm();
            return;
        }
        // every minute since the last check (the machine may have slept: only the last few)
        long long from = lastMinute + 1;
        lastMinute = now;
        std::vector<int> due = st.alarms.due(d, m);
        bool any = !due.empty();
        for (int i : due) {
            const Alarm& a = st.alarms.items[i];
            alarmQueue.push_back(U"Alarm at " + U8(timeText(a.time)) + (a.msg.empty() ? U"" : U"\n\n" + U8(a.msg)));
            if (a.sound) ring();
        }
        if (any) st.saveAlarms();
        (void)from;
        for (const PlanEntry& e : st.planner.items)
            if (e.alarm && !e.done && e.date == d && e.start == m) {
                alarmQueue.push_back(U"Daily Planner: " + U8(timeText(e.start)) + (e.end >= 0 ? U" - " + U8(timeText(e.end)) : U"") + U"\n\n" + U8(e.text));
                ring();
            }
        showNextAlarm();
    }
    static void ring() {
        std::thread([] {
            for (int k = 0; k < 4; ++k) Beep(1400, 120), Sleep(60), Beep(1000, 120), Sleep(200);
        }).detach();
    }
    void showNextAlarm() {
        if (alarmQueue.empty() || desk.dlg) return;
        std::u32string text = alarmQueue.front();
        alarmQueue.erase(alarmQueue.begin());
        desk.dlg = pmMessageBox(U"Alarms", text, {U"OK", U"~Snooze"}, [this, text](int b) {
            if (b != 1) return;
            Alarm a;
            int t = nowMinute() + 5;
            a.date = today();
            if (t >= 24 * 60) {
                t -= 24 * 60;
                a.date = addDays(a.date, 1);
            }
            a.time = t;
            a.repeat = R_ONCE;
            size_t nl = text.find(U"\n\n");
            a.msg = "(snoozed) " + S8(nl == std::u32string::npos ? text : text.substr(nl + 2));
            st.alarms.items.push_back(a);
            st.saveAlarms();
        });
        // a snooze button is not the default: Esc / Enter dismisses
        desk.dlg->focusFirst();
    }
};

}  // namespace

Theme* makeProductivityTheme(App& a) { return new Productivity(a, false); }
Theme* makeOS2DeskTheme(App& a) { return new Productivity(a, true); }
