// pcbsess.cpp - PCBoard 14.5 (Clark Development Company, 1991) on the WWIV engine: the same
// board - users, message bases, file directories, the line, the transfer protocols - run as
// PCBoard ran a call. The sysop's Call Waiting screen; logon by first and last name with the
// password in dots; the new-user questionnaire; the "(57 min. left) Main Board Command?" prompt
// with stacked commands ("R 5 +", "J 2", "D README.TXT"); conferences (the subs: conference 0 is
// the Main Board); messages to ALL or to one caller (receiver-only messages are E-mail), read
// with PCBoard's header; the numbered line editor; bulletins (the first G-file section); file
// directories, Locate, New files and Zippy scans, Download and Upload with the protocols; Page
// the sysop, Comment, Goodbye. Two status lines at the bottom of the sysop's screen show who is
// on, as PCBoard's did.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include "wwivsess.h"

namespace wwiv {

namespace {
std::string S(long long v) { return std::to_string(v); }
std::string upper(std::string s) {
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> v;
    std::string w;
    for (char c : s) {
        if (c == ' ' || c == ';') {
            if (!w.empty()) v.push_back(w);
            w.clear();
        } else w += c;
    }
    if (!w.empty()) v.push_back(w);
    return v;
}
std::string pad(std::string s, size_t n) {
    if (s.size() > n) s.resize(n);
    while (s.size() < n) s += ' ';
    return s;
}
std::string rpad(const std::string& s, size_t n) {
    std::string r = s;
    while (r.size() < n) r = " " + r;
    return r;
}
std::string pcbDate(long long t) {
    time_t tt = (time_t)t;
    struct tm lt;
#ifdef _WIN32
    localtime_s(&lt, &tt);
#else
    localtime_r(&tt, &lt);
#endif
    char b[32];
    snprintf(b, sizeof b, "%02d-%02d-%02d (%02d:%02d)", lt.tm_mon + 1, lt.tm_mday, lt.tm_year % 100, lt.tm_hour, lt.tm_min);
    return b;
}
// the PCBoard colours (as @X codes would give them)
enum : int {
    C_NORM = 0x07, C_WHITE = 0x0F, C_YELLOW = 0x0E, C_CYAN = 0x0B, C_GREEN = 0x0A, C_RED = 0x0C, C_MAGENTA = 0x0D,
    C_BLUE = 0x09, C_PROMPT = 0x0E, C_BAR = 0x1F,
};
const char* const kPcbVersion = "PCBoard (R) v14.5a";
}  // namespace

// ================================================================== small things
void Session::pcbColor(int a) {
    if (okansi()) setc(a);
    else curatr = a;  // the sysop's screen still shows the colours
}
void Session::pcbPrompt(const std::string& s) {
    nl();
    pcbColor(C_PROMPT);
    outstr(s);
    pcbColor(C_WHITE);
}
std::string Session::pcbAsk(const std::string& s, int len, bool up) {
    pcbPrompt(s);
    std::string r = up ? input(len) : inputl(len);
    pcbColor(C_NORM);
    return trim(r);
}
bool Session::pcbYes(const std::string& s, bool def) {
    pcbPrompt(s);
    bool r = def ? ny() : yn();
    pcbColor(C_NORM);
    return r;
}
std::string Session::pcbPassword(const std::string& s) {
    pcbPrompt(s);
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
            outchr('.');
        }
    }
    nl();
    pcbColor(C_NORM);
    return pw;
}
std::string Session::pcbConfName(int us) {
    int sn = subOf(us);
    if (sn < 0) return "Main Board";
    return us == 0 ? "Main Board" : D.subs[sn].name;
}
int Session::pcbMinutes() { return (int)(nsl() / 60.0); }

// the two lines at the bottom of the sysop's screen (never sent to the caller)
void Session::pcbStatus() {
    if (!pcbBottom) return;
    auto put = [&](int y, const std::string& s, int at) {
        std::string l = pad(s, 80);
        for (int x = 0; x < 80; ++x) scr[y][x] = (uint16_t)((unsigned char)l[x] | (at << 8));
    };
    std::string name = usernum > 0 ? thisuser.name : "";
    char a[160], b[160];
    snprintf(a, sizeof a, " (1) %s - %s", name.c_str(), thisuser.note.c_str());
    std::string l1 = pad(a, 54);
    snprintf(b, sizeof b, "Sec(%d)  Time(%d)", thisuser.sl, pcbMinutes());
    l1 += rpad(b, 25);
    long to = (long)((thisuser.timeon + (useron ? timer() - timeon : 0)) / 60.0);
    snprintf(b, sizeof b, " %s  Up:Dn %d:%d  Times On %d  Last %s  Mins %ld  Msgs %d  %s%s", curspeed.c_str(), thisuser.uploaded,
             thisuser.downloaded, thisuser.logons, thisuser.laston.c_str(), to, thisuser.msgpost, sysop1() ? "Avail" : "Busy",
             chatcall ? "  PAGE" : "");
    put(23, l1, 0x70);
    put(24, b, chatcall ? 0x4F : 0x70);
}

