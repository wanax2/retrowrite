// flavsess.cpp - four more BBS programs on the WWIV engine (Bbs::flavor): the same board - users,
// message bases, file directories, the line, the protocols - run with each one's screens.
//   ViSiON-X (Ryec, 1993-94): the "ultra cool" Waiting For Caller screen with the day's figures,
//     the Matrix (Login, Apply, Check access, Feedback, Page, Hangup) before logon, hot-key menus
//     (Main, Message, Transfer, E-mail) with letters as in its documentation, rumors and one-
//     liners, and a bottom status line on the sysop's screen (Alt-B in the original).
//   Telegard 2.x and Renegade (WWIV's descendants): "NN:" logon, bracketed menus, the
//     "Main Menu [Time Left]" prompts, Message and File sections.
//   Wildcat! 3 (Mustang Software, 1990): first and last name logon, the MAIN MENU of single
//     letters (Messages, Files, Bulletins, Questionnaire, Doors, Userlog, Comment, Goodbye), its
//     Message and File menus and the "Command?" prompt.
// The screens are RetroWrite's own, drawn after descriptions and memories of the programs; no
// screens or files from them are used.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include "wwivsess.h"

namespace wwiv {

namespace {
std::string S(long long v) { return std::to_string(v); }
std::string up(std::string s) {
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
std::string trimS(const std::string& s) {
    size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string padS(std::string s, size_t n) {
    if (s.size() > n) s.resize(n);
    while (s.size() < n) s += ' ';
    return s;
}
std::vector<std::string> linesOf(const std::string& t) {
    std::vector<std::string> v;
    size_t i = 0;
    while (i < t.size()) {
        size_t e = t.find('\n', i);
        if (e == std::string::npos) e = t.size();
        std::string l = t.substr(i, e - i);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        v.push_back(l);
        i = e + 1;
    }
    return v;
}

enum Act {
    A_NONE, A_READ, A_NEWSCAN, A_POST, A_AREA, A_NEXTAREA, A_PREVAREA, A_KILLMSG, A_MAILREAD, A_MAILSEND, A_FEEDBACK,
    A_FILELIST, A_DOWNLOAD, A_UPLOAD, A_FILEAREA, A_FILESEARCH, A_FILEDESC, A_NEWFILES, A_BATCH, A_VIEWARC, A_GFILES,
    A_BBSLIST, A_USERS, A_LASTCALLERS, A_YOURSTATS, A_SYSSTATS, A_CONFIG, A_CHAT, A_VOTE, A_AUTOMSG, A_ONELINERS,
    A_RUMORS, A_DOORS, A_NEWS, A_GOODBYE, A_QUICKOFF, A_TOMAIN, A_TOMSG, A_TOFILE, A_TOMAIL, A_PWCHANGE, A_EXPERT,
    A_HELP, A_NA, A_QUESTION, A_WHO, A_NEXTFILEAREA, A_PREVFILEAREA,
};
struct FItem {
    char key;
    const char* label;
    int act;
};
struct FMenu {
    const char* title;
    std::vector<FItem> items;
};

// ---- ViSiON-X: the letters of its menus (VISION-X.DOC)
const std::vector<FMenu>& vxMenus() {
    static const std::vector<FMenu> m = {
        {"Main Menu", {{'A', "Text Gallery", A_GFILES}, {'B', "BBS Listing", A_BBSLIST}, {'C', "Chat w/Sysop", A_CHAT},
                       {'E', "E-Mail Menu", A_TOMAIL}, {'F', "Feedback", A_FEEDBACK}, {'G', "Goodbye", A_GOODBYE},
                       {'J', "Jump Conference", A_AREA}, {'K', "Konfig", A_CONFIG}, {'L', "List Users", A_USERS},
                       {'M', "Message Menu", A_TOMSG}, {'N', "News Update", A_NEWS}, {'O', "One-Liners", A_ONELINERS},
                       {'P', "Doors Menu", A_DOORS}, {'R', "Rumors Menu", A_RUMORS}, {'S', "System Stats", A_SYSSTATS},
                       {'T', "Transfer Menu", A_TOFILE}, {'V', "Voting Booth", A_VOTE}, {'W', "Last Callers", A_LASTCALLERS},
                       {'Y', "Your Status", A_YOURSTATS}, {'+', "Pword Change", A_PWCHANGE}, {'/', "O Off Quick", A_QUICKOFF},
                       {'?', "Help", A_HELP}}},
        {"Message Menu", {{'A', "Area Select", A_AREA}, {'C', "Chat w/Sysop", A_CHAT}, {'F', "Feedback", A_FEEDBACK},
                          {'G', "Goodbye", A_GOODBYE}, {'K', "Kill Message", A_KILLMSG}, {'N', "Newscan All", A_NEWSCAN},
                          {'P', "Post Message", A_POST}, {'Q', "Quit Msg Area", A_TOMAIN}, {'R', "Read Messages", A_READ},
                          {'T', "Transfer Sect", A_TOFILE}, {'+', "Next Area", A_NEXTAREA}, {'-', "Previous Area", A_PREVAREA},
                          {'?', "Help", A_HELP}}},
        {"File Transfer Menu", {{'A', "Area Select", A_FILEAREA}, {'B', "Batch Menu", A_BATCH}, {'D', "Download", A_DOWNLOAD},
                                {'G', "Goodbye", A_GOODBYE}, {'L', "List Files", A_FILELIST}, {'N', "Newscan ALL", A_NEWFILES},
                                {'Q', "Quit to Main", A_TOMAIN}, {'S', "Search Area", A_FILESEARCH}, {'U', "Upload Files", A_UPLOAD},
                                {'V', "View Archive", A_VIEWARC}, {'Y', "Your Stats", A_YOURSTATS}, {'+', "Next Area", A_NEXTFILEAREA},
                                {'-', "Previous Area", A_PREVFILEAREA}, {'?', "Help", A_HELP}}},
        {"E-Mail Menu", {{'L', "List/Read Mail", A_MAILREAD}, {'S', "Send Mail", A_MAILSEND}, {'F', "Feedback", A_FEEDBACK},
                         {'Q', "Quit to Main", A_TOMAIN}, {'?', "Help", A_HELP}}},
    };
    return m;
}
// ---- Telegard / Renegade
const std::vector<FMenu>& tgMenus() {
    static const std::vector<FMenu> m = {
        {"Main Menu", {{'M', "Message section", A_TOMSG}, {'F', "File section", A_TOFILE}, {'E', "Enter E-mail", A_MAILSEND},
                       {'R', "Read E-mail", A_MAILREAD}, {'B', "BBS list", A_BBSLIST}, {'C', "Chat with SysOp", A_CHAT},
                       {'O', "Other BBS's / doors", A_DOORS}, {'T', "Text files", A_GFILES}, {'U', "User list", A_USERS},
                       {'L', "Last few callers", A_LASTCALLERS}, {'V', "Voting booth", A_VOTE}, {'A', "Auto-message", A_AUTOMSG},
                       {'Y', "Your stats", A_YOURSTATS}, {'S', "System stats", A_SYSSTATS}, {'D', "Defaults", A_CONFIG},
                       {'%', "Feedback to SysOp", A_FEEDBACK}, {'G', "Goodbye (log off)", A_GOODBYE}, {'?', "This menu", A_HELP}}},
        {"Message Section", {{'R', "Read messages", A_READ}, {'P', "Post a message", A_POST}, {'N', "New scan", A_NEWSCAN},
                             {'A', "Change base", A_AREA}, {'K', "Kill a message", A_KILLMSG}, {']', "Next base", A_NEXTAREA},
                             {'[', "Previous base", A_PREVAREA}, {'Q', "Quit to main", A_TOMAIN}, {'G', "Goodbye", A_GOODBYE},
                             {'?', "This menu", A_HELP}}},
        {"File Section", {{'L', "List files", A_FILELIST}, {'D', "Download", A_DOWNLOAD}, {'U', "Upload", A_UPLOAD},
                          {'A', "Change area", A_FILEAREA}, {'N', "New files", A_NEWFILES}, {'S', "Search file names", A_FILESEARCH},
                          {'F', "Find descriptions", A_FILEDESC}, {'B', "Batch download", A_BATCH}, {'V', "View archive", A_VIEWARC},
                          {']', "Next area", A_NEXTFILEAREA}, {'[', "Previous area", A_PREVFILEAREA}, {'Q', "Quit to main", A_TOMAIN},
                          {'G', "Goodbye", A_GOODBYE}, {'?', "This menu", A_HELP}}},
        {"E-mail", {{'R', "Read mail", A_MAILREAD}, {'E', "Enter mail", A_MAILSEND}, {'Q', "Quit", A_TOMAIN}}},
    };
    return m;
}
// ---- Wildcat! 3
const std::vector<FMenu>& wcMenus() {
    static const std::vector<FMenu> m = {
        {"MAIN MENU", {{'M', "Message menu", A_TOMSG}, {'F', "File menu", A_TOFILE}, {'B', "Bulletin menu", A_GFILES},
                       {'Q', "Questionnaire", A_QUESTION}, {'D', "Door menu", A_DOORS}, {'U', "Userlog", A_USERS},
                       {'C', "Comment to sysop", A_FEEDBACK}, {'P', "Page sysop", A_CHAT}, {'W', "Who's been on", A_LASTCALLERS},
                       {'S', "Status", A_YOURSTATS}, {'N', "Newsletter", A_NEWS}, {'O', "Options", A_CONFIG},
                       {'G', "Goodbye", A_GOODBYE}, {'?', "Help", A_HELP}}},
        {"MESSAGE MENU", {{'R', "Read messages", A_READ}, {'E', "Enter a message", A_POST}, {'S', "Scan new messages", A_NEWSCAN},
                          {'P', "Personal mail", A_MAILREAD}, {'L', "Leave private mail", A_MAILSEND}, {'K', "Kill a message", A_KILLMSG},
                          {'C', "Change conference", A_AREA}, {'Q', "Quit to main menu", A_TOMAIN}, {'G', "Goodbye", A_GOODBYE},
                          {'?', "Help", A_HELP}}},
        {"FILE MENU", {{'L', "List files", A_FILELIST}, {'D', "Download", A_DOWNLOAD}, {'U', "Upload", A_UPLOAD},
                       {'N', "New files", A_NEWFILES}, {'S', "Search for files", A_FILESEARCH}, {'K', "Keyword search", A_FILEDESC},
                       {'A', "Area change", A_FILEAREA}, {'V', "View an archive", A_VIEWARC}, {'Q', "Quit to main menu", A_TOMAIN},
                       {'G', "Goodbye", A_GOODBYE}, {'?', "Help", A_HELP}}},
        {"MAIL", {{'P', "Personal mail", A_MAILREAD}, {'L', "Leave mail", A_MAILSEND}, {'Q', "Quit", A_TOMAIN}}},
    };
    return m;
}
}  // namespace

const char* Session::flName() const {
    switch (B.flavor) {
        case FL_VISIONX: return "ViSiON-X";
        case FL_TELEGARD: return "Telegard";
        case FL_RENEGADE: return "Renegade";
        default: return "Wildcat!";
    }
}
const char* Session::flVersion() const {
    switch (B.flavor) {
        case FL_VISIONX: return "ViSiON-X v1.10";
        case FL_TELEGARD: return "Telegard v2.7";
        case FL_RENEGADE: return "Renegade v04-05";
        default: return "Wildcat! v3.0";
    }
}
static const std::vector<FMenu>& menusFor(int flavor) {
    if (flavor == FL_VISIONX) return vxMenus();
    if (flavor == FL_WILDCAT) return wcMenus();
    return tgMenus();
}

// ================================================================== small things
void Session::flColor(int a) {
    if (okansi()) setc(a);
    else curatr = a;
}
std::string Session::flAsk(const std::string& s, int len, bool upper) {
    flColor(B.flavor == FL_VISIONX ? 0x0B : B.flavor == FL_WILDCAT ? 0x0E : 0x0A);
    outstr(s);
    flColor(0x0F);
    std::string r = upper ? input(len) : inputl(len);
    flColor(0x07);
    return trimS(r);
}
std::string Session::flSecret(const std::string& s) {
    flColor(B.flavor == FL_VISIONX ? 0x0B : 0x0A);
    outstr(s);
    flColor(0x0F);
    std::string pw;
    for (;;) {
        int ch = getkey();
        if (ch == 13) break;
        if (ch == 8) {
            if (!pw.empty()) {
                pw.pop_back();
                backspace();
            }
            continue;
        }
        if (ch >= 32 && ch < 127 && pw.size() < 12) {
            pw += (char)toupper(ch);
            outchr(B.flavor == FL_WILDCAT ? '.' : '*');
        }
    }
    nl();
    flColor(0x07);
    return pw;
}
int Session::flMinutes() { return (int)(nsl() / 60.0); }

// the line at the bottom of the sysop's screen (never sent to the caller)
void Session::flStatus() {
    if (!flBottom) return;
    auto put = [&](int y, const std::string& s, int at) {
        std::string l = padS(s, 80);
        for (int x = 0; x < 80; ++x) scr[y][x] = (uint16_t)((unsigned char)l[x] | (at << 8));
    };
    char b[200];
    snprintf(b, sizeof b, " %s  Lvl %d  %s  Time %d  Up/Dn %d/%d  Calls %d  %s%s", thisuser.name.c_str(), thisuser.sl,
             curspeed.c_str(), flMinutes(), thisuser.uploaded, thisuser.downloaded, thisuser.logons, sysop1() ? "Avail" : "Busy",
             chatcall ? "  PAGING" : "");
    int at = B.flavor == FL_VISIONX ? 0x5F : B.flavor == FL_WILDCAT ? 0x4F : 0x1F;
    if (chatcall) at = 0xCF;
    put(24, b, at);
}

// ================================================================== main()
void Session::flMain() {
    thisuser = D.users.empty() ? User() : D.users[0];
    usernum = 1;
    topdata = 0;
    D.removeFile((D.temp() + "INPUT.MSG").c_str());
    frequentInit();
    for (;;) {
        flBottom = false;
        defscreenbottom = screenbottom = 24;
        flWfc();
        bool loggedOn = false;
        try {
            flBottom = true;
            defscreenbottom = screenbottom = 23;
            screenlinest = 24;
            clrscrb();
            if (usingModem > -1) flGetuser();
            else {
                usingModem = 0;
                usernum = 1;
                thisuser = D.users[0];
                realsl = thisuser.sl;
                changedsl();
            }
            if (!hangup) {
                loggedOn = true;
                pcbLogon();  // the bookkeeping of a call is the same
                flMenuId = 0;
                flMenuShown = false;
                while (!hangup) flCommand();
            }
        } catch (Hangup&) {
        }
        hangup = true;
        if (loggedOn) logoff();
        flushRemote();
        if (usingModem > 0) H.hangup();
        frequentInit();
    }
}

// ================================================================== Waiting For Caller
void Session::flWfcScreen() {
    auto put = [&](int x, int y, const std::string& s, int at) {
        for (size_t i = 0; i < s.size() && x + (int)i < 80; ++i) scr[y][x + i] = (uint16_t)((unsigned char)s[i] | (at << 8));
    };
    auto fill = [&](int at) {
        for (int y = 0; y < 25; ++y)
            for (int x = 0; x < 80; ++x) scr[y][x] = (uint16_t)(' ' | (at << 8));
    };
    auto box = [&](int x0, int y0, int w, int h, int at, bool dbl) {
        int hz = dbl ? 205 : 196, vt = dbl ? 186 : 179;
        for (int x = x0 + 1; x < x0 + w - 1; ++x) {
            scr[y0][x] = (uint16_t)(hz | (at << 8));
            scr[y0 + h - 1][x] = (uint16_t)(hz | (at << 8));
        }
        for (int y = y0 + 1; y < y0 + h - 1; ++y) {
            scr[y][x0] = (uint16_t)(vt | (at << 8));
            scr[y][x0 + w - 1] = (uint16_t)(vt | (at << 8));
        }
        scr[y0][x0] = (uint16_t)((dbl ? 201 : 218) | (at << 8));
        scr[y0][x0 + w - 1] = (uint16_t)((dbl ? 187 : 191) | (at << 8));
        scr[y0 + h - 1][x0] = (uint16_t)((dbl ? 200 : 192) | (at << 8));
        scr[y0 + h - 1][x0 + w - 1] = (uint16_t)((dbl ? 188 : 217) | (at << 8));
    };
    int msgs = 0, files = 0, newUsers = 0;
    for (auto& s : D.subs) msgs += (int)s.msgs.size();
    for (auto& d : D.dirs) files += (int)d.files.size();
    for (auto& u : D.users)
        if (u.firston == D.date()) ++newUsers;
    std::string lastCaller = "(none yet)";
    {
        auto l = linesOf(D.readText(D.gfiles() + "LASTON.TXT"));
        for (auto it = l.rbegin(); it != l.rend(); ++it)
            if (!trimS(*it).empty()) {
                std::string x = *it;
                size_t c = x.find(": ");
                lastCaller = (c == std::string::npos ? x : x.substr(c + 2)).substr(0, 50);
                break;
            }
    }
    std::string line = D.cfg.answer == 1 ? "Telnet, port " + S(D.cfg.telnetPort) : D.cfg.answer == 2 ? "Modem on " + D.cfg.comPort : "Off (C sets it up)";
    std::string when = D.date() + "  " + D.times();
    static const char* cmds[] = {"Space Local logon", "F Fast sysop logon", "A Answer the phone", "M Sysop's mail",
                                 "U User editor", "B Message bases", "D File areas", "G Text files", "C Setup answering",
                                 "S Statistics", "T Terminal", "Q Quit to looks"};
    if (B.flavor == FL_VISIONX) {
        // neon on black: a banner, the day's figures and the sysop's keys
        fill(0x07);
        box(0, 0, 80, 5, 0x0D, true);
        put(3, 1, "\xfe ViSiON-X \xfe", 0x0F);
        put(18, 1, "Waiting For Caller", 0x0B);
        put(80 - 3 - (int)when.size(), 1, when, 0x0E);
        put(3, 3, D.cfg.systemName + "  -  SysOp: " + D.cfg.sysopName, 0x09);
        box(0, 5, 40, 11, 0x05, false);
        put(2, 5, "[ Board Activity ]", 0x0D);
        put(3, 7, "Total Calls : " + S(D.st.callernum), 0x0B);
        put(3, 8, "Calls Today : " + S(D.st.callsToday), 0x0B);
        put(3, 9, "New Users   : " + S(newUsers), 0x0B);
        put(3, 10, "New Msgs    : " + S(D.st.msgsToday) + " of " + S(msgs), 0x0B);
        put(3, 11, "New Files   : " + S(D.st.ulToday) + " of " + S(files), 0x0B);
        put(3, 12, "Mail Waiting: " + S(fwaiting()), 0x0B);
        put(3, 14, "Last: " + lastCaller.substr(0, 32), 0x03);
        box(40, 5, 40, 11, 0x05, false);
        put(42, 5, "[ SysOp Keys ]", 0x0D);
        for (int i = 0; i < 12; ++i) {
            int x = 42 + (i / 6) * 19, y = 7 + i % 6;
            std::string c = cmds[i];
            size_t sp = c.find(' ');
            put(x, y, c.substr(0, sp), 0x0E);
            put(x + (int)sp + 1, y, c.substr(sp + 1).substr(0, 17 - sp), 0x07);
        }
        box(0, 16, 80, 6, 0x01, false);
        put(2, 16, "[ The Line ]", 0x09);
        put(3, 18, "Answering : " + line, 0x07);
        put(3, 19, std::string("SysOp     : ") + (sysop1() ? "available (Scroll Lock)" : "not available (Scroll Lock)"), 0x07);
        put(0, 23, padS("  Waiting for a caller ...", 80), 0x1B);
        put(0, 24, padS("  " + std::string(kVersion) + " engine  -  ViSiON-X look  -  Node 1", 80), 0x5F);
        cx = 26;
        cy = 23;
        return;
    }
    if (B.flavor == FL_WILDCAT) {
        fill(0x1F);
        box(0, 0, 80, 4, 0x1E, true);
        put(3, 1, flVersion(), 0x1E);
        put(24, 1, "Waiting for call", 0x1F);
        put(80 - 3 - (int)when.size(), 1, when, 0x1F);
        put(3, 2, D.cfg.systemName, 0x1B);
        box(0, 4, 80, 8, 0x1B, false);
        put(3, 5, "Calls  today " + padS(S(D.st.callsToday), 8) + " total " + padS(S(D.st.callernum), 8) + " Users " + S(D.activeUsers()), 0x1F);
        put(3, 6, "Messages today " + padS(S(D.st.msgsToday), 6) + " total " + padS(S(msgs), 8) + " Mail for sysop " + S(fwaiting()), 0x1F);
        put(3, 7, "Uploads  today " + padS(S(D.st.ulToday), 6) + " Files " + padS(S(files), 8), 0x1F);
        put(3, 8, "Last caller    " + lastCaller, 0x1F);
        put(3, 10, "Line: " + line, 0x1F);
        box(0, 12, 80, 10, 0x1B, false);
        put(3, 12, " Local functions ", 0x1E);
        for (int i = 0; i < 12; ++i) {
            int x = 4 + (i / 6) * 38, y = 14 + i % 6;
            std::string c = cmds[i];
            size_t sp = c.find(' ');
            put(x, y, "[" + c.substr(0, sp) + "]", 0x1E);
            put(x + (int)sp + 3, y, c.substr(sp + 1), 0x1F);
        }
        put(0, 23, padS("  Waiting for call ...", 80), 0x70);
        put(0, 24, padS("  " + std::string(kVersion) + " engine  -  Wildcat! look  -  Node 1", 80), 0x4F);
        cx = 23;
        cy = 23;
        return;
    }
    // Telegard / Renegade: the WWIV family's WFC
    bool rg = B.flavor == FL_RENEGADE;
    fill(0x07);
    int frame = rg ? 0x0C : 0x09;
    box(0, 0, 80, 22, frame, true);
    put(2, 0, std::string(" ") + flVersion() + " ", rg ? 0x0E : 0x0B);
    put(80 - 3 - (int)when.size(), 0, when, 0x0F);
    put(3, 2, D.cfg.systemName, 0x0F);
    put(3, 4, "Today's calls  : " + S(D.st.callsToday), 0x0A);
    put(3, 5, "Total calls    : " + S(D.st.callernum), 0x0A);
    put(3, 6, "Messages today : " + S(D.st.msgsToday), 0x0A);
    put(3, 7, "Uploads today  : " + S(D.st.ulToday), 0x0A);
    put(3, 8, "Mail waiting   : " + S(fwaiting()), 0x0A);
    put(3, 9, "New users today: " + S(newUsers), 0x0A);
    put(42, 4, "Users  : " + S(D.activeUsers()), 0x0B);
    put(42, 5, "Bases  : " + S((long long)D.subs.size()), 0x0B);
    put(42, 6, "Areas  : " + S((long long)D.dirs.size()), 0x0B);
    put(42, 7, "Files  : " + S(files), 0x0B);
    put(3, 11, "Last caller    : " + lastCaller, 0x0E);
    put(3, 12, "Answering      : " + line, 0x0E);
    for (int x = 1; x < 79; ++x) scr[14][x] = (uint16_t)(196 | (frame << 8));
    for (int i = 0; i < 12; ++i) {
        int x = 4 + (i / 6) * 38, y = 15 + i % 6;
        std::string c = cmds[i];
        size_t sp = c.find(' ');
        put(x, y, c.substr(0, sp), 0x0F);
        put(x + (int)sp + 1, y, c.substr(sp + 1), 0x07);
    }
    put(0, 23, padS("  Waiting for a call ...", 80), rg ? 0x4F : 0x1F);
    put(0, 24, padS("  " + std::string(kVersion) + " engine  -  " + flName() + " look  -  Node 1", 80), 0x70);
    cx = 26;
    cy = 23;
}

void Session::flWfc() {
    frequentInit();
    curspeed = "Local";
    thisuser = D.users[0];
    usernum = 1;
    int lokb = 0;
    long long lastDraw = -100000;
    do {
        wfc = true;
        okskey = false;
        if (D.st.date1 != date()) D.beginDay();
        if (B.ms - lastDraw >= 1000) {
            flWfcScreen();
            lastDraw = B.ms;
        }
        int ch = 0;
        if (!empty()) {
            ch = inkey();
            if (ch < 256) ch = toupper(ch);
        }
        if (ch) {
            bool redraw = true;
            try {
                topline = 0;
                screenbottom = 24;
                switch (ch) {
                    case ' ':
                    case 13: lokb = 1; break;
                    case 'F':
                        thisuser = D.users[0];
                        if (!thisuser.deleted) lokb = 2;
                        break;
                    case 'A':
                        if (D.cfg.answer == 2) H.answer();
                        break;
                    case 'B': clrscrb(); okskey = true; boardedit(); break;
                    case 'C': clrscrb(); okskey = true; initConfig(); break;
                    case 'D': clrscrb(); okskey = true; dlboardedit(); break;
                    case 'G': clrscrb(); okskey = true; gfileedit(); break;
                    case 'M':
                        thisuser = D.users[0];
                        realsl = thisuser.sl;
                        usernum = 1;
                        clrscrb();
                        if (waiting(1)) {
                            okskey = true;
                            readmail();
                            writeUser(1, thisuser);
                        } else {
                            pl("No mail is waiting for the sysop.");
                            getkey();
                        }
                        break;
                    case 'Q': H.quit(); break;
                    case 'S':
                        clrscrb();
                        prstatus();
                        getkey();
                        break;
                    case 'T': H.terminal(); break;
                    case 'U': clrscrb(); okskey = true; uedit(1); break;
                    default: redraw = false;
                }
            } catch (Hangup&) {
            }
            if (!incom) {
                frequentInit();
                thisuser = D.users[0];
                usernum = 1;
            }
            okskey = false;
            if (redraw) lastDraw = -100000;
        }
        if (!lokb && H.caller()) {
            incom = outcom = true;
            curspeed = H.speed();
        } else if (!ch && !lokb)
            yieldB();
    } while (!incom && !lokb);
    usingModem = incom ? 1 : 0;
    if (lokb == 2) usingModem = -1;
    if (!incom) curspeed = "Local";
    modemSpeed = incom ? atoi(curspeed.c_str()) : D.cfg.baud;
    if (modemSpeed <= 0) modemSpeed = 38400;
    okskey = true;
    wfc = false;
    for (int y = 0; y < 25; ++y)
        for (int x = 0; x < 80; ++x) scr[y][x] = (uint16_t)(' ' | (0x07 << 8));
    curatr = 0x07;
    cx = cy = 0;
}

// ================================================================== logon
bool Session::flCheckPw(int un) {
    User u = readUser(un);
    for (int t = 0; t < 3; ++t) {
        std::string pw = flSecret(B.flavor == FL_WILDCAT ? "What is your password? " : B.flavor == FL_VISIONX ? "  Password: " : "Password: ");
        if (pw == up(u.pw)) {
            usernum = un;
            thisuser = u;
            if (thisuser.sl == 255 && incom) {
                std::string sy = flSecret("SysOp password: ");
                if (sy != up(D.cfg.sysPassword)) {
                    pl("Incorrect.");
                    return false;
                }
            }
            changedsl();
            return true;
        }
        flColor(0x0C);
        pl(B.flavor == FL_VISIONX ? "Access denied." : "Incorrect password.");
        flColor(0x07);
    }
    ++D.users[un - 1].illegal;
    D.saveUsers();
    sl1("### Password failure for " + u.name);
    return false;
}

void Session::flGetuser() {
    thisuser.sysstatus &= ~SS_ANSI;
    checkit = true;
    okmacro = false;
    nl();
    flColor(0x07);
    pl(std::string(flVersion()) + " - Node 1 - " + curspeed);
    nl();
    if (incom) {
        outstr(B.flavor == FL_WILDCAT ? "Do you want ANSI color [Y/n]? " : "ANSI graphics? ");
        if (ny()) thisuser.sysstatus |= SS_ANSI | SS_COLOR;
    } else thisuser.sysstatus |= SS_ANSI | SS_COLOR;
    if (okansi()) outstr("\x1b[2J\x1b[H");
    else outchr(12);
    bool ok = false;
    int tries = 0;
    if (B.flavor == FL_VISIONX) {
        // the Matrix: what callers saw before the board
        while (!ok && !hangup && tries < 6) {
            nl();
            auto rowL = [&](const std::string& t, int at) {
                flColor(0x0D);
                outstr("  \xb3");
                flColor(at);
                outstr(" " + padS(t, 50));
                flColor(0x0D);
                pl("\xb3");
            };
            flColor(0x0D);
            pl("  \xda" + std::string(51, (char)196) + "\xbf");
            rowL(D.cfg.systemName, 0x0B);
            rowL("[L]ogin   [A]pply   [C]heck Access", 0x09);
            rowL("[F]eedback   [P]age SysOp   [H]angup", 0x09);
            flColor(0x0D);
            pl("  \xc0" + std::string(51, (char)196) + "\xd9");
            flColor(0x0B);
            outstr("  Matrix \xaf ");
            char c = onek("LACFPH\r");
            ++tries;
            if (c == 'H') {
                hangup = true;
                break;
            }
            if (c == 'P') {
                nl();
                pl(sysop1() ? "Paging the SysOp ... (Log in to chat.)" : "The SysOp is not available.");
                if (sysop1()) H.beep(300);
                continue;
            }
            if (c == 'F') {
                nl();
                pl("Log in or apply first; feedback is on the Main Menu (F).");
                continue;
            }
            if (c == 'C') {
                std::string n = flAsk("  Handle: ", 30, true);
                int un = finduser(n);
                nl();
                if (un <= 0) pl("  No such user. Apply for access with A.");
                else {
                    User u = readUser(un);
                    pl("  " + u.name + ": access level " + S(u.sl) + (u.sl > D.cfg.newUserSL ? " - validated." : " - awaiting validation."));
                }
                continue;
            }
            if (c == 'A') {
                std::string n = flAsk("  Handle you'd like: ", 30, true);
                if (n.empty()) continue;
                if (finduser(n) > 0) {
                    pl("  That handle is taken.");
                    continue;
                }
                ok = pcbNewuser(n);
                continue;
            }
            if (c == 'L' || c == '\r') {
                std::string n = flAsk("  Handle: ", 30, true);
                if (n.empty()) continue;
                int un = finduser(n);
                if (un <= 0) {
                    flColor(0x0C);
                    pl("  Unknown handle. Apply for access with A.");
                    flColor(0x07);
                    continue;
                }
                if (!flCheckPw(un)) {
                    hangup = true;
                    break;
                }
                ok = true;
            }
        }
    } else if (B.flavor == FL_WILDCAT) {
        flColor(0x0E);
        pl("Welcome to " + D.cfg.systemName + "!");
        flColor(0x07);
        while (!ok && !hangup && tries < 4) {
            ++tries;
            nl();
            std::string first = flAsk("What is your FIRST name? ", 20, true);
            if (first.empty()) continue;
            std::string last = first.find(' ') == std::string::npos ? flAsk("What is your LAST name? ", 20, true) : "";
            std::string name = trimS(first + (last.empty() ? "" : " " + last));
            int un = finduser(name);
            if (un > 0) {
                if (!flCheckPw(un)) {
                    hangup = true;
                    break;
                }
                ok = true;
            } else {
                nl();
                pl(name + " was not found in the user file.");
                outstr("[R]e-enter your name, [C]ontinue as a new user, or [G]oodbye? ");
                char c = onek("RCG\r");
                if (c == 'G') {
                    hangup = true;
                    break;
                }
                if (c == 'C') ok = pcbNewuser(name);
            }
        }
    } else {
        // Telegard / Renegade: WWIV's NN: prompt
        flColor(0x0B);
        pl(D.cfg.systemName);
        flColor(0x07);
        nl();
        pl(B.flavor == FL_RENEGADE ? "Enter your handle or user number, or NEW to become a new user." : "Enter your name or user number.  Type NEW if you are a new user.");
        while (!ok && !hangup && tries < 4) {
            ++tries;
            nl();
            std::string n = flAsk("NN: ", 30, true);
            if (n.empty()) continue;
            if (n == "NEW") {
                std::string h = flAsk(B.flavor == FL_RENEGADE ? "Enter the handle you'd like: " : "Enter your name or alias: ", 30, true);
                if (h.empty() || finduser(h) > 0) {
                    pl("Sorry, that name can't be used.");
                    continue;
                }
                ok = pcbNewuser(h);
                continue;
            }
            int un = finduser(n);
            if (un <= 0) {
                pl("Unknown user.");
                continue;
            }
            if (!flCheckPw(un)) {
                hangup = true;
                break;
            }
            ok = true;
        }
    }
    if (!ok) hangup = true;
    checkit = false;
    okmacro = true;
    checkHang();
}

// ================================================================== menus and the prompt
void Session::flShowMenu() {
    const FMenu& m = menusFor(B.flavor)[std::clamp(flMenuId, 0, 3)];
    if (okansi()) outstr("\x1b[2J\x1b[H");
    else nl();
    int n = (int)m.items.size();
    if (B.flavor == FL_VISIONX) {
        // four columns in frames, the title between bars
        flColor(0x0D);
        std::string t = std::string(" ") + m.title + " ";
        pl(std::string((80 - t.size()) / 2 - 6, ' ') + "\xc4\xc4\xc4\xc4\xc4" + t + "\xc4\xc4\xc4\xc4\xc4");
        nl();
        int cols = 4, rows = (n + cols - 1) / cols;
        flColor(0x05);
        for (int c = 0; c < cols; ++c) outstr(" \xda" + std::string(16, (char)196) + "\xbf");
        nl();
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                int i = c * rows + r;
                flColor(0x05);
                outstr(" \xb3");
                if (i < n) {
                    flColor(0x0F);
                    outstr(std::string(" ") + m.items[i].key);
                    flColor(0x0D);
                    outstr(")");
                    flColor(0x0B);
                    outstr(padS(m.items[i].label, 13));
                } else outstr(std::string(16, ' '));
                flColor(0x05);
                outstr("\xb3");
            }
            nl();
        }
        flColor(0x05);
        for (int c = 0; c < cols; ++c) outstr(" \xc0" + std::string(16, (char)196) + "\xd9");
        nl();
        flColor(0x07);
        return;
    }
    if (B.flavor == FL_WILDCAT) {
        flColor(0x0E);
        pl(std::string((80 - strlen(m.title)) / 2, ' ') + m.title);
        flColor(0x09);
        pl(std::string(79, (char)205));
        int cols = 3, rows = (n + cols - 1) / cols;
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                int i = c * rows + r;
                if (i >= n) continue;
                flColor(0x0F);
                outstr(std::string("  [") + m.items[i].key + "] ");
                flColor(0x0B);
                outstr(padS(m.items[i].label, 20));
            }
            nl();
        }
        flColor(0x09);
        pl(std::string(79, (char)205));
        flColor(0x07);
        return;
    }
    // Telegard / Renegade
    bool rg = B.flavor == FL_RENEGADE;
    flColor(rg ? 0x0C : 0x09);
    pl(std::string(rg ? "\xc4\xc4[ " : "\xcd\xcd[ ") + m.title + std::string(" ]") + std::string(60 - strlen(m.title), (char)(rg ? 196 : 205)));
    int cols = 2, rows = (n + cols - 1) / cols;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            int i = c * rows + r;
            if (i >= n) continue;
            flColor(rg ? 0x0E : 0x0B);
            outstr(std::string("  (") + m.items[i].key + ") ");
            flColor(rg ? 0x0F : 0x0A);
            outstr(padS(m.items[i].label, 32));
        }
        nl();
    }
    flColor(0x07);
}

void Session::flCommand() {
    tleft(true);
    checkHang();
    flStatus();
    const FMenu& m = menusFor(B.flavor)[std::clamp(flMenuId, 0, 3)];
    if (!(thisuser.sysstatus & SS_EXPERT) && !flMenuShown) flShowMenu();
    flMenuShown = true;
    nl();
    std::string sub = flMenuId == 1 && subOf(cursub) >= 0 ? D.subs[subOf(cursub)].name
                     : flMenuId == 2 && dirOf(curdir) >= 0 ? D.dirs[dirOf(curdir)].name : "";
    switch (B.flavor) {
        case FL_VISIONX:
            flColor(0x05);
            outstr("\xc4[");
            flColor(0x0D);
            outstr(m.title);
            flColor(0x05);
            outstr("]\xc4[");
            flColor(0x0B);
            outstr(S(flMinutes()) + " mins");
            flColor(0x05);
            if (!sub.empty()) {
                outstr("]\xc4[");
                flColor(0x09);
                outstr(sub);
                flColor(0x05);
            }
            outstr("]\xc4\xaf ");
            break;
        case FL_WILDCAT:
            flColor(0x0E);
            outstr(std::string(m.title) + (sub.empty() ? "" : " (" + sub + ")") + " [" + S(flMinutes()) + " min left]  Command? ");
            break;
        case FL_RENEGADE:
            flColor(0x0C);
            outstr("[" + S(flMinutes()) + " mins left] ");
            flColor(0x0E);
            outstr(std::string(m.title) + (sub.empty() ? "" : " (" + sub + ")") + " : ");
            break;
        default:
            flColor(0x0B);
            outstr(std::string(m.title) + (sub.empty() ? "" : " - " + sub) + " [Time Left: " + S(flMinutes()) + "] (?=Help) : ");
            break;
    }
    flColor(0x0F);
    int ch = getkey();
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch == 13 || ch == ' ') {
        nl();
        return;
    }
    // ViSiON-X's /O: off without the goodbye
    if (ch == '/') {
        outchr('/');
        int c2 = toupper(getkey());
        outchr((char)c2);
        nl();
        if (c2 == 'O') flAction(A_QUICKOFF);
        return;
    }
    // a number: that base / area
    if (ch >= '0' && ch <= '9' && (flMenuId == 1 || flMenuId == 2)) {
        outchr((char)ch);
        std::string num(1, (char)ch);
        int c2 = getkey();
        if (c2 >= '0' && c2 <= '9') {
            outchr((char)c2);
            num += (char)c2;
        }
        nl();
        int v = atoi(num.c_str());
        if (flMenuId == 1 && subOf(v) >= 0) cursub = v;
        if (flMenuId == 2 && dirOf(v) >= 0) curdir = v;
        return;
    }
    outchr((char)ch);
    nl();
    for (const FItem& it : m.items)
        if (it.key == (char)ch) {
            flAction(it.act);
            return;
        }
    flColor(0x0C);
    pl(B.flavor == FL_VISIONX ? "Invalid command. ? for the menu." : "Unknown command - type ? for the menu.");
    flColor(0x07);
}