// ================================================================== main()
void Session::pcbMain() {
    thisuser = D.users.empty() ? User() : D.users[0];
    usernum = 1;
    topdata = 0;
    D.removeFile((D.temp() + "INPUT.MSG").c_str());
    frequentInit();
    for (;;) {
        pcbBottom = false;
        defscreenbottom = screenbottom = 24;
        pcbWfc();
        bool loggedOn = false;
        try {
            pcbBottom = true;
            defscreenbottom = screenbottom = 22;
            screenlinest = 23;
            clrscrb();
            if (usingModem > -1) pcbGetuser();
            else {
                usingModem = 0;
                usernum = 1;
                thisuser = D.users[0];
                realsl = thisuser.sl;
                changedsl();
            }
            if (!hangup) {
                loggedOn = true;
                pcbLogon();
                while (!hangup) pcbCommand();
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

// ================================================================== Call Waiting
void Session::pcbWfcScreen() {
    auto put = [&](int x, int y, const std::string& s, int at) {
        for (size_t i = 0; i < s.size() && x + (int)i < 80; ++i) scr[y][x + i] = (uint16_t)((unsigned char)s[i] | (at << 8));
    };
    for (int y = 0; y < 25; ++y)
        for (int x = 0; x < 80; ++x) scr[y][x] = (uint16_t)(' ' | (0x17 << 8));
    auto box = [&](int x0, int y0, int w, int h, int at) {
        for (int x = x0 + 1; x < x0 + w - 1; ++x) {
            scr[y0][x] = (uint16_t)(205 | (at << 8));
            scr[y0 + h - 1][x] = (uint16_t)(205 | (at << 8));
        }
        for (int y = y0 + 1; y < y0 + h - 1; ++y) {
            scr[y][x0] = (uint16_t)(186 | (at << 8));
            scr[y][x0 + w - 1] = (uint16_t)(186 | (at << 8));
        }
        scr[y0][x0] = (uint16_t)(201 | (at << 8));
        scr[y0][x0 + w - 1] = (uint16_t)(187 | (at << 8));
        scr[y0 + h - 1][x0] = (uint16_t)(200 | (at << 8));
        scr[y0 + h - 1][x0 + w - 1] = (uint16_t)(188 | (at << 8));
    };
    box(0, 0, 80, 3, 0x1F);
    put(2, 1, std::string(kPcbVersion) + "  -  Call Waiting", 0x1E);
    std::string when = D.date() + "  " + D.times();
    put(77 - (int)when.size(), 1, when, 0x1F);
    box(0, 3, 80, 9, 0x1B);
    put(2, 3, " " + D.cfg.systemName + " ", 0x1E);
    std::string lastCaller = "(none yet)";
    {
        std::string t = D.readText(D.gfiles() + "LASTON.TXT");
        size_t e = t.find_last_not_of("\r\n");
        if (e != std::string::npos) {
            size_t s = t.find_last_of('\n', e);
            std::string l = t.substr(s == std::string::npos ? 0 : s + 1, e - (s == std::string::npos ? 0 : s + 1) + 1);
            size_t c = l.find(": ");
            if (c != std::string::npos) l = l.substr(c + 2);
            lastCaller = l.substr(0, 60);
        }
    }
    int msgs = 0;
    for (auto& s : D.subs) msgs += (int)s.msgs.size();
    int files = 0;
    for (auto& d : D.dirs) files += (int)d.files.size();
    put(3, 5, "Last Caller   : " + lastCaller, 0x1F);
    put(3, 6, "Calls Today   : " + pad(S(D.st.callsToday), 10) + "Total Calls : " + pad(S(D.st.callernum), 10) + "Users : " + S(D.activeUsers()), 0x1F);
    put(3, 7, "Messages Today: " + pad(S(D.st.msgsToday), 10) + "Messages    : " + pad(S(msgs), 10) + "Conferences : " + S((long long)D.subs.size()), 0x1F);
    put(3, 8, "Uploads Today : " + pad(S(D.st.ulToday), 10) + "Files       : " + pad(S(files), 10) + "Sysop's mail: " + S(fwaiting()), 0x1F);
    std::string line = D.cfg.answer == 1 ? "Telnet, port " + S(D.cfg.telnetPort) : D.cfg.answer == 2 ? "Modem on " + D.cfg.comPort : "Off (C sets it up)";
    put(3, 10, "Answering     : " + line, 0x1F);
    put(46, 10, std::string("Sysop: ") + (sysop1() ? "available " : "busy      ") + "(Scroll Lock)", 0x1F);
    box(0, 12, 80, 10, 0x1B);
    put(2, 12, " Sysop functions ", 0x1E);
    static const char* left[] = {"Space  Log on (as a caller)", "F      Fast log on as the sysop", "A      Answer the phone now",
                                 "M      Read the sysop's mail", "U      Edit the users", "B      Edit the conferences"};
    static const char* right[] = {"C  Set up answering (Telnet / modem)", "D  Edit the file directories", "G  Edit the bulletins",
                                  "S  System statistics", "T  Terminal (ProComm Plus)", "Q  Quit (choose another look)"};
    for (int i = 0; i < 6; ++i) {
        put(4, 14 + i, left[i], 0x1F);
        put(42, 14 + i, right[i], 0x1F);
        scr[14 + i][4] = (uint16_t)((scr[14 + i][4] & 0xff) | (0x1E << 8));
        scr[14 + i][42] = (uint16_t)((scr[14 + i][42] & 0xff) | (0x1E << 8));
    }
    for (int x = 4; x < 9; ++x) scr[14][x] = (uint16_t)((scr[14][x] & 0xff) | (0x1E << 8));
    put(0, 23, pad("  Waiting for a caller ...", 80), 0x30);
    put(0, 24, pad("  " + std::string(kVersion) + " engine  -  PCBoard look  -  Node 1", 80), 0x30);
    cx = 26;
    cy = 23;
}
void Session::pcbWfc() {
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
            pcbWfcScreen();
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
void Session::pcbGetuser() {
    thisuser.sysstatus &= ~SS_ANSI;
    checkit = true;
    okmacro = false;
    nl();
    pcbColor(C_NORM);
    pl(std::string(kPcbVersion) + " - Node 1 - " + curspeed);
    nl();
    // graphics first, as PCBoard asked
    if (incom) {
        outstr("Do you want ANSI graphics (Enter)=yes? ");
        if (ny()) thisuser.sysstatus |= SS_ANSI | SS_COLOR;
    } else thisuser.sysstatus |= SS_ANSI | SS_COLOR;
    if (okansi()) outstr("\x1b[2J\x1b[H");
    else outchr(12);
    pcbColor(C_CYAN);
    pl("Welcome to " + D.cfg.systemName + "!");
    pcbColor(C_NORM);
    pl("Running " + std::string(kPcbVersion) + "   -   SysOp: " + D.cfg.sysopName);
    bool ok = false;
    int tries = 0;
    while (!ok && !hangup && tries < 4) {
        std::string first = pcbAsk("What is your first name? ", 25, true);
        if (first.empty()) continue;
        std::string last;
        if (first.find(' ') == std::string::npos) last = pcbAsk("What is your last name? ", 25, true);
        std::string name = trim(first + (last.empty() ? "" : " " + last));
        nl();
        pcbColor(C_NORM);
        pl("Checking Users ...");
        int un = finduser(name);
        if (un > 0) {
            User u = readUser(un);
            for (int t = 0; t < 3 && !ok; ++t) {
                std::string pw = pcbPassword("Password (Dots will echo)? ");
                if (pw == upper(u.pw)) ok = true;
                else {
                    pcbColor(C_RED);
                    pl("Incorrect Password!");
                    pcbColor(C_NORM);
                }
            }
            if (!ok) {
                ++D.users[un - 1].illegal;
                D.saveUsers();
                sl1("### Password failure for " + name);
                nl();
                pl("Sorry, your password is incorrect. Goodbye!");
                hangup = true;
                break;
            }
            usernum = un;
            thisuser = u;
            if (thisuser.sl == 255 && incom) {
                std::string sy = pcbPassword("SysOp Password? ");
                if (sy != upper(D.cfg.sysPassword)) {
                    pl("Incorrect.");
                    hangup = true;
                    break;
                }
            }
            changedsl();
        } else {
            pcbColor(C_RED);
            nl();
            pl(name + " not found in the user file.");
            pcbColor(C_NORM);
            pcbPrompt("(R)e-enter your name, (C)ontinue as a new user, or (G)oodbye? ");
            char c = onek("RCG\r");
            if (c == 'G') {
                hangup = true;
                break;
            }
            if (c == 'C') ok = pcbNewuser(name);
        }
        ++tries;
    }
    if (!ok) hangup = true;
    checkit = false;
    okmacro = true;
    checkHang();
}
bool Session::pcbNewuser(const std::string& name) {
    if (D.cfg.closed) {
        nl();
        pl("Sorry, this board is closed to new users.");
        hangup = true;
        return false;
    }
    if (!D.cfg.newUserPassword.empty()) {
        std::string np = pcbPassword("New user password? ");
        if (np != upper(D.cfg.newUserPassword)) {
            pl("Incorrect.");
            hangup = true;
            return false;
        }
    }
    nl();
    pcbColor(C_CYAN);
    pl("New User Registration - " + name);
    pcbColor(C_NORM);
    User u;
    u.name = name;
    u.realName = name;
    // PCBoard gave a new caller the security level the sysop set for new users, able to leave
    // messages: here the first auto-validation level
    u.sl = std::max(D.cfg.newUserSL, D.cfg.autoval[0].sl);
    u.dsl = std::max(D.cfg.newUserDSL, D.cfg.autoval[0].dsl);
    u.ar = D.cfg.autoval[0].ar;
    u.dar = D.cfg.autoval[0].dar;
    u.restrict = D.cfg.newUserRestrict;
    u.firston = date();
    u.sysstatus = (thisuser.sysstatus & (SS_ANSI | SS_COLOR)) | SS_PAUSE | SS_NSCAN_FILES;
    std::string city;
    while (city.empty() && !hangup) city = pcbAsk("City and State calling from? ", 24, true);
    u.note = city;
    std::string pw;
    while (!hangup) {
        pw = pcbPassword("Enter a password for yourself (Dots will echo)? ");
        if (pw.size() < 3) {
            pl("Your password must be at least 3 characters.");
            continue;
        }
        if (pcbPassword("Re-enter your password to verify? ") == pw) break;
        pl("The passwords do not match.");
    }
    u.pw = pw;
    std::string ph = pcbAsk("Business or data phone number? ", 13, true);
    u.callsign = ph.substr(0, 6);
    u.phone = pcbAsk("Home or voice phone number? ", 13, true);
    if (u.phone.empty()) u.phone = "000-000-0000";
    std::string pl0 = pcbAsk("Page length (lines per screen) (Enter)=24? ", 2, true);
    u.screenlines = pl0.empty() ? 24 : std::clamp(atoi(pl0.c_str()), 10, 60);
    if (pcbYes("Expert mode (no menus) (Enter)=no? ", false)) u.sysstatus |= SS_EXPERT;
    nl();
    if (!pcbYes("Is the information correct (Enter)=yes? ", true)) return pcbNewuser(name);
    u.num = (int)D.users.size() + 1;
    D.users.push_back(u);
    D.saveUsers();
    usernum = u.num;
    thisuser = u;
    sl1("*** New user: " + name + " - " + city);
    changedsl();
    nl();
    pcbColor(C_GREEN);
    pl("Welcome aboard! Your record has been saved.");
    pcbColor(C_NORM);
    return true;
}
void Session::pcbLogon() {
    if (date() != D.st.date1) D.beginDay();
    if (date() == thisuser.laston) ++thisuser.ontoday;
    else {
        thisuser.ontoday = 1;
        thisuser.timeontoday = 0.0;
        thisuser.extratime = 0.0;
        thisuser.posttoday = 0;
        thisuser.etoday = 0;
        thisuser.fsenttoday = 0;
    }
    ++thisuser.logons;
    cursub = 0;
    curdir = 0;
    msgreadlogon = 0;
    if (thisuser.sl != 255) {
        ++D.st.callernum;
        ++D.st.callsToday;
    }
    std::string s = S(D.st.callernum) + ": " + thisuser.name + " " + times() + " " + date() + "   " + curspeed;
    sl1("");
    sl1(s);
    {
        std::string lastonPath = D.gfiles() + "LASTON.TXT";
        std::vector<std::string> last;
        std::string t = D.readText(lastonPath);
        size_t i = 0;
        while (i < t.size()) {
            size_t e = t.find('\n', i);
            if (e == std::string::npos) e = t.size();
            std::string l = t.substr(i, e - i);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (!l.empty()) last.push_back(l);
            i = e + 1;
        }
        std::string o;
        size_t from = last.size() > 7 ? last.size() - 7 : 0;
        for (size_t k = from; k < last.size(); ++k) o += last[k] + "\r\n";
        o += s + "\r\n";
        if (thisuser.sl != 255) D.writeText(lastonPath, o);
    }
    timeon = timer();
    useron = true;
    screenlinest = std::max(10, thisuser.screenlines);
    nscandate = thisuser.daten;
    xdate = date();
    batch.clear();
    numbatchdl = 0;
    pcbStatus();
    nl();
    pcbColor(C_NORM);
    pl("Caller number : " + S(D.st.callernum));
    pl("Times on      : " + S(thisuser.logons));
    pl("Last on       : " + (thisuser.logons > 1 ? thisuser.laston : std::string("(first call)")));
    pl("Minutes today : " + S(pcbMinutes()));
    nl();
    pcbNews();
    rsm(usernum);
    int w = waiting(usernum);
    nl();
    pcbColor(C_CYAN);
    pl("Scanning the message base for mail ...");
    if (w) {
        pcbColor(C_YELLOW);
        pl("There " + std::string(w == 1 ? "is 1 message" : "are " + S(w) + " messages") + " addressed to you" + (B.flavor ? std::string(".") : std::string(" (Y reads them).")));
    } else pl("No mail is waiting for you.");
    pcbColor(C_NORM);
    D.saveStatus();
}
void Session::pcbNews() {
    pcbColor(C_YELLOW);
    pl((B.flavor ? "News - " : "NEWS - ") + D.cfg.systemName);
    pcbColor(C_NORM);
    std::string news = D.readText(D.gfiles() + "NEWS.TXT");
    if (news.empty() && B.flavor) {
        pl("  Welcome! ? shows the commands of each menu.");
    } else if (news.empty()) {
        pl("  Welcome! Messages are under (R)ead and (E)nter, files under (F), (D) and (U).");
        pl("  Conferences: (J)oin one - each has its own messages. (H) lists every command.");
    } else {
        bool abort = false, next = false;
        showText(news, abort, next, true);
    }
}

// ================================================================== the main prompt
void Session::pcbMenu() {
    if (okansi()) outstr("\x1b[2J\x1b[H");
    else nl();
    pcbColor(C_CYAN);
    std::string t = upper(pcbConfName(cursub)) + " COMMANDS - " + upper(D.cfg.systemName);
    pl(std::string((80 - t.size()) / 2, ' ') + t);
    pcbColor(C_BLUE);
    pl(" " + std::string(77, (char)196));
    static const char* rows[][3] = {
        {"MESSAGES", "FILES", "OTHER"},
        {"(E) Enter a Message", "(F) File Directories", "(B) Bulletins"},
        {"(R) Read Messages", "(D) Download a File", "(C) Comment to Sysop"},
        {"(Y) Your Personal Mail", "(U) Upload a File", "(O) Page the Sysop"},
        {"(Q) Quick Message Scan", "(L) Locate a File", "(I) Initial Welcome"},
        {"(K) Kill a Message", "(N) New Files Scan", "(V) View Settings"},
        {"(Z) Zippy Text Search", "(T) Transfer Protocol", "(W) Write User Info"},
        {"(J) Join a Conference", "(OPEN) Run a Door", "(M) Graphics On/Off"},
        {"(A) Abandon Conference", "(USER) List Users", "(X) Expert On/Off"},
        {"(NEWS) Show the News", "(WHO) Who is On", "(G) Goodbye"},
    };
    for (int r = 0; r < 10; ++r) {
        for (int c = 0; c < 3; ++c) {
            std::string s = rows[r][c];
            if (r == 0) {
                pcbColor(C_YELLOW);
                outstr("  " + pad(s, 24));
                continue;
            }
            size_t close = s.find(')');
            outstr("  ");
            pcbColor(C_WHITE);
            outstr(s.substr(0, close + 1));
            pcbColor(C_GREEN);
            outstr(pad(s.substr(close + 1), 24 - (close + 1)));
        }
        nl();
    }
    pcbColor(C_BLUE);
    pl(" " + std::string(77, (char)196));
    pcbColor(C_NORM);
}
void Session::pcbCommand() {
    tleft(true);
    checkHang();
    pcbStatus();
    if (!(thisuser.sysstatus & SS_EXPERT) && !pcbMenuShown) pcbMenu();
    pcbMenuShown = (thisuser.sysstatus & SS_EXPERT) != 0;
    nl();
    pcbColor(C_PROMPT);
    std::string conf = cursub == 0 ? "Main Board" : pcbConfName(cursub) + " (" + S(cursub) + ")";
    outstr("(" + S(pcbMinutes()) + " min. left) " + conf + " Command? ");
    pcbColor(C_WHITE);
    std::string line = input(60);
    pcbColor(C_NORM);
    std::vector<std::string> w = words(line);
    if (w.empty()) {
        pcbMenuShown = false;
        return;
    }
    std::string cmd = w[0];
    std::vector<std::string> args(w.begin() + 1, w.end());
    // "R5" is "R 5", as PCBoard read it
    if (cmd.size() > 1 && isalpha((unsigned char)cmd[0]) && isdigit((unsigned char)cmd[1])) {
        args.insert(args.begin(), cmd.substr(1));
        cmd = cmd.substr(0, 1);
    }
    std::string rest;
    for (auto& a : args) rest += (rest.empty() ? "" : " ") + a;
    pcbMenuShown = true;
    if (cmd == "A") pcbJoin("0", true);
    else if (cmd == "B" || cmd == "BLT") pcbBulletins(args);
    else if (cmd == "C") pcbEnter(1, "", "");
    else if (cmd == "D" || cmd == "DB") pcbDownload(args);
    else if (cmd == "E") pcbEnter(0, "", "");
    else if (cmd == "F") pcbFiles(args);
    else if (cmd == "G" || cmd == "BYE") pcbGoodbye(cmd == "BYE");
    else if (cmd == "H" || cmd == "?" || cmd == "HELP") pcbHelp(rest);
    else if (cmd == "I") {
        nl();
        pcbColor(C_CYAN);
        pl("Welcome to " + D.cfg.systemName + "!");
        pcbColor(C_NORM);
        pl("SysOp: " + D.cfg.sysopName + "   -   " + kPcbVersion);
        nl();
        pcbNews();
    } else if (cmd == "J") pcbJoin(rest, false);
    else if (cmd == "K") pcbKill(args);
    else if (cmd == "L") pcbLocate(rest, false);
    else if (cmd == "M") {
        thisuser.sysstatus ^= SS_ANSI | SS_COLOR;
        if (!okansi()) thisuser.sysstatus &= ~(SS_ANSI | SS_COLOR);
        nl();
        pl(std::string("Graphics mode is now ") + (okansi() ? "ON" : "OFF") + ".");
    } else if (cmd == "N") pcbNewFiles(rest);
    else if (cmd == "NEWS") {
        nl();
        pcbNews();
    } else if (cmd == "O") pcbPage();
    else if (cmd == "OPEN" || cmd == "DOOR" || cmd == "DOORS") pcbDoor(rest);
    else if (cmd == "P") {
        std::string n = args.empty() ? pcbAsk("Page length (0=continuous) (Enter)=no change? ", 2, true) : args[0];
        if (!n.empty()) {
            int v = atoi(n.c_str());
            if (v == 0) thisuser.sysstatus &= ~SS_PAUSE;
            else {
                thisuser.sysstatus |= SS_PAUSE;
                thisuser.screenlines = std::clamp(v, 10, 60);
                screenlinest = thisuser.screenlines;
            }
            pl("Page length is now " + std::string(v ? S(thisuser.screenlines) : std::string("continuous")) + ".");
        }
    } else if (cmd == "Q") pcbRead(args, true);
    else if (cmd == "R") pcbRead(args, false);
    else if (cmd == "T") pcbProtocol(rest);
    else if (cmd == "U") pcbUpload();
    else if (cmd == "USER" || cmd == "USERS") pcbUsers(rest);
    else if (cmd == "V") pcbView();
    else if (cmd == "VER") {
        nl();
        pl(std::string(kPcbVersion) + "   (c) Copyright Clark Development Company, Inc., 1985-1991");
        pl("RetroWrite's board engine: " + std::string(kVersion));
    } else if (cmd == "W") pcbWrite();
    else if (cmd == "WHO") {
        nl();
        pcbColor(C_YELLOW);
        pl("Node  Status              Name (City)");
        pl("====  ==================  ===============================================");
        pcbColor(C_NORM);
        pl("   1  Available for CHAT  " + thisuser.name + " (" + thisuser.note + ")");
    } else if (cmd == "CHAT") {
        nl();
        pl("There are no other nodes to chat with. (O) pages the sysop.");
    } else if (cmd == "X") {
        thisuser.sysstatus ^= SS_EXPERT;
        nl();
        pl(std::string("Expert mode is now ") + ((thisuser.sysstatus & SS_EXPERT) ? "ON" : "OFF") + ".");
    } else if (cmd == "Y") pcbMail();
    else if (cmd == "Z") pcbZippy(rest);
    else if (cmd == "4" && cs()) {  // the sysop's own: the WWIV editors
        nl();
        pl("Sysop functions: 1 users  2 conferences  3 directories");
        char c = onek("123Q\r");
        if (c == '1') uedit(usernum);
        else if (c == '2') boardedit();
        else if (c == '3') dlboardedit();
        changedsl();
    } else {
        nl();
        pcbColor(C_RED);
        pl("Invalid Entry!  Please try again, " + thisuser.name.substr(0, thisuser.name.find(' ')) + " ...");
        pcbColor(C_NORM);
        pcbMenuShown = true;
    }
}
void Session::pcbHelp(const std::string& topic) {
    struct H {
        const char* cmd;
        const char* text;
    };
    static const H help[] = {
        {"A", "Abandon the conference you are in and return to the Main Board."},
        {"B", "Bulletins: B lists them, B 2 shows bulletin 2."},
        {"C", "Comment to the sysop: a private message to the operator of the board."},
        {"D", "Download: D FILENAME.EXT (wildcards work). You choose the protocol."},
        {"E", "Enter a message: to ALL (public, in this conference) or to a caller (receiver only)."},
        {"F", "File directories: F lists them, F 2 lists directory 2, F A lists them all."},
        {"G", "Goodbye: log off (BYE logs off without asking)."},
        {"I", "The initial welcome and the news, again."},
        {"J", "Join a conference: J lists them, J 2 joins conference 2."},
        {"K", "Kill a message you wrote: K 15."},
        {"L", "Locate files by name in every directory: L *.ZIP"},
        {"M", "Graphics (ANSI colour) on or off."},
        {"N", "New files since your last call, or since a date: N 10-01-26"},
        {"O", "Page the sysop for a chat."},
        {"OPEN", "Run a door (an on-line program): OPEN lists them, OPEN 1 runs the first."},
        {"P", "Page length: P 24, or P 0 for no pauses."},
        {"Q", "Quick scan: the messages of this conference, one line each."},
        {"R", "Read messages: R 5 reads from 5 on, R + reads what you haven't, R - backwards, R Y those to you."},
        {"T", "Transfer protocol: T Z for Zmodem, T X Xmodem, T C Xmodem-CRC, T Y Ymodem, T A ASCII."},
        {"U", "Upload a file to a file directory."},
        {"USER", "List the users, or those matching: USER SMITH"},
        {"V", "View your settings and statistics."},
        {"W", "Write (change) your city, phone numbers and password."},
        {"WHO", "Who is on each node."},
        {"X", "Expert mode on or off (no menus)."},
        {"Y", "Your personal mail: messages to you in any conference."},
        {"Z", "Zippy scan: search the messages of this conference for text: Z MODEM"},
    };
    nl();
    std::string t = upper(trim(topic));
    if (!t.empty()) {
        for (auto& h : help)
            if (t == h.cmd) {
                pcbColor(C_YELLOW);
                outstr(std::string(h.cmd) + " - ");
                pcbColor(C_NORM);
                pl(h.text);
                return;
            }
    }
    pcbColor(C_CYAN);
    pl("Commands (H CMD explains one; commands can be stacked: R 5 +, J 2, D FILE.ZIP):");
    pcbColor(C_NORM);
    bool abort = false, next = false;
    for (auto& h : help) {
        std::string l = "  " + pad(h.cmd, 5) + " " + h.text;
        plan(l.substr(0, 79), abort, next);
        if (abort) break;
    }
}

// ================================================================== conferences
void Session::pcbJoin(const std::string& arg, bool abandon) {
    if (abandon) {
        nl();
        if (cursub != 0) pl(pcbConfName(cursub) + " (" + S(cursub) + ") Conference Abandoned");
        cursub = 0;
        pl("Main Board (0) Joined");
        return;
    }
    std::string a = trim(arg);
    if (a.empty()) {
        nl();
        pcbColor(C_YELLOW);
        pl(" Num  Conference                       Messages  Status");
        pl(" ===  ===============================  ========  ===========");
        pcbColor(C_NORM);
        for (int i = 0; i < (int)usub.size(); ++i) {
            int sn = usub[i].subnum;
            pl(rpad(S(i), 4) + "  " + pad(pcbConfName(i), 31) + "  " + rpad(S((long long)D.subs[sn].msgs.size()), 8) + "  " +
               (i == cursub ? "<- you are here" : thisuser.sl >= D.subs[sn].postSL ? "Read/Write" : "Read Only"));
        }
        a = pcbAsk("Conference number to join (Enter)=none? ", 3, true);
        if (a.empty()) return;
    }
    int n = atoi(a.c_str());
    if (!isdigit((unsigned char)a[0]) || n < 0 || n >= (int)usub.size()) {
        nl();
        pl("Invalid conference number.");
        return;
    }
    cursub = n;
    nl();
    pcbColor(C_GREEN);
    pl(pcbConfName(cursub) + " (" + S(cursub) + ") Conference Joined");
    pcbColor(C_NORM);
}

// ================================================================== messages
void Session::pcbHeader(const std::string& to, const std::string& from, const std::string& subj, long long date, int num, int of,
                        const std::string& status, const std::string& conf) {
    nl();
    auto line = [&](const std::string& l1, const std::string& v1, const std::string& l2, const std::string& v2) {
        pcbColor(C_CYAN);
        outstr(l1);
        pcbColor(C_WHITE);
        outstr(pad(v1, 36 - l1.size()));
        pcbColor(C_CYAN);
        outstr(l2);
        pcbColor(C_WHITE);
        outstr(v2);
        nl();
    };
    line("  Date: ", pcbDate(date), "Number: ", S(num) + (of ? " of " + S(of) : ""));
    line("    To: ", to, "Refer#: ", "NONE");
    line("  From: ", from, "  Read: ", status == "RECEIVER ONLY" ? "NO" : "(N/A)");
    line("  Subj: ", subj, "Status: ", status);
    line("  Conf: ", conf, "", "");
    pcbColor(C_NORM);
    nl();
}
// R and Q: read or scan the messages of the conference
void Session::pcbRead(const std::vector<std::string>& args0, bool quick) {
    int sn = subOf(cursub);
    if (sn < 0) return;
    Sub& sb = D.subs[sn];
    if (sb.msgs.empty()) {
        nl();
        pl("There are no messages in this conference.");
        return;
    }
    int hi = sb.msgs.back().id, lo = sb.msgs.front().id;
    int& lastRead = thisuser.qscnptr[sb.key];
    std::vector<std::string> args = args0;
    if (args.empty()) {
        nl();
        pcbColor(C_NORM);
        pl("Messages in this conference: " + S(lo) + " to " + S(hi) + "    Last read: " + S(lastRead));
        std::string a = pcbAsk(quick ? "Scan from (" + S(lo) + "-" + S(hi) + "), (+)=new, (Enter)=none? "
                                     : "Read (" + S(lo) + "-" + S(hi) + "), (+)=new, (-)=backwards, (Y)=yours, (Enter)=none? ",
                               20, true);
        args = words(a);
        if (args.empty()) return;
    }
    bool back = false, mineOnly = false;
    int start = lastRead + 1;
    for (auto& a : args) {
        if (a == "+") start = lastRead + 1;
        else if (a == "-") back = true;
        else if (a == "Y") {
            mineOnly = true;
            start = lo;
        } else if (a == "S") start = lastRead + 1;
        else if (isdigit((unsigned char)a[0])) start = atoi(a.c_str());
    }
    if (back && start > hi) start = hi;
    auto idx = [&](int id) {  // the message at or after (before, backwards) id
        if (back) {
            for (int i = (int)sb.msgs.size() - 1; i >= 0; --i)
                if (sb.msgs[i].id <= id) return i;
            return -1;
        }
        for (int i = 0; i < (int)sb.msgs.size(); ++i)
            if (sb.msgs[i].id >= id) return i;
        return -1;
    };
    int i = idx(start);
    if (i < 0) {
        nl();
        pl(quick ? "No messages to scan." : "No more messages.");
        return;
    }
    if (quick) {
        nl();
        pcbColor(C_YELLOW);
        pl("  Msg#   From                  Subject                          Date");
        pl("  =====  ====================  ===============================  ========");
        pcbColor(C_NORM);
        bool abort = false, next = false;
        for (; i < (int)sb.msgs.size() && !abort; ++i) {
            const Msg& m = sb.msgs[i];
            std::string l = "  " + rpad(S(m.id), 5) + "  " + pad(upper(m.from), 20) + "  " + pad(m.title, 31) + "  " + pcbDate(m.date).substr(0, 8);
            plan(l, abort, next);
        }
        return;
    }
    while (i >= 0 && i < (int)sb.msgs.size() && !hangup) {
        const Msg& m = sb.msgs[i];
        if (mineOnly && upper(m.from).find(thisuser.name) == std::string::npos) {
            i += back ? -1 : 1;
            continue;
        }
        pcbHeader("ALL", upper(m.from), m.title, m.date, m.id, hi, "PUBLIC MESSAGE", pcbConfName(cursub) + " (" + S(cursub) + ")");
        bool abort = false;
        for (const std::string& l : m.text) {
            pla(l, abort);
            if (abort) break;
        }
        if (m.id > lastRead) lastRead = m.id;
        ++msgreadlogon;
        ++thisuser.msgread;
        tleft(true);
        pcbStatus();
        pcbPrompt("(" + S(pcbMinutes()) + " min. left) (H)elp, (" + S(lo) + "-" + S(hi) + "), Message Read Command? ");
        std::string c = trim(input(20));
        pcbColor(C_NORM);
        if (c.empty() || c == "+") i += back ? -1 : 1;
        else if (c == "-") i -= back ? -1 : 1;
        else if (c == "Q") return;
        else if (c == "A") continue;
        else if (c == "RE" || c == "R") {
            pcbEnter(0, m.title, upper(m.from));
            i += back ? -1 : 1;
        } else if (c == "H") {
            nl();
            pl("(Enter) or + next, - previous, a number jumps there, A again, RE reply, K kill (yours), Q quit");
        } else if (c == "K") {
            if (m.fromNum == usernum || cs()) {
                int id = m.id;
                sb.msgs.erase(sb.msgs.begin() + i);
                D.saveSub(sn);
                pl("Message " + S(id) + " killed.");
                if (sb.msgs.empty()) return;
                if (i >= (int)sb.msgs.size()) i = (int)sb.msgs.size() - 1;
            } else pl("You can only kill your own messages.");
        } else if (isdigit((unsigned char)c[0])) {
            int j = idx(atoi(c.c_str()));
            if (j >= 0) i = j;
        } else i += back ? -1 : 1;
    }
    nl();
    pl("End of messages in " + pcbConfName(cursub) + ".");
}
// the line editor PCBoard showed: numbered lines, then the Text Entry Command
bool Session::pcbEditor(std::vector<std::string>& text) {
    nl();
    pcbColor(C_GREEN);
    pl("Enter your text.  (Enter) alone to end.  (72 chars/line, 99 lines maximum)");
    pcbColor(C_CYAN);
    pl("   (----|----|----|----|----|----|----|----|----|----|----|----|----|----|-)");
    pcbColor(C_NORM);
    std::string roll;
    auto typeLines = [&](size_t at) {
        while (text.size() < 99 && !hangup) {
            pcbColor(C_YELLOW);
            outstr(rpad(S((long long)at + 1), 3) + ": ");
            pcbColor(C_WHITE);
            std::string l;
            inli(l, roll, 72, true);
            pcbColor(C_NORM);
            if (l.empty() && roll.empty()) break;
            text.insert(text.begin() + (long)at, l);
            ++at;
        }
    };
    typeLines(text.size());
    for (;;) {
        checkHang();
        std::string c = pcbAsk("Text Entry Command (A)bort, (C)ontinue, (D)elete, (E)dit, (I)nsert, (L)ist, (S)ave, (H)elp? ", 6, true);
        std::vector<std::string> w = words(c);
        std::string k = w.empty() ? "" : w[0];
        int n = w.size() > 1 ? atoi(w[1].c_str()) : (k.size() > 1 ? atoi(k.c_str() + 1) : 0);
        if (!k.empty()) k = k.substr(0, 1);
        if (k == "A") {
            if (pcbYes("Abort the message (Enter)=no? ", false)) return false;
        } else if (k == "C") typeLines(text.size());
        else if (k == "S") return !text.empty();
        else if (k == "L") {
            bool abort = false;
            for (size_t i = 0; i < text.size() && !abort; ++i) pla(rpad(S((long long)i + 1), 3) + ": " + text[i], abort);
        } else if (k == "D" || k == "E" || k == "I") {
            if (n <= 0) n = atoi(pcbAsk("Line number? ", 2, true).c_str());
            if (n <= 0 || n > (int)text.size() + (k == "I" ? 1 : 0)) {
                pl("No such line.");
                continue;
            }
            if (k == "D") text.erase(text.begin() + n - 1);
            else if (k == "E") {
                pl(rpad(S(n), 3) + ": " + text[n - 1]);
                outstr(rpad(S(n), 3) + ": ");
                std::string l;
                std::string r;
                inli(l, r, 72, true);
                text[n - 1] = l;
            } else typeLines((size_t)n - 1);
        } else if (k == "H") {
            nl();
            pl("A abort, C continue typing, D n delete line n, E n retype line n, I n insert before line n,");
            pl("L list the message, S save it.");
        }
    }
}
void Session::pcbEnter(int toUser, const std::string& reTitle, const std::string& reTo) {
    nl();
    std::string to = reTo;
    int un = toUser;
    if (toUser == 1) {
        to = upper(D.users[0].name);
        pcbColor(C_CYAN);
        pl("Comment to the sysop (" + to + ") - a private message.");
        pcbColor(C_NORM);
    } else if (to.empty()) {
        to = pcbAsk("To (Enter)='ALL'? ", 30, true);
        if (to.empty()) to = "ALL";
    }
    if (to != "ALL" && un == 0) {
        un = finduser(to);
        if (un <= 0) {
            pl(to + " is not a user of this board; the message will be to ALL.");
            to = "ALL";
            un = 0;
        }
    }
    std::string subj = reTitle.empty() ? "" : (reTitle.rfind("RE: ", 0) == 0 ? reTitle : "RE: " + reTitle);
    std::string s = pcbAsk("Subject (Enter)=" + (subj.empty() ? std::string("abort") : subj) + "? ", 25, false);
    if (!s.empty()) subj = s;
    if (subj.empty()) return;
    bool priv = un > 0;
    int csn = subOf(cursub);
    bool canPost = csn >= 0 && thisuser.sl >= D.subs[csn].postSL && !(thisuser.restrict & R_POST);
    if (un > 0 && toUser == 0 && canPost) {
        pcbPrompt("Message Security (Enter)=Receiver Only, (P)ublic? ");
        char c = onek("P\r");
        priv = c != 'P';
    }
    if (!priv && !canPost) {
        pl("Sorry, you can't enter messages in this conference.");
        return;
    }
    std::vector<std::string> text;
    if (!pcbEditor(text)) {
        pl("Message aborted.");
        return;
    }
    nl();
    if (priv) {
        Mail m;
        m.id = D.nextMail++;
        m.fromNum = usernum;
        m.toNum = un;
        m.from = thisuser.name;
        m.title = subj;
        m.date = D.now();
        m.text = text;
        D.mail.push_back(m);
        D.saveMail();
        if (un == 1) {
            ++D.st.fbToday;
            ++thisuser.feedbacksent;
        } else {
            ++D.st.emailToday;
            ++thisuser.emailsent;
            ++thisuser.etoday;
        }
        D.saveStatus();
        sysoplog("Private message to " + to);
        pl("Saving Message ...  (receiver only, to " + to + ")");
        return;
    }
    int sn = subOf(cursub);
    if (sn < 0) return;
    Sub& sb = D.subs[sn];
    if (thisuser.sl < sb.postSL || (thisuser.restrict & R_POST)) {
        pl("Sorry, you can't enter messages in this conference.");
        return;
    }
    if (to != "ALL") text.insert(text.begin(), "(To: " + to + ")");
    Msg p;
    p.title = subj;
    p.from = thisuser.name;
    p.fromNum = usernum;
    p.id = sb.nextId++;
    p.date = D.now();
    p.text = text;
    if ((int)sb.msgs.size() >= sb.maxMsgs) sb.msgs.erase(sb.msgs.begin());
    sb.msgs.push_back(p);
    D.saveSub(sn);
    ++thisuser.msgpost;
    ++thisuser.posttoday;
    ++D.st.msgsToday;
    D.saveStatus();
    sysoplog("+" + subj + " in " + pcbConfName(cursub));
    pcbColor(C_GREEN);
    pl("Saving Message ...  Message number " + S(p.id) + " in " + pcbConfName(cursub) + ".");
    pcbColor(C_NORM);
}
void Session::pcbKill(const std::vector<std::string>& args) {
    int sn = subOf(cursub);
    if (sn < 0) return;
    std::string a = args.empty() ? pcbAsk("Message number to kill (Enter)=none? ", 6, true) : args[0];
    if (a.empty()) return;
    int id = atoi(a.c_str());
    Sub& sb = D.subs[sn];
    for (size_t i = 0; i < sb.msgs.size(); ++i)
        if (sb.msgs[i].id == id) {
            if (sb.msgs[i].fromNum != usernum && !cs()) {
                pl("Sorry, you can only kill messages you wrote.");
                return;
            }
            sb.msgs.erase(sb.msgs.begin() + (long)i);
            D.saveSub(sn);
            pl("Message " + S(id) + " killed.");
            return;
        }
    pl("Message " + S(id) + " was not found in this conference.");
}
void Session::pcbMail() {
    std::vector<int> ids;
    for (const Mail& m : D.mail)
        if (m.toNum == usernum) ids.push_back(m.id);
    nl();
    if (ids.empty()) {
        pl("No messages are addressed to you.");
        return;
    }
    pcbColor(C_CYAN);
    pl("Personal mail: " + S((long long)ids.size()) + " message(s).");
    pcbColor(C_NORM);
    for (size_t k = 0; k < ids.size() && !hangup; ++k) {
        const Mail* mp = nullptr;
        for (const Mail& m : D.mail)
            if (m.id == ids[k]) mp = &m;
        if (!mp) continue;
        Mail m = *mp;
        pcbHeader(thisuser.name, upper(m.from), m.title, m.date, (int)k + 1, (int)ids.size(), "RECEIVER ONLY", "E-MAIL");
        bool abort = false;
        for (const std::string& l : m.text) {
            pla(l, abort);
            if (abort) break;
        }
        pcbStatus();
        pcbPrompt("(H)elp, (R)eply, (K)ill, (Enter)=next, (Q)uit, Message Read Command? ");
        std::string c = trim(input(4));
        pcbColor(C_NORM);
        if (c == "Q") return;
        if (c == "K") {
            delmail(m.id);
            pl("Message killed.");
        } else if (c == "R" || c == "RE") {
            int from = m.fromNum;
            if (from > 0 && from <= (int)D.users.size()) pcbEnter(from == 1 ? 1 : from, m.title, upper(D.users[from - 1].name));
        } else if (c == "H") {
            pl("(Enter) next, R reply, K kill, Q quit");
            --k;
        }
    }
    nl();
    pl("End of your mail.");
}
void Session::pcbZippy(const std::string& arg) {
    std::string t = upper(trim(arg));
    if (t.empty()) t = upper(pcbAsk("Text to scan for (Enter)=none? ", 30, true));
    if (t.empty()) return;
    int sn = subOf(cursub);
    if (sn < 0) return;
    nl();
    pl("Scanning " + pcbConfName(cursub) + " for \"" + t + "\" ...");
    bool abort = false, next = false;
    int found = 0;
    for (const Msg& m : D.subs[sn].msgs) {
        bool hit = upper(m.title).find(t) != std::string::npos || upper(m.from).find(t) != std::string::npos;
        for (const std::string& l : m.text) hit = hit || upper(l).find(t) != std::string::npos;
        if (!hit) continue;
        ++found;
        plan("  " + rpad(S(m.id), 5) + "  " + pad(upper(m.from), 20) + "  " + m.title, abort, next);
        if (abort) break;
    }
    pl(S(found) + " message(s) found.  (R and the number reads one.)");
}

// ================================================================== bulletins
void Session::pcbBulletins(const std::vector<std::string>& args) {
    if (D.gsecs.empty()) {
        nl();
        pl("There are no bulletins.");
        return;
    }
    const GSection& g = D.gsecs[0];
    std::vector<GFile> l = D.gfileList(g);
    auto list = [&] {
        nl();
        pcbColor(C_YELLOW);
        pl("Bulletins - " + g.name);
        pcbColor(C_NORM);
        for (size_t i = 0; i < l.size(); ++i) pl("  " + rpad(S((long long)i + 1), 2) + ")  " + l[i].desc);
    };
    std::vector<std::string> a = args;
    if (a.empty()) {
        list();
        std::string s = pcbAsk("Bulletin # (1-" + S((long long)l.size()) + "), (L)ist, (Enter)=none? ", 3, true);
        a = words(s);
    }
    for (auto& s : a) {
        if (s == "L") {
            list();
            continue;
        }
        int n = atoi(s.c_str());
        if (n < 1 || n > (int)l.size()) {
            pl("No bulletin " + s + ".");
            continue;
        }
        nl();
        printfile(g.key + "/" + l[n - 1].name);
    }
}

// ================================================================== files
void Session::pcbListDir(int ud, bool& abort, const std::string& onlyNewSince, const std::string& match) {
    int dn = dirOf(ud);
    if (dn < 0) return;
    const Dir& d = D.dirs[dn];
    bool next = false;
    nl();
    pcbColor(C_YELLOW);
    plan(" Directory " + S((long long)ud + 1) + " - " + d.name, abort, next);
    pcbColor(C_CYAN);
    plan(" Filename       Size      Date    Description of File Contents", abort, next);
    plan(" ============ ========  ========  ==============================================", abort, next);
    pcbColor(C_NORM);
    int n = 0;
    for (const FileRec& f : d.files) {
        if (abort) break;
        if (!onlyNewSince.empty() && f.daten < atoll(onlyNewSince.c_str())) continue;
        if (!match.empty()) {
            bool hit = upper(f.desc).find(match) != std::string::npos || upper(f.name).find(match) != std::string::npos;
            if (!hit) continue;
        }
        ++n;
        std::string date = f.date.size() == 8 ? f.date.substr(0, 2) + "-" + f.date.substr(3, 2) + "-" + f.date.substr(6, 2) : f.date;
        pcbColor(C_WHITE);
        outstr(" " + pad(f.name, 12) + " ");
        pcbColor(C_GREEN);
        outstr(rpad(S((long long)f.size), 8) + "  " + pad(date, 8) + "  ");
        pcbColor(C_NORM);
        plan(f.desc.substr(0, 46), abort, next);
    }
    if (!n) plan("   (no files)", abort, next);
}
void Session::pcbFiles(const std::vector<std::string>& args0) {
    std::vector<std::string> a = args0;
    if (udir.empty()) {
        nl();
        pl("There are no file directories.");
        return;
    }
    if (a.empty()) {
        nl();
        pcbColor(C_YELLOW);
        pl("File Directories:");
        pcbColor(C_NORM);
        for (int i = 0; i < (int)udir.size(); ++i) {
            int dn = udir[i].subnum;
            pl("  " + rpad(S(i + 1), 2) + ")  " + pad(D.dirs[dn].name, 40) + rpad(S((long long)D.dirs[dn].files.size()), 5) + " files");
        }
        std::string s = pcbAsk("Directory # (1-" + S((long long)udir.size()) + "), (A)ll, (N)ew, (Z)ippy, (Enter)=none? ", 10, true);
        a = words(s);
        if (a.empty()) return;
    }
    bool abort = false;
    for (auto& s : a) {
        if (abort) break;
        if (s == "A") {
            for (int i = 0; i < (int)udir.size() && !abort; ++i) pcbListDir(i, abort, "", "");
        } else if (s == "N") {
            pcbNewFiles("");
            return;
        } else if (s == "Z") {
            std::string t = upper(pcbAsk("Text to search for (Enter)=none? ", 30, true));
            if (t.empty()) return;
            for (int i = 0; i < (int)udir.size() && !abort; ++i) pcbListDir(i, abort, "", t);
        } else {
            int n = atoi(s.c_str());
            if (n < 1 || n > (int)udir.size()) {
                pl("No directory " + s + ".");
                continue;
            }
            curdir = n - 1;
            pcbListDir(n - 1, abort, "", "");
        }
    }
}
void Session::pcbNewFiles(const std::string& since) {
    long long t = nscandate;
    std::string s = trim(since);
    if (!s.empty() && s.size() >= 8) {
        struct tm tmv = {};
        tmv.tm_mon = atoi(s.substr(0, 2).c_str()) - 1;
        tmv.tm_mday = atoi(s.substr(3, 2).c_str());
        int y = atoi(s.substr(6, 2).c_str());
        tmv.tm_year = y < 70 ? y + 100 : y;
        t = (long long)mktime(&tmv);
    }
    nl();
    pl("New files since " + pcbDate(t).substr(0, 8) + ":");
    bool abort = false;
    for (int i = 0; i < (int)udir.size() && !abort; ++i) pcbListDir(i, abort, S(t), "");
}
void Session::pcbLocate(const std::string& arg, bool quiet) {
    (void)quiet;
    std::string spec = upper(trim(arg));
    if (spec.empty()) spec = upper(pcbAsk("Filename to search for (wildcards OK) (Enter)=none? ", 12, true));
    if (spec.empty()) return;
    if (spec.find('.') == std::string::npos) spec += ".*";
    std::string a = align(spec);
    nl();
    bool abort = false, next = false;
    int found = 0;
    for (int i = 0; i < (int)udir.size() && !abort; ++i) {
        int dn = udir[i].subnum;
        for (const FileRec& f : D.dirs[dn].files) {
            if (!compare(a, align(f.name))) continue;
            ++found;
            plan(" " + pad(f.name, 12) + " " + rpad(S((long long)f.size), 8) + "  Dir " + rpad(S(i + 1), 2) + "  " + f.desc.substr(0, 40), abort, next);
            if (abort) break;
        }
    }
    pl(S(found) + " file(s) found.");
}
void Session::pcbDownload(const std::vector<std::string>& args) {
    std::vector<std::string> a = args;
    if (a.empty()) {
        std::string s = pcbAsk("Filename(s) to download (Enter)=none? ", 40, true);
        a = words(s);
        if (a.empty()) return;
    }
    nl();
    pcbColor(C_CYAN);
    pl("Default protocol: " + pcbProtoName(thisuser.defprot));
    pcbColor(C_NORM);
    for (auto& spec0 : a) {
        std::string spec = spec0;
        if (spec.find('.') == std::string::npos) spec += ".*";
        std::string al = align(spec);
        bool any = false;
        for (int i = 0; i < (int)udir.size() && !any; ++i) {
            int r = tryToDownload(al, udir[i].subnum, true);
            if (r != 0) any = true;
            if (r < 0) return;
        }
        if (!any) pl(spec + " was not found.  (L locates files.)");
    }
}
void Session::pcbUpload() {
    if (udir.empty()) return;
    nl();
    int def = std::clamp(curdir, 0, (int)udir.size() - 1);
    for (int i = 0; i < (int)udir.size(); ++i) pl("  " + rpad(S(i + 1), 2) + ")  " + D.dirs[udir[i].subnum].name);
    std::string s = pcbAsk("Upload to which directory (Enter)=" + S(def + 1) + "? ", 3, true);
    int n = s.empty() ? def + 1 : atoi(s.c_str());
    if (n < 1 || n > (int)udir.size()) return;
    upload(udir[n - 1].subnum);
}
std::string Session::pcbProtoName(int p) {
    switch (p) {
        case 1: return "(A) ASCII";
        case 2: return "(X) Xmodem (checksum)";
        case 3: return "(C) Xmodem/CRC";
        case 4: return "(Y) Ymodem";
        case 6: return "(Z) Zmodem";
    }
    return "(none - asked each time)";
}
void Session::pcbProtocol(const std::string& arg) {
    std::string a = upper(trim(arg));
    if (a.empty()) {
        nl();
        for (int p : {1, 2, 3, 4, 6}) pl("  " + pcbProtoName(p));
        a = pcbAsk("Default protocol desired (Enter)=no change? ", 1, true);
        if (a.empty()) return;
    }
    int p = a == "A" ? 1 : a == "X" ? 2 : a == "C" ? 3 : a == "Y" ? 4 : a == "Z" ? 6 : -1;
    if (p < 0) {
        pl("Invalid protocol.");
        return;
    }
    thisuser.defprot = p;
    pl("Default protocol is now " + pcbProtoName(p) + ".");
}

// ================================================================== other commands
void Session::pcbPage() {
    nl();
    if (!sysop2() || (thisuser.restrict & R_CHAT)) {
        pcbColor(C_RED);
        pl("Sorry, the sysop is not available. (C) leaves a comment.");
        pcbColor(C_NORM);
        return;
    }
    outstr("Paging " + D.cfg.sysopName + " ");
    chatcall = true;
    chatreason = "PCBoard page from " + thisuser.name;
    H.paging(true);
    sysoplog("Paged the sysop");
    pcbStatus();
    for (int i = 0; i < 10 && !hangup; ++i) {
        outchr('.');
        sleepMs(500);
        if (chatting) break;
    }
    nl();
    pl("The sysop has been paged; F10 at the console starts the chat.");
}
void Session::pcbDoor(const std::string& arg) {
    nl();
    if (D.chains.empty()) {
        pl("Sorry, no DOORs are available.");
        return;
    }
    std::string a = trim(arg);
    if (a.empty()) {
        pcbColor(C_YELLOW);
        pl("DOORs available:");
        pcbColor(C_NORM);
        for (size_t i = 0; i < D.chains.size(); ++i) pl("  " + rpad(S((long long)i + 1), 2) + ")  " + D.chains[i].desc);
        a = pcbAsk("DOOR number to open (Enter)=none? ", 3, true);
        if (a.empty()) return;
    }
    int n = atoi(a.c_str());
    if (n < 1 || n > (int)D.chains.size()) {
        pl("No such DOOR.");
        return;
    }
    pl("Opening DOOR " + S(n) + " - " + D.chains[n - 1].desc + " ...");
    runChain(n - 1);
    pl("Returning to " + D.cfg.systemName + " ...");
}
void Session::pcbUsers(const std::string& arg) {
    std::string m = upper(trim(arg));
    nl();
    pcbColor(C_YELLOW);
    pl(" Name                          City                      Last On   Times On");
    pl(" ============================  ========================  ========  ========");
    pcbColor(C_NORM);
    bool abort = false, next = false;
    for (int n : namesList()) {
        const User& u = D.users[n - 1];
        if (!m.empty() && u.name.find(m) == std::string::npos) continue;
        plan(" " + pad(u.name, 28) + "  " + pad(u.note, 24) + "  " + pad(u.laston, 8) + "  " + rpad(S(u.logons), 8), abort, next);
        if (abort) break;
    }
}
void Session::pcbView() {
    nl();
    pcbColor(C_CYAN);
    pl("Settings and statistics for " + thisuser.name);
    pcbColor(C_NORM);
    auto row = [&](const std::string& l, const std::string& v) {
        pcbColor(C_GREEN);
        outstr("  " + pad(l, 26));
        pcbColor(C_WHITE);
        pl(v);
        pcbColor(C_NORM);
    };
    row("City / State", thisuser.note);
    row("Home / Voice phone", thisuser.phone);
    row("Security level", S(thisuser.sl));
    row("Times on", S(thisuser.logons));
    row("Last on", thisuser.laston);
    row("Messages left / read", S(thisuser.msgpost) + " / " + S(thisuser.msgread));
    row("Uploads / Downloads", S(thisuser.uploaded) + " / " + S(thisuser.downloaded) + "   (" + S(thisuser.uk) + "k / " + S(thisuser.dk) + "k)");
    row("Page length", (thisuser.sysstatus & SS_PAUSE) ? S(thisuser.screenlines) : std::string("continuous"));
    row("Graphics", okansi() ? "ON (ANSI)" : "OFF");
    row("Expert mode", (thisuser.sysstatus & SS_EXPERT) ? "ON" : "OFF");
    row("Default protocol", pcbProtoName(thisuser.defprot));
    row("Minutes left today", S(pcbMinutes()));
    row("Conference", pcbConfName(cursub) + " (" + S(cursub) + ")");
}
void Session::pcbWrite() {
    nl();
    pcbColor(C_CYAN);
    pl("Write user information (Enter keeps what you have)");
    pcbColor(C_NORM);
    std::string s = pcbAsk("City and State [" + thisuser.note + "]? ", 24, true);
    if (!s.empty()) thisuser.note = s;
    s = pcbAsk("Home / voice phone [" + thisuser.phone + "]? ", 13, true);
    if (!s.empty()) thisuser.phone = s;
    if (pcbYes("Change your password (Enter)=no? ", false)) {
        std::string a = pcbPassword("New password (Dots will echo)? ");
        if (a.size() >= 3 && pcbPassword("Re-enter it to verify? ") == a) {
            thisuser.pw = a;
            pl("Password changed.");
        } else pl("Password not changed.");
    }
    writeUser(usernum, thisuser);
    pl("Your record has been updated.");
}
void Session::pcbGoodbye(bool fast) {
    if (!fast) {
        if (batch.size()) pl("You have files marked for download.");
        if (!pcbYes("Log off now (Enter)=yes? ", true)) return;
    }
    nl();
    pcbColor(C_CYAN);
    pl("Thanks for calling " + D.cfg.systemName + ", " + thisuser.name + "!");
    pcbColor(C_NORM);
    long mins = (long)((timer() - timeon) / 60.0);
    pl("Minutes used: " + S(mins) + "      " + D.times() + "  " + D.date());
    pl(std::string(kPcbVersion) + " - Node 1 - Logging off ...");
    nl();
    flushRemote();
    sleepMs(500);
    hangup = true;
    throw Hangup{};
}

}  // namespace wwiv