void Session::flAskArea(bool files) {
    if (files) dirlist();
    else sublist();
    std::string n = flAsk(files ? "Area number: " : "Base number: ", 3, true);
    if (n.empty()) return;
    int v = atoi(n.c_str());
    if (files ? dirOf(v) >= 0 : subOf(v) >= 0) {
        if (files) curdir = v;
        else cursub = v;
    } else pl("No such " + std::string(files ? "area." : "base."));
}

void Session::flTextFile(const std::string& name, const std::string& title, bool add, int maxLines) {
    std::string path = D.gfiles() + name;
    auto l = linesOf(D.readText(path));
    while (!l.empty() && trimS(l.back()).empty()) l.pop_back();
    nl();
    flColor(0x0D);
    pl(title);
    flColor(0x07);
    if (l.empty()) pl("  (none yet)");
    for (const std::string& s : l) pl("  " + s);
    if (!add) return;
    nl();
    outstr("Add one? ");
    if (!yn()) return;
    std::string t = flAsk(": ", 70, false);
    if (t.empty()) return;
    l.push_back(t + "  - " + thisuser.name);
    while ((int)l.size() > maxLines) l.erase(l.begin());
    std::string o;
    for (auto& s : l) o += s + "\r\n";
    D.writeText(path, o);
}

void Session::flAction(int a) {
    switch (a) {
        case A_READ: {
            int i = 0;
            express = false;
            expressabort = false;
            qscan(cursub, i);
            break;
        }
        case A_NEWSCAN:
            express = false;
            expressabort = false;
            nscan(0);
            break;
        case A_POST:
            irt.clear();
            if (!usub.empty()) post();
            break;
        case A_AREA: flAskArea(false); break;
        case A_NEXTAREA:
            if (cursub < 30 && subOf(cursub + 1) >= 0) ++cursub;
            else cursub = 0;
            break;
        case A_PREVAREA:
            if (cursub > 0) --cursub;
            else
                while (subOf(cursub + 1) >= 0 && cursub < 31) ++cursub;
            break;
        case A_KILLMSG: removePost(); break;
        case A_MAILREAD:
            if (waiting(usernum) > 0) readmail();
            else {
                nl();
                pl("You have no mail waiting.");
            }
            break;
        case A_MAILSEND: sendEmail(); break;
        case A_FEEDBACK:
            irt = "Feedback.";
            email(1, false, 0);
            break;
        case A_FILELIST: listfiles(); break;
        case A_DOWNLOAD: download(); break;
        case A_UPLOAD:
            if (udir.empty()) break;
            if ((thisuser.restrict & (R_VALIDATE | R_UPLOAD))) upload(D.cfg.newUploads < (int)D.dirs.size() ? D.cfg.newUploads : 0);
            else upload(udir[std::clamp(curdir, 0, (int)udir.size() - 1)].subnum);
            break;
        case A_FILEAREA: flAskArea(true); break;
        case A_NEXTFILEAREA:
            if (curdir < 62 && dirOf(curdir + 1) >= 0) ++curdir;
            else curdir = 0;
            break;
        case A_PREVFILEAREA:
            if (curdir > 0) --curdir;
            else
                while (dirOf(curdir + 1) >= 0 && curdir < 63) ++curdir;
            break;
        case A_FILESEARCH: searchall(); break;
        case A_FILEDESC: finddescription(); break;
        case A_NEWFILES: nscanall(); break;
        case A_BATCH: batchdl(); break;
        case A_VIEWARC: arcL(); break;
        case A_GFILES: gfiles(); break;
        case A_BBSLIST: bbslist(); break;
        case A_USERS: listUsers(); break;
        case A_LASTCALLERS: flTextFile("LASTON.TXT", "Last callers", false, 0); break;
        case A_YOURSTATS: yourinfo(); break;
        case A_SYSSTATS: {
            nl();
            int msgs = 0, files = 0;
            for (auto& s : D.subs) msgs += (int)s.msgs.size();
            for (auto& d : D.dirs) files += (int)d.files.size();
            flColor(0x0B);
            pl("System statistics for " + D.cfg.systemName);
            flColor(0x07);
            pl("  Total calls : " + S(D.st.callernum) + "    Calls today : " + S(D.st.callsToday));
            pl("  Users       : " + S(D.activeUsers()) + "    Mail waiting: " + S(waiting(usernum)));
            pl("  Messages    : " + S(msgs) + "    Today: " + S(D.st.msgsToday));
            pl("  Files       : " + S(files) + "    Uploads today: " + S(D.st.ulToday));
            pl(std::string("  Running     : ") + flVersion() + " (a RetroWrite look) on the " + kVersion + " engine");
            break;
        }
        case A_CONFIG: defaults(); break;
        case A_CHAT: reqchat(); break;
        case A_VOTE: vote(); break;
        case A_AUTOMSG:
            readAutomessage();
            outstr("Write a new auto-message? ");
            if (yn()) writeAutomessage();
            break;
        case A_ONELINERS: flTextFile("ONELINER.TXT", "One-liners", true, 15); break;
        case A_RUMORS: flTextFile("RUMORS.TXT", "Rumors", true, 30); break;
        case A_DOORS: doChains(); break;
        case A_NEWS: {
            std::string news = D.readText(D.gfiles() + "NEWS.TXT");
            nl();
            if (news.empty()) pl("No news today.");
            else {
                bool abort = false, next = false;
                showText(news, abort, next, true);
            }
            break;
        }
        case A_QUESTION:
            nl();
            pl("The questionnaire: tell the sysop about yourself.");
            irt = "Questionnaire";
            email(1, false, 0);
            break;
        case A_GOODBYE:
            nl();
            outstr(B.flavor == FL_WILDCAT ? "Are you sure you want to log off [y/N]? " : "Log off? ");
            if (yn()) {
                nl();
                pl("Thanks for calling " + D.cfg.systemName + "!");
                pl("Time on: " + ctim(timer() - timeon));
                hangup = true;
            }
            break;
        case A_QUICKOFF:
            pl("Thanks for calling!");
            hangup = true;
            break;
        case A_TOMAIN: flMenuId = 0; flMenuShown = false; break;
        case A_TOMSG:
            if (usub.empty()) {
                pl("You have no access to the message bases.");
                break;
            }
            flMenuId = 1;
            flMenuShown = false;
            break;
        case A_TOFILE:
            if (D.cfg.noXfer || udir.empty()) {
                pl("The file section is not available to you.");
                break;
            }
            flMenuId = 2;
            flMenuShown = false;
            break;
        case A_TOMAIL: flMenuId = 3; flMenuShown = false; break;
        case A_PWCHANGE: inputPw1(); break;
        case A_EXPERT: thisuser.sysstatus ^= SS_EXPERT; break;
        case A_HELP: flMenuShown = false; flShowMenu(); flMenuShown = true; break;
        default: pl("Not available on this board."); break;
    }
}

}  // namespace wwiv
