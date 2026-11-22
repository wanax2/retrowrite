// wwivcall.cpp - a call to WWIV 4.12: main() and the WFC loop (getcaller), the NN: / PW: / PH:
// logon (getuser), the new-user application, logon() with its last callers, auto-message and
// stats, logoff(), the main menu (mainmenu) with its //commands, and the commands it runs: the
// auto-message, the BBS list, killing old E-mail, the user list, voting, G-files, defaults,
// your info and the on-line programs. From BBS.C, BBSUTL.C, NEWUSER.C, MISCCMD.C, DEFAULTS.C,
// GFILES.C and BBSUTL1.C.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include "wwivsess.h"
#include "xfer.h"

namespace wwiv {

namespace {
std::string S(long long v) { return std::to_string(v); }
std::string upper(std::string s) {
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> v;
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find('\n', i);
        if (e == std::string::npos) e = s.size();
        std::string l = s.substr(i, e - i);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (!l.empty() && l.back() == 26) l.pop_back();
        v.push_back(l);
        i = e + 1;
    }
    return v;
}
}  // namespace

// ================================================================== main()
void Session::main() {
    if (B.flavor) {
        flMain();
        return;
    }
    if (B.pcb) {
        pcbMain();
        return;
    }
    thisuser = D.users.empty() ? User() : D.users[0];
    usernum = 1;
    topdata = 2;
    // the temporary directory starts empty
    D.removeFile((D.temp() + "INPUT.MSG").c_str());
    frequentInit();
    for (;;) {
        wait1(9);
        getcaller();
        bool loggedOn = false;
        try {
            if (usingModem > -1) getuser();
            else {
                usingModem = 0;
                checkit = false;
                okmacro = true;
                usernum = 1;
                realsl = thisuser.sl;
                changedsl();
            }
            if (!hangup) {
                loggedOn = true;
                logon();
                while (!hangup) {
                    if (curdloads) dlmainmenu();
                    else mainmenu();
                }
            }
        } catch (Hangup&) {
        }
        hangup = true;
        if (loggedOn) logoff();
        flushRemote();
        if (usingModem > 0) H.hangup();
        bool alert = sysopAlert;
        frequentInit();
        if (alert && !localWaiting()) {
            clrscrb();
            hangup = false;
            nl();
            pl(">> SYSOP ALERT ACTIVATED <<");
            nl();
            long long t0 = B.ms;
            while (!localWaiting() && B.ms - t0 < 60000) {
                H.beep(500);
                sleepMs(1500);
            }
            clrscrb();
        }
        sysopAlert = false;
    }
}

// ================================================================== waiting for a caller
void Session::getcaller() {
    frequentInit();
    curspeed = "KB";
    thisuser = D.users[0];
    usernum = 1;
    screenlinest = defscreenbottom + 1;
    srand((unsigned)D.now());
    int lokb = 0;
    do {
        wfc = true;
        lokb = 0;
        curspeed = "KB";
        okskey = false;
        if (D.st.date1 != date()) {
            D.beginDay();
        }
        int ch = 0;
        if (!empty()) {
            ch = inkey();
            if (ch < 256) ch = toupper(ch);
        }
        if (ch) {
            try {
                switch (ch) {
                    case '?':
                        printmenu(7);
                        nl();
                        getkey();
                        break;
                    case ' ': {
                        outs("Log on? ");
                        long long t0 = B.ms;
                        while (!localWaiting() && B.ms - t0 < 60000) yieldB();
                        if (localWaiting()) {
                            int c = getchd();
                            if (c < 256) c = toupper(c);
                            if (c == 'Y') {
                                outs("Yes\r\n");
                                lokb = 1;
                            }
                            if (c == 'F') {
                                outs("Fast\r\n\r\n\r\n\r\n\r\n\r\n");
                                thisuser = D.users[0];
                                if (thisuser.deleted) {
                                    out1ch(12);
                                    break;
                                }
                                lokb = 2;
                            }
                        }
                        if (!lokb) out1ch(12);
                        break;
                    }
                    case 'A':
                        if (D.cfg.answer == 2) {
                            outs("Answering phone, 'H' to abort.\r\n");
                            H.answer();
                        }
                        break;
                    case 'B':
                        okskey = true;
                        boardedit();
                        break;
                    case 'C':
                        okskey = true;
                        initConfig();
                        break;
                    case 'D':
                        okskey = true;
                        dlboardedit();
                        break;
                    case 'E':
                        okskey = true;
                        textEdit();
                        break;
                    case 'F': H.dropToDos(); break;
                    case 'G':
                        okskey = true;
                        gfileedit();
                        break;
                    case 'I':
                        okskey = true;
                        ivotes();
                        break;
                    case 'L': printLocalFile(D.logName(0).substr(D.gfiles().size()), ""); break;
                    case 'M':
                        okskey = true;
                        mailr();
                        break;
                    case 'O':
                        okskey = true;
                        wfcEditDocument();
                        break;
                    case 'P':
                        okskey = true;
                        wfcPostDocument();
                        break;
                    case 'Q': H.quit(); break;
                    case 'R':
                        thisuser = D.users[0];
                        realsl = thisuser.sl;
                        usernum = 1;
                        if (waiting(1)) {
                            okskey = true;
                            readmail();
                            okskey = false;
                            writeUser(1, thisuser);
                        }
                        break;
                    case 'S':
                        prstatus();
                        getkey();
                        break;
                    case 'T': H.terminal(); break;
                    case 'U':
                        okskey = true;
                        uedit(1);
                        break;
                    case 'W':
                        thisuser = D.users[0];
                        realsl = thisuser.sl;
                        usernum = 1;
                        useron = true;
                        okskey = true;
                        sendEmail();
                        okskey = false;
                        useron = false;
                        writeUser(1, thisuser);
                        break;
                    case 'Y': {
                        std::string y;
                        if (D.st.date2.size() == 8) y = D.st.date2.substr(6, 2) + D.st.date2.substr(0, 2) + D.st.date2.substr(3, 2) + ".LOG";
                        printLocalFile(y, D.logName(0).substr(D.gfiles().size()));
                        break;
                    }
                    case 'Z':
                        zlog();
                        nl();
                        getkey();
                        break;
                }
            } catch (Hangup&) {
            }
            if (!incom) {
                frequentInit();
                thisuser = D.users[0];
                usernum = 1;
            }
            okskey = false;
        }
        if (!lokb && H.caller()) {
            incom = outcom = true;
            curspeed = H.speed();
        } else if (!ch && !lokb)
            yieldB();
    } while (!incom && !lokb);
    usingModem = incom ? 1 : 0;
    if (lokb == 2) usingModem = -1;
    modemSpeed = incom ? atoi(curspeed.c_str()) : D.cfg.baud;
    if (modemSpeed <= 0) modemSpeed = 38400;
    okskey = true;
    outs("\x0cLogging on at " + curspeed + "...\r\n");
    wfc = false;
}
void Session::printLocalFile(const std::string& ss, const std::string& ss1) {
    (void)ss1;
    printfile(ss);
    nl();
    nl();
    getkey();
}

// ================================================================== NN:
void Session::getuser() {
    thisuser.sysstatus &= ~SS_ANSI;
    int count = 0;
    bool ok = false;
    checkit = true;
    okmacro = false;
    if (incom) {
        if (D.exists(D.gfiles() + "WELCOME.ANS")) {
            nl();
            // check_ansi: ask the caller's terminal where its cursor is; an answer means ANSI
            flushRemote();
            B.inq.clear();
            H.out("\x1b[6n");
            bool ans = false;
            long long t0 = B.ms;
            while (B.ms - t0 < 2000 && !ans) {
                while (!B.inq.empty()) {
                    In in = B.inq.front();
                    B.inq.pop_front();
                    if (!in.local && in.c == 27) {
                        ans = true;
                        break;
                    }
                }
                if (!ans) yieldB();
                checkhangup();
                checkHang();
            }
            if (ans) {   // the rest of the answer (ESC [ row ; col R)
                long long t1 = B.ms;
                bool end = false;
                while (!end && B.ms - t1 < 500) {
                    while (!B.inq.empty() && !end) {
                        int c = B.inq.front().c;
                        B.inq.pop_front();
                        if (c == 'R') end = true;
                    }
                    if (!end) yieldB();
                }
            }
            if (ans) {
                thisuser.sysstatus |= SS_ANSI;
                printfile("WELCOME.ANS");
                thisuser.sysstatus &= ~SS_ANSI;
            } else printfile("WELCOME.MSG");
        } else printfile("WELCOME.MSG");
    }
    ansic(0);
    do {
        nl();
        pl("Enter number or name or 'NEW'");
        outstr("NN: ");
        std::string s = input(30);
        usernum = finduser(s);
        if (usernum > 0) {
            thisuser = readUser(usernum);
            realsl = thisuser.sl;
            topscreen();
            ok = true;
            outstr("PW: ");
            echo = false;
            s = input(8);
            if (s != thisuser.pw) ok = false;
            if (!D.cfg.freePhone) {
                outstr("PH: ###-###-");
                echo = false;
                s = input(4);
                if (thisuser.phone.size() < 12 || s != thisuser.phone.substr(8)) {
                    ok = false;
                    if (s.size() == 4 && s[3] == '-') {
                        nl();
                        pl("!! Enter the LAST 4 DIGITS of your phone number ONLY !!");
                        nl();
                    }
                }
            }
            if (thisuser.sl == 255 && incom && ok) {
                outstr("SY: ");
                echo = false;
                s = input(20);
                if (s != D.cfg.sysPassword) ok = false;
            }
            echo = true;
            if (ok) changedsl();
            else {
                ++thisuser.illegal;
                D.users[usernum - 1].illegal = thisuser.illegal;
                D.saveUsers();
                nl();
                pl("\x07ILLEGAL LOGON\x07");
                nl();
                sl1("### ILLEGAL LOGON for " + nam(thisuser, usernum));
                usernum = 0;
            }
        } else if (usernum == -1) {
            newuser();
            ok = true;
        } else if (usernum == 0) pl("Unknown User.");
    } while (!hangup && !ok && ++count < 3);
    if (count == 3) hangup = true;
    checkit = false;
    okmacro = true;
    if (!hangup && usernum > 0 && (thisuser.restrict & R_LOGON) && date() == thisuser.laston && thisuser.ontoday > 0) {
        nl();
        pl("Sorry, you can only logon once per day.");
        nl();
        hangup = true;
    }
    checkHang();
}

// ================================================================== a new user
bool Session::checkName(const std::string& nn) {
    bool ok = true;
    if (nn.empty() || nn.back() == ' ') ok = false;
    if (!nn.empty() && nn[0] < 65) ok = false;
    if (finduser(nn) != 0) ok = false;
    if (nn.find('@') != std::string::npos || nn.find('#') != std::string::npos) ok = false;
    if (!ok) return ok;
    std::string s2 = " " + nn + " ";
    for (std::string l : splitLines(D.readText(D.gfiles() + "TRASHCAN.TXT"))) {
        if (!l.empty() && l.back() == 1) l.pop_back();
        if (l.empty()) continue;
        if (s2.find(" " + upper(l) + " ") != std::string::npos) ok = false;
    }
    if (!ok) hangup = true;
    return ok;
}
void Session::inputName() {
    int count = 0;
    bool ok;
    do {
        nl();
        pl(D.cfg.noAlias ? "Enter your full REAL name." : "Enter your full name, or your alias.");
        outstr(":");
        thisuser.name = input(30);
        ok = checkName(thisuser.name);
        if (!ok) {
            nl();
            pl("I'm sorry, you can't use that name.");
            if (++count == 3) hangup = true;
        }
        checkHang();
    } while (!ok);
}
void Session::inputRealname() {
    do {
        nl();
        pl(D.cfg.noAlias ? "Enter the city and state you live in." : "Enter your real name.");
        outstr(":");
        thisuser.realName = inputl(20);
        if (thisuser.realName.empty()) {
            nl();
            pl(D.cfg.noAlias ? "Sorry, you must enter your city and state." : "Sorry, you must enter your real name.");
        }
    } while (thisuser.realName.empty());
}
void Session::inputCallsign() {
    nl();
    pl("Enter your amateur radio callsign,");
    pl("or just hit <ENTER> if none.");
    outstr(":");
    thisuser.callsign = input(6);
}
void Session::inputPhone() {
    bool ok;
    do {
        nl();
        pl("Enter your VOICE phone no. in the form:");
        pl(" ###-###-####");
        outstr(":");
        thisuser.phone = inputl(12);
        ok = true;
        if (!D.cfg.freePhone) {
            const std::string& p = thisuser.phone;
            if (p.size() != 12) ok = false;
            else {
                if (p[3] != '-' || p[7] != '-') ok = false;
                for (int i = 0; i < 12; ++i)
                    if (i != 3 && i != 7 && (p[i] < '0' || p[i] > '9')) ok = false;
            }
        }
        if (!ok) {
            nl();
            pl("Please enter a valid phone number");
            pl("in the correct format.");
        }
    } while (!ok);
}
void Session::inputSex() {
    nl();
    outstr("Your gender (M,F) :");
    thisuser.sex = onek("MF");
}
void Session::inputAge(User& u) {
    bool ok;
    int m, d, y;
    do {
        nl();
        do {
            nl();
            outstr("Month you were born (1-12) : ");
            m = atoi(input(2).c_str());
        } while (m > 12 || m < 1);
        do {
            nl();
            outstr("Day of month you were born (1-31) : ");
            d = atoi(input(2).c_str());
        } while (d > 31 || d < 1);
        do {
            nl();
            outstr("Year you were born (1900-) : ");
            y = atoi(input(4).c_str());
        } while (y > 2155 || y < 1900);
        ok = true;
        if ((m == 2 || m == 9 || m == 4 || m == 6 || m == 11) && d == 31) ok = false;
        if (m == 2 && y % 4 != 0 && d == 30) ok = false;
        if (!ok) {
            nl();
            pl("There aren't that many days in that month.");
        }
    } while (!ok);
    u.month = m;
    u.day = d;
    u.year = y - 1900;
    nl();
}
void Session::inputComptype() {
    int ct;
    do {
        nl();
        pl("Known computer types:");
        nl();
        for (int i = 0; i < kNumComputers; ++i) pl(S(i + 1) + ". " + kComputers[i]);
        nl();
        pl("Enter your computer type, or the");
        pl("closest to it (ie, Compaq -> IBM).");
        outstr(":");
        ct = atoi(input(2).c_str());
    } while (ct < 1 || ct > kNumComputers);
    thisuser.comp = ct - 1;
    if (checkcomp("Ami")) thisuser.colors[0] = 4;
}
void Session::inputScreensize() {
    int x, y;
    bool ok;
    do {
        nl();
        pl("How wide is your screen (chars, <CR>=80) ?");
        outstr(":");
        std::string s = input(2);
        x = s.empty() ? 80 : atoi(s.c_str());
        ok = x >= 32 && x <= 80;
    } while (!ok);
    do {
        nl();
        pl("How tall is your screen (lines, <CR>=25) ?");
        outstr(":");
        std::string s = input(2);
        y = s.empty() ? 25 : atoi(s.c_str());
        ok = y >= 4 && y <= 60;
    } while (!ok);
    thisuser.screenchars = x;
    thisuser.screenlines = y;
    screenlinest = y;
}
void Session::inputPw() {
    std::string s;
    do {
        nl();
        pl("Please enter a password, 3-8 chars.");
        outstr(":");
        s = input(8);
    } while (s.size() < 3);
    thisuser.pw = s;
}
void Session::inputAnsistat() {
    nl();
    outstr("\x1b[0;34;3mTEST\x1b[C");
    outstr("\x1b[0;30;45mTEST\x1b[C");
    outstr("\x1b[0;1;31;44mTEST\x1b[C");
    outstr("\x1b[0;32;7mTEST\x1b[C");
    outstr("\x1b[0;1;5;33;46mTEST\x1b[C");
    pl("\x1b[0;4mTEST\x1b[0m");
    thisuser.sysstatus &= ~(SS_ANSI | SS_COLOR);
    pl("Is the above line colored, italicized,");
    outstr("bold, inversed, or blinking? ");
    if (yn()) {
        thisuser.sysstatus |= SS_ANSI;
        nl();
        outstr("Do you want color? ");
        if (yn()) thisuser.sysstatus |= SS_COLOR;
        else {
            colorList();
            nl();
            outstr("Monochrome base color? ");
            int c = onek("1234567") - '0';
            int c2 = c << 4;
            for (int i = 0; i < 8; ++i) {
                if ((thisuser.bwcolors[i] & 0x70) == 0) thisuser.bwcolors[i] = (uint8_t)((thisuser.bwcolors[i] & 0x88) | c);
                else thisuser.bwcolors[i] = (uint8_t)((thisuser.bwcolors[i] & 0x88) | c2);
            }
        }
    }
}
void Session::newuser() {
    sl1("");
    sl1("*** NEW USER " + date() + "   " + times() + "    " + curspeed);
    if (D.activeUsers() >= D.cfg.maxUsers) {
        nl();
        nl();
        pl("I'm sorry, but the system currently has");
        pl("the maximum number of users it can");
        pl("handle.");
        nl();
        hangup = true;
    }
    if (D.cfg.closed) {
        nl();
        nl();
        pl("I'm sorry, but the system is currently");
        pl("closed, and not accepting new users.");
        nl();
        hangup = true;
    }
    checkHang();
    if (!D.cfg.newUserPassword.empty() && incom) {
        nl();
        nl();
        bool ok = false;
        int i = 0;
        do {
            outstr("New User Password :");
            std::string s = input(20);
            if (s == D.cfg.newUserPassword) ok = true;
            else sl1("Wrong newuser password: " + s);
        } while (!ok && i++ < 4);
        if (!ok) hangup = true;
        checkHang();
    }
    User u;
    u.firston = date();
    u.laston = "Never.";
    u.macros[0] = "This is the Ctrl-D Macro";
    u.macros[1] = "This is the Ctrl-F Macro";
    u.macros[2] = "Whatever";
    u.screenlines = 25;
    screenlinest = 25;
    u.sl = D.cfg.newUserSL;
    u.dsl = D.cfg.newUserDSL;
    u.restrict = D.cfg.newUserRestrict;
    u.sysopsub = 255;
    u.ontoday = 1;
    u.sysstatus = SS_PAUSE | SS_NSCAN_FILES;
    thisuser = u;
    realsl = thisuser.sl;
    thisuser.pw.clear();
    for (int i = 0; i < 6; ++i) {
        int ch = rand() % 36;
        thisuser.pw += (char)(ch < 10 ? '0' + ch : 'A' + ch - 10);
    }
    if (incom) {
        if (printfile("SYSTEM.MSG")) sl1("#Aborted SYSTEM.MSG");
        if (printfile("NEWUSER.MSG")) sl1("#Aborted NEWUSER.MSG");
    }
    inputName();
    inputRealname();
    inputPhone();
    inputCallsign();
    inputSex();
    inputAge(thisuser);
    inputComptype();
    inputScreensize();
    inputAnsistat();
    nl();
    pl("Random password: " + thisuser.pw);
    nl();
    prt(5, "Enter new password (Y/N)? ");
    if (yn()) inputPw();
    bool ok = false;
    do {
        nl();
        nl();
        pl("1. Name          : " + thisuser.name);
        pl(std::string(D.cfg.noAlias ? "2. City, State   : " : "2. Real Name     : ") + thisuser.realName);
        pl("3. Callsign      : " + thisuser.callsign);
        pl("4. Phone No.     : " + thisuser.phone);
        pl("5. Gender        : " + std::string(1, thisuser.sex));
        char b[32];
        snprintf(b, sizeof b, "%02d/%02d/%02d", thisuser.month, thisuser.day, thisuser.year % 100);
        pl(std::string("6. Birthdate     : ") + b);
        pl(std::string("7. Computer type : ") + kComputers[thisuser.comp]);
        pl("8. Screen size   : " + S(thisuser.screenchars) + " X " + S(thisuser.screenlines));
        pl("9. Password      : " + thisuser.pw);
        pl("Q. No changes.");
        nl();
        nl();
        prt(2, "Which (1-9,Q) : ");
        char ch = onek("Q123456789");
        switch (ch) {
            case 'Q': ok = true; break;
            case '1': inputName(); break;
            case '2': inputRealname(); break;
            case '3': inputCallsign(); break;
            case '4': inputPhone(); break;
            case '5': inputSex(); break;
            case '6': inputAge(thisuser); break;
            case '7': inputComptype(); break;
            case '8': inputScreensize(); break;
            case '9': inputPw(); break;
        }
    } while (!ok);
    nl();
    pl("Please wait...");
    nl();
    // the first deleted slot, or a new one at the end
    usernum = (int)D.users.size() + 1;
    for (const User& x : D.users)
        if (x.deleted) {
            usernum = x.num;
            break;
        }
    thisuser.num = usernum;
    writeUser(usernum, thisuser);
    topscreen();
    ok = false;
    do {
        nl();
        nl();
        pl("Your user number is " + S(usernum) + ".");
        pl("Your password is '" + thisuser.pw + "'.");
        nl();
        pl("Please write down this information, and");
        pl("re-enter your password for verification.");
        pl("You will need to know this password in");
        pl("order to change it to something else.");
        nl();
        outstr(":");
        echo = false;
        std::string s = input(8);
        if (s == thisuser.pw) ok = true;
    } while (!ok);
    changedsl();
    if (incom) {
        if (printfile("FEEDBACK.MSG")) sl1("#Aborted FEEDBACK.MSG");
        irt = "Validation Feedback (" + S(D.cfg.maxUsers - D.activeUsers()) + " slots left)";
        email(1, true, 0);
    }
}

// ================================================================== logon / logoff
void Session::logon() {
    if (liveUser) {
        ansic(0);
        outchr(12);
    }
    if (date() != D.st.date1) {
        if (liveUser) {
            nl();
            pl("Now doing daily maintenance.");
            nl();
        }
        D.beginDay();
    }
    if (incom && liveUser) {
        bool i = printfile("LOGON");
        if (!i && !(thisuser.sysstatus & SS_PAUSE)) pausescr();
    }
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
    msgreadlogon = 0;
    curdir = (!udir.empty() && udir[0].subnum == 0) ? 1 : 0;
    curdloads = false;
    if (thisuser.sl != 255) {
        ++D.st.callernum;
        ++D.st.callsToday;
    }
    std::string s = S(D.st.callernum) + ": " + nam(thisuser, usernum) + " " + times() + " " + date() + "   " + curspeed + " - " + S(thisuser.ontoday);
    std::string lastonPath = D.gfiles() + "LASTON.TXT";
    std::vector<std::string> last;
    for (const std::string& l : splitLines(D.readText(lastonPath)))
        if (!l.empty()) last.push_back(l);
    {
        size_t from = cs() ? 0 : std::min<size_t>(4, last.size());
        bool first = true;
        for (size_t i = from; i < last.size(); ++i) {
            if (liveUser) {
                if (first) {
                    first = false;
                    nl();
                    nl();
                    pl("Last few callers: ");
                    nl();
                }
                pl(last[i]);
            }
        }
    }
    if (thisuser.sl != 255 || incom) {
        sl1("");
        sl1(s);
        std::string ul = S(D.st.callernum) + ": " + nam(thisuser, usernum) + "   " + curspeed + " - " + S(thisuser.ontoday);
        if (thisuser.sl != 255) {
            D.appendText(D.gfiles() + "USER.LOG", ul + "\r\n");
            std::string o;
            size_t from = last.size() > 7 ? last.size() - 7 : 0;
            for (size_t i = from; i < last.size(); ++i) o += last[i] + "\r\n";
            o += s + "\r\n";
            D.writeText(lastonPath, o);
        }
    }
    if (liveUser) readAutomessage();
    timeon = timer();
    useron = true;
    if (liveUser) topscreen();
    if (liveUser) {
        nl();
        pl("Name: " + nam(thisuser, usernum));
        pl("Time allowed on: " + S((int)((nsl() + 30) / 60.0)));
        if (thisuser.illegal) pl("Illegal logons : " + S(thisuser.illegal));
        if (waiting(usernum)) pl("Mail waiting   : " + S(waiting(usernum)));
        if (thisuser.ontoday == 1) pl("Last on        : " + thisuser.laston);
        else pl("Times on today : " + S(thisuser.ontoday));
        pl(sysop2() ? "Sysop is       : Available" : "Sysop is       : NOT Available");
        pl(std::string("System is      : ") + kVersion + "   (Unregistered)");
        nl();
        if (thisuser.forwardusr) {
            pl("Forwarding mail to user #" + S(thisuser.forwardusr) + ".");
            nl();
        }
        fsenttoday = 0;
        if (!thisuser.year) {
            nl();
            pl("Please enter the following information:");
            do {
                nl();
                inputAge(thisuser);
                char b[32];
                snprintf(b, sizeof b, "%02d/%02d/%02d", thisuser.month, thisuser.day, thisuser.year % 100);
                nl();
                outstr(std::string("Birthdate: ") + b + ".  Correct? ");
                if (!yn()) thisuser.year = 0;
            } while (thisuser.year == 0);
            topscreen();
            nl();
        }
        rsm(usernum);
        if (waiting(usernum)) {
            prt(5, "Read your mail now? ");
            if (yn()) readmail();
        }
    }
    nscandate = thisuser.daten;
    batchtime = 0.0;
    batch.clear();
    numbatchdl = 0;
    xdate = date();
    bool i1 = false;
    for (int i = 0; i < 20 && i < (int)D.votes.size(); ++i)
        if (!D.votes[i].question.empty() && !D.votes[i].answers.empty() && !thisuser.votes[i]) i1 = true;
    if (thisuser.restrict & R_VOTE) i1 = false;
    if (thisuser.sl <= 10) i1 = false;
    if (i1 && liveUser) {
        nl();
        prt(3, "You haven't voted yet.");
        nl();
        nl();
    }
    D.saveStatus();
}
void Session::logoff() {
    if (usingModem > 0) H.hangup();
    hangup = true;
    thisuser.laston = xdate.empty() ? date() : xdate;
    thisuser.sl = realsl;
    thisuser.illegal = 0;
    double ton = timer() - timeon;
    if (ton < 0) ton = 0;
    thisuser.timeon += ton;
    thisuser.timeontoday += ton - extratimecall;
    D.st.activeToday += (int)(ton / 60.0);
    D.saveStatus();
    thisuser.daten = D.now();
    bool on = useron;
    useron = false;
    if (usernum > 0) {
        thisuser.num = usernum;
        D.users[usernum - 1] = thisuser;
        D.saveUsers();
    }
    useron = on;
    if (incom || thisuser.sl != 255) sl1("Read: " + S(msgreadlogon) + "   Time on: " + S((int)(ton / 60.0)));
    // the temporary directory
    D.removeFile((D.temp() + "INPUT.MSG").c_str());
}

// ================================================================== the main menu
void Session::sublist() {
    bool abort = false;
    nl();
    pla("Subs available: ", abort);
    nl();
    int i = 0;
    for (; i < (int)usub.size() && !abort; ++i) {
        std::string s = usub[i].keys;
        s.resize(2, ' ');
        const Sub& sb = D.subs[usub[i].subnum];
        s += thisuser.noqscan.count(sb.key) && thisuser.noqscan[sb.key] ? "   " : " - ";
        s += sb.name;
        pla(s, abort);
    }
    if (i == 0) pla("None.", abort);
    nl();
}
void Session::dirlist() {
    bool abort = false;
    nl();
    pla("Dirs available: ", abort);
    nl();
    int i = 0;
    for (; i < (int)udir.size() && !abort; ++i) {
        std::string s = udir[i].keys;
        s.resize(2, ' ');
        s += " - " + D.dirs[udir[i].subnum].name;
        pla(s, abort);
    }
    if (i == 0) pla("None.", abort);
    nl();
}
void Session::textEdit() {
    nl();
    prt(2, "Filename? ");
    mpl(12);
    std::string s = input(12);
    if (s.find(".LOG") != std::string::npos) s.clear();
    if (!s.empty()) {
        sysoplog("@ Edited: " + s);
        if (okfsed()) {
            std::vector<std::string> paras;
            for (std::string l : splitLines(D.readText(D.gfiles() + s))) paras.push_back(l);
            std::string t = s;
            if (externalEdit(paras, t, 500, s)) {
                std::string o;
                for (const std::string& l : paras) o += l + "\r\n";
                D.writeText(D.gfiles() + s, o + "\x1a");
            }
            if (!wfc) topscreen();
        } else tedit(s);
    }
}
void Session::sendEmail() {
    nl();
    nl();
    pl("Enter user's name or number.");
    helpl = 14;
    outstr(":");
    std::string s1 = input(30);
    helpl = 0;
    irt.clear();
    int un = finduser1(s1);
    if (un > 0) email(un, false, 0);
    else pl("Unknown user.");
}
void Session::mainmenu() {
    if (!(thisuser.sysstatus & SS_EXPERT)) printmenu(0);
    nl();
    nl();
    tleft(true);
    pl("T - " + ctim(nsl()));
    std::string s1;
    if (subOf(cursub) == -1) {
        cursub = 0;
        if (subOf(cursub) == -1) s1 = "[] No Subs Available :";
    }
    if (s1.empty()) s1 = "[" + usub[cursub].keys + "] [" + D.subs[usub[cursub].subnum].name + "] :";
    prt(2, s1);
    helpl = 1;
    std::string s = mmkey(0);
    helpl = 0;
    if (!s.empty())
        for (int i = 0; i < (int)usub.size(); ++i)
            if (usub[i].keys == s) cursub = i;
    sysopchar(s);
    if (s == "BOARDEDIT" && so()) {
        sysoplog("@ Ran Boardedit");
        boardedit();
    }
    if (s == "DIREDIT" && so()) {
        sysoplog("@ Ran Diredit");
        dlboardedit();
    }
    if (s == "CHAINEDIT" && so()) {
        sysoplog("@ Ran Chainedit");
        chainedit();
    }
    if (s == "GFILEEDIT" && so()) {
        sysoplog("@ Ran Gfileedit");
        gfileedit();
    }
    if (s == "DOS" && so()) {
        if (checkpw()) {
            sysoplog("@ Shelled to DOS");
            H.dropToDos();
            topscreen();
        }
    }
    if (s == "RESETF" && so()) {
        // NAMES.LST is rebuilt from USER.LST as it's read; nothing to restore
        nl();
        pl(S(D.activeUsers()));
    }
    if (s == "REBOOT" && so() && checkpw()) {
        sysoplog("@ Reset the computer");
        hangup = true;
        checkHang();
    }
    if (s == "RELOAD" && so()) {
        // the menus are read from GFILES each time
    }
    if (s == "EDIT" && so()) {
        nl();
        prt(2, "Filename? ");
        std::string f = input(50);
        if (!f.empty()) {
            std::string path = (f.find(':') != std::string::npos || f[0] == '\\' || f[0] == '/') ? f : D.dir + "/" + f;
            if (okansi() && thisuser.defed) {
                std::vector<std::string> paras = splitLines(D.readText(path));
                std::string t = f;
                if (externalEdit(paras, t, 500, f)) {
                    std::string o;
                    for (const std::string& l : paras) o += l + "\r\n";
                    D.writeText(path, o + "\x1a");
                }
            } else tedit(path);
        }
    }
    if (s == "LOAD" && so()) {
        nl();
        prt(2, "Filename? ");
        std::string f = input(50);
        if (!f.empty() || !incom) {   // no file name, at the keyboard: the RetroWrite document
            nl();
            prt(5, "Allow editing? ");
            bool ed = yn();
            nl();
            loadWorkspace(f, !ed);
        }
    }
    if (s == "CHUSER" && so()) chuser();
    if (s == "STAT" && so()) {
        nl();
        pl("Stack size: 15360");
        pl("Heap free : 287k");
        nl();
    }
    if (s == "MAILR" && so())
        if (checkpw()) {
            sysoplog("@ Read all mail");
            mailr();
        }
    if (s == "CHAT" && so()) {
        nl();
        H.setScrollLock(!H.scrollLock());
        pl(H.scrollLock() ? "Sysop now available" : "Sysop now unavailable");
        sysoplog("@ Changed sysop avail status");
        topscreen();
    }
    if (s == "PENDING" && cs()) printPendingList();
    if (s == "VOTEPRINT" && cs()) voteprint();
    if (s == "LOG" && cs()) printfile(D.logName(0).substr(D.gfiles().size()));
    if (s == "YLOG" && cs()) {
        std::string y;
        if (D.st.date2.size() == 8) y = D.st.date2.substr(6, 2) + D.st.date2.substr(0, 2) + D.st.date2.substr(3, 2) + ".LOG";
        printfile(y.empty() ? "NONE.LOG" : y);
    }
    if (s == "NLOG" && cs()) printfile("NET.LOG");
    if (s == "UEDIT" && cs()) {
        sysoplog("@ Ran Uedit");
        uedit(usernum);
    }
    if (s == "STATUS" && cs()) prstatus();
    if (s == "IVOTES" && cs()) {
        sysoplog("@ Ran Ivotes");
        ivotes();
    }
    if (s == "ZLOG" && cs()) zlog();
    if (s == "TEDIT" && cs()) {
        sysoplog("@ Ran Tedit");
        textEdit();
    }
    if (s == "/?" && cs()) printmenu(5);
    if (s == "UPLOAD" && thisuser.sl > 10) uploadPost();
    if (s == "QSCAN") {
        nl();
        prt(5, "Clear Q-Scan pointers? ");
        if (yn()) {
            for (const Sub& sb : D.subs) thisuser.qscnptr[sb.key] = sb.nextId - 1;
            nl();
            pl("Q-Scan pointers cleared.");
            nl();
        }
    }
    if (s == "CLS") outstr("\x0c");
    if (s == "/O") hangup = true;
    if (s == "/E") slashE();
    if (s == "/N") nscan(cursub);
    if (s == "NET") printNetListing();
    if (s == "VER") {
        nl();
        pl(kVersion);
        nl();
        pl("The author may be contacted at:");
        nl();
        pl("   Wayne Bell");
        pl("   904 Silver Spur Road #636");
        pl("   Rolling Hills Estates, CA  90274");
        nl();
    }
    if (s.size() == 1) {
        switch (s[0]) {
            case '>':
            case '+':
                if (cursub < 30 && subOf(cursub + 1) >= 0) ++cursub;
                else cursub = 0;
                break;
            case '<':
            case '-':
                if (cursub > 0) --cursub;
                else
                    while (subOf(cursub + 1) >= 0 && cursub < 31) ++cursub;
                break;
            case '!': {
                helpl = 14;
                if (!cs()) return;
                nl();
                nl();
                pl("Enter user's name or number.");
                outstr(":");
                std::string n = input(30);
                int i = finduser1(n);
                if (i > 0) {
                    sysoplog("@ Validated user");
                    valuser(i);
                } else pl("Unknown user.");
                break;
            }
            case '.':
                helpl = 26;
                doChains();
                break;
            case 'A':
                helpl = 19;
                writeAutomessage();
                break;
            case 'B':
                helpl = 25;
                bbslist();
                break;
            case 'C':
                helpl = 3;
                reqchat();
                break;
            case 'D':
                helpl = 4;
                defaults();
                break;
            case 'E': sendEmail(); break;
            case 'F':
                irt = "Feedback.";
                email(1, false, 0);
                break;
            case 'G':
                helpl = 28;
                gfiles();
                break;
            case 'I':
                nl();
                pl(kVersion);
                nl();
                printfile("LOGON");
                printfile("SYSTEM.MSG");
                break;
            case 'K':
                helpl = 8;
                killOldEmail();
                break;
            case 'L': printfile("USER.LOG"); break;
            case 'M':
                if (waiting(usernum) > 0) readmail();
                else {
                    nl();
                    pl("You have no mail.");
                    nl();
                }
                break;
            case 'N':
                express = false;
                expressabort = false;
                nscan(0);
                break;
            case 'O':
                nl();
                nl();
                prt(5, "Log Off? ");
                helpl = 12;
                if (yn()) {
                    outchr(12);
                    pl("Time on   = " + ctim(timer() - timeon));
                    printfile("LOGOFF");
                    hangup = true;
                }
                break;
            case 'P':
                irt.clear();
                if (!usub.empty()) post();
                break;
            case 'Q': {
                int i = 0;
                express = false;
                expressabort = false;
                qscan(cursub, i);
                break;
            }
            case 'R':
                helpl = 15;
                removePost();
                break;
            case 'S':
                express = false;
                expressabort = false;
                scan2();
                break;
            case 'T':
                if (D.cfg.noXfer) {
                    nl();
                    pl("Sorry, the transfer section has been closed by the sysop.");
                    nl();
                    break;
                }
                if (!udir.empty()) curdloads = true;
                else {
                    nl();
                    pl("You cannot currently access the file section.");
                    nl();
                }
                break;
            case 'U': listUsers(); break;
            case 'V':
                helpl = 18;
                vote();
                break;
            case 'X': thisuser.sysstatus ^= SS_EXPERT; break;
            case 'Y': yourinfo(); break;
            case 'Z': {
                express = true;
                expressabort = false;
                unsigned l = thisuser.sysstatus;
                if (l & SS_PAUSE) thisuser.sysstatus ^= SS_PAUSE;
                nscan(0);
                express = false;
                expressabort = false;
                thisuser.sysstatus = l;
                break;
            }
            case '?':
                if (thisuser.sysstatus & SS_EXPERT) printmenu(0);
                break;
            case '*': sublist(); break;
        }
    }
    helpl = 0;
}

// ================================================================== the auto-message
void Session::readAutomessage() {
    nl();
    std::string path = D.gfiles() + "AUTO.MSG";
    if (!D.exists(path)) pl("No auto-message.");
    else {
        auto l = splitLines(D.readText(path));
        while (l.size() < 1) l.push_back("");
        std::string s;
        if (D.st.amsgAnony) s = (slr().ability & AB_READ_POST_ANONY) ? "<<< " + l[0] + " >>>" : ">UNKNOWN<";
        else s = l[0];
        nl();
        pl("Auto message by: " + s);
        nl();
        for (size_t i = 1; i < l.size() && i < 6; ++i)
            if (i + 1 < l.size() || !l[i].empty()) pl(l[i]);
    }
    nl();
}
void Session::writeAutomessage1() {
    nl();
    pl("Enter auto-message, 3 lines:");
    nl();
    std::string l[3];
    for (int i = 0; i < 3; ++i) {
        outchr((unsigned char)(i + '1'));
        outchr(':');
        l[i] = inputl(39);
    }
    nl();
    int i1 = 0;
    if (slr().ability & AB_POST_ANONY) {
        prt(5, "Anonymous? ");
        i1 = yn() ? AN_SENDER : 0;
    }
    prt(5, "Is this OK? ");
    if (yn()) {
        D.st.amsgAnony = i1;
        D.st.amsgUser = usernum;
        D.saveStatus();
        D.writeText(D.gfiles() + "AUTO.MSG", nam(thisuser, usernum) + "\r\n" + l[0] + "\r\n" + l[1] + "\r\n" + l[2] + "\r\n");
        sysoplog("Changed Auto-message");
        for (int i = 0; i < 3; ++i) sysoplog("   " + l[i]);
        nl();
        pl("Auto-message saved.");
        nl();
    }
}
void Session::writeAutomessage() {
    bool okwrite = slr().posts != 0;
    if (thisuser.restrict & R_AUTOMSG) okwrite = false;
    bool done = false;
    do {
        nl();
        char ch;
        if (okwrite) {
            prt(2, "A-msg: R:ead, W:rite, A:uto-reply, Q:uit  : ");
            ch = onek("QRWA");
        } else {
            prt(2, "A-msg: R:ead, A:uto-reply, Q:uit  : ");
            ch = onek("QRA");
        }
        switch (ch) {
            case 'Q': done = true; break;
            case 'R': readAutomessage(); break;
            case 'W': writeAutomessage1(); break;
            case 'A':
                if (D.st.amsgUser) email(D.st.amsgUser, false, D.st.amsgAnony);
                break;
        }
    } while (!done);
}

// ================================================================== the BBS list
void Session::bbslist() {
    bool done = false;
    do {
        nl();
        prt(2, "BBS list: R:ead, A:dd, N:et, Q:uit  : ");
        char ch = onek("QRNA");
        switch (ch) {
            case 'Q': done = true; break;
            case 'R': printfile("BBSLIST.MSG"); break;
            case 'N': printNetListing(); break;
            case 'A': {
                if (thisuser.sl <= 10) {
                    nl();
                    nl();
                    pl("You must be a validated user to add to the BBS list.");
                    nl();
                    break;
                }
                if (thisuser.restrict & R_AUTOMSG) {
                    nl();
                    nl();
                    pl("You can not add to the BBS list.");
                    nl();
                    break;
                }
                nl();
                pl("Please enter phone number:");
                pl(" ###-###-####");
                outstr(":");
                mpl(12);
                std::string s = input(12);
                if (s.size() < 8 || s[3] != '-' || s[7] != '-') s.clear();
                if (s.size() == 12) {
                    bool ok = true;
                    for (const std::string& l : splitLines(D.readText(D.gfiles() + "BBSLIST.MSG")))
                        if (l.find(s) != std::string::npos || l.compare(0, 12, s) == 0) ok = false;
                    if (ok) {
                        pl("Number not yet in BBS list.");
                        nl();
                        nl();
                        pl("Enter BBS name and comments:");
                        outstr(":");
                        mpl(50);
                        std::string s1 = inputl(50);
                        s += "  " + s1;
                        s.resize(80, ' ');
                        nl();
                        pl("Enter maximum speed of the BBS:");
                        pl("ie, 300,1200,2400,9600,19.2");
                        outstr(":");
                        mpl(4);
                        s1 = input(4);
                        s[66] = '[';
                        s.replace(71 - s1.size(), s1.size(), s1);
                        s.replace(71, 3, "] (");
                        s[74] = 32;
                        nl();
                        pl("Enter BBS type (ie, WWIV):");
                        outstr(":");
                        mpl(4);
                        s1 = input(4);
                        s.replace(78 - s1.size(), s1.size(), s1);
                        s[78] = ')';
                        s.resize(79);
                        nl();
                        nl();
                        pl(s);
                        nl();
                        prt(5, "Is this correct? ");
                        if (yn()) {
                            std::string f = D.readText(D.gfiles() + "BBSLIST.MSG");
                            if (!f.empty() && f.back() == 26) f.pop_back();
                            D.writeText(D.gfiles() + "BBSLIST.MSG", f + s + "\r\n");
                            nl();
                            pl("Added to BBS list.");
                        }
                    } else {
                        pl("It's already in the BBS list.");
                        nl();
                        nl();
                    }
                } else {
                    nl();
                    pl("Please enter number in correct format.");
                    nl();
                }
                break;
            }
        }
    } while (!done);
}

// ================================================================== K: mail you sent
void Session::killOldEmail() {
    prt(5, "List mail starting at most recent? ");
    bool forward = yn();
    int max = (int)D.mail.size();
    if (max == 0) {
        nl();
        pl("No mail.");
        return;
    }
    int cur = forward ? max - 1 : 0;
    bool done = false;
    auto mine = [&](int i) { return i >= 0 && i < (int)D.mail.size() && D.mail[i].fromNum == usernum && D.mail[i].toNum != 0; };
    do {
        max = (int)D.mail.size();
        while (cur >= 0 && cur < max && !mine(cur)) cur += forward ? -1 : 1;
        if (!mine(cur)) done = true;
        else {
            bool done1 = false;
            do {
                const Mail m = D.mail[cur];
                nl();
                User u = readUser(m.toNum);
                std::string s1 = nam(u, m.toNum);
                if ((m.anony & (AN_RECEIVER | AN_RECEIVER_PP | AN_RECEIVER_DA)) && !(slr().ability & AB_READ_EMAIL_ANONY)) s1 = ">UNKNOWN<";
                pl("To   : " + s1);
                pl("Title: " + m.title);
                pl("Sent : " + S((long long)((D.now() - m.date) / 24.0 / 3600.0)) + " days ago");
                nl();
                prt(2, "R:ead, D:elete, N:ext, Q:uit : ");
                char ch = onek("QRDN");
                switch (ch) {
                    case 'Q':
                        done1 = true;
                        done = true;
                        break;
                    case 'N':
                        done1 = true;
                        cur += forward ? -1 : 1;
                        if (cur >= (int)D.mail.size() || cur < 0) done = true;
                        break;
                    case 'D':
                        done1 = true;
                        delmail(m.id);
                        nl();
                        pl("Mail deleted.");
                        nl();
                        sysoplog("Deleted mail.");
                        if (forward) --cur;
                        break;
                    case 'R': {
                        nl();
                        nl();
                        pl("Title: " + m.title);
                        originStr.clear();
                        bool next = false;
                        std::time_t t = (std::time_t)m.date;
                        std::string ds = std::ctime(&t);
                        if (!ds.empty() && ds.back() == '\n') ds.pop_back();
                        readMessage1(m.from, ds, m.text, m.anony & 0x0f, false, next);
                        break;
                    }
                }
            } while (!done1);
        }
    } while (!done);
}

// ================================================================== U, V
void Session::listUsers() {
    if (subOf(cursub) == -1) {
        nl();
        pl("No sub!");
        nl();
        return;
    }
    const Sub& s = D.subs[subOf(cursub)];
    nl();
    pl("Users with access to current sub:");
    nl();
    bool abort = false;
    int num = 0;
    for (int n : namesList()) {
        if (abort) break;
        User u = readUser(n);
        bool ok = true;
        if (u.sl < s.readSL) ok = false;
        if (u.age() < s.age) ok = false;
        if (s.ar && !(u.ar & s.ar)) ok = false;
        if (ok) {
            pla(nam(u, n), abort);
            ++num;
        }
    }
    if (!abort) {
        nl();
        pl(S(num) + " users.");
        nl();
    }
}
static std::string tenths(long long v) {
    std::string s1 = std::to_string(v);
    if (s1.size() > 1) return s1.substr(0, s1.size() - 1) + "." + s1.back();
    return "0." + s1;
}
void Session::printQuest(const std::vector<int>& map) {
    outchr(12);
    bool abort = false;
    for (int i = 1; i < (int)map.size() && !abort; ++i) {
        const Vote& v = D.votes[map[i]];
        std::string s = thisuser.votes[map[i]] ? " " : "*";
        s += i < 10 ? " " + S(i) : S(i);
        s += ": " + v.question;
        pla(s, abort);
    }
    nl();
    if (abort) nl();
}
bool Session::printQuestion(int i, int ii) {
    const Vote& v = D.votes[ii];
    bool abort = false;
    outchr(12);
    pla("Voting question #" + S(i) + ":", abort);
    pla(v.question, abort);
    pla("", abort);
    int t = 0;
    for (int c : v.counts) t += c;
    int users = std::max(1, D.activeUsers());
    pla("Users voting: " + tenths((long long)t * 1000 / users) + "%", abort);
    pla("", abort);
    int t1 = t ? t : 1;
    pla(" 0: No Comment", abort);
    odc.clear();
    for (int i1 = 0; i1 < (int)v.answers.size() && !abort; ++i1) {
        if ((i1 + 1) % 10 == 0) odc += (char)('0' + (i1 + 1) / 10);
        std::string s = i1 < 9 ? " " + S(i1 + 1) : S(i1 + 1);
        s += ": " + v.answers[i1];
        s.resize(64, ' ');
        s += " : ";
        std::string s1 = S(i1 < (int)v.counts.size() ? v.counts[i1] : 0);
        s += std::string(4 - std::min<size_t>(4, s1.size()), ' ') + s1 + "  ";
        std::string s2 = tenths((long long)(i1 < (int)v.counts.size() ? v.counts[i1] : 0) * 1000 / t1);
        s += std::string(5 - std::min<size_t>(5, s2.size()), ' ') + s2 + "%";
        pla(s, abort);
    }
    nl();
    if (abort) nl();
    return !abort;
}
void Session::voteQuestion(int i, int ii) {
    printQuestion(i, ii);
    bool ok = true;
    if (thisuser.restrict & R_VOTE) ok = false;
    if (thisuser.sl <= 10) ok = false;
    if (!ok) return;
    Vote& v = D.votes[ii];
    int cur = thisuser.votes[ii];
    pl("Your vote: " + (cur && cur <= (int)v.answers.size() ? v.answers[cur - 1] : std::string("No Comment")));
    nl();
    prt(5, "Change it? ");
    if (!yn()) return;
    prt(2, "Which? ");
    std::string ss = mmkey(2);
    int i1 = atoi(ss.c_str());
    if (i1 > (int)v.answers.size()) i1 = 0;
    if (i1 == 0 && ss != "0") return;
    v.counts.resize(v.answers.size(), 0);
    if (cur && cur <= (int)v.counts.size()) --v.counts[cur - 1];
    thisuser.votes[ii] = i1;
    if (i1) ++v.counts[i1 - 1];
    D.saveVotes();
    nl();
    nl();
}
void Session::vote() {
    std::vector<int> map(1, 0);
    odc.clear();
    for (int i = 0; i < 20 && i < (int)D.votes.size(); ++i)
        if (!D.votes[i].answers.empty()) {
            map.push_back(i);
            int mapp = (int)map.size() - 1;
            if (mapp % 10 == 0) odc += (char)('0' + mapp / 10);
        }
    std::string sodc = odc;
    if (map.size() == 1) {
        nl();
        nl();
        pl("No voting questions currently.");
        nl();
        return;
    }
    printQuest(map);
    bool done = false;
    do {
        nl();
        nl();
        prt(2, "Voting: Number,Q,? : ");
        odc = sodc;
        std::string ss = mmkey(2);
        int i = atoi(ss.c_str());
        if (i > 0 && i < (int)map.size()) voteQuestion(i, map[i]);
        else if (ss == "Q") done = true;
        else if (ss == "?") printQuest(map);
    } while (!done);
}

// ================================================================== G-files
void Session::listSec(const std::vector<int>& map) {
    bool abort = false;
    pla("", abort);
    pla("", abort);
    pla("G-Files sections available:", abort);
    pla("", abort);
    for (int i = 0; i < (int)map.size() && !abort; ++i) {
        std::string s = i <= 8 ? " " + S(i + 1) : S(i + 1);
        pla(s + ". " + D.gsecs[map[i]].name, abort);
    }
    nl();
}
void Session::listGfiles(const std::vector<GFile>& g) {
    bool abort = false;
    pla("", abort);
    pla("", abort);
    pla("G-Files in this section:", abort);
    pla("", abort);
    if (g.empty() && !abort) {
        nl();
        pl("None.");
        nl();
    }
    for (int i = 0; i < (int)g.size() && !abort; ++i) {
        std::string s = i <= 8 ? " " + S(i + 1) : S(i + 1);
        pla(s + ". " + g[i].desc, abort);
    }
    nl();
    if (!abort && cs()) {
        pl("A. Add G-files");
        pl("D. Delete G-files");
        nl();
    }
}
void Session::gfileSec(int sn) {
    std::vector<GFile> g = D.gfileList(D.gsecs[sn]);
    std::string xdc = odc;
    auto setOdc = [&]() {
        odc.clear();
        for (int i = 1; i <= (int)g.size() / 10; ++i) odc += (char)('0' + i);
    };
    setOdc();
    listGfiles(g);
    bool done = false;
    while (!done) {
        nl();
        tleft(true);
        checkHang();
        prt(2, "Which G-file (Q=Quit) ? ");
        std::string ss = mmkey(2);
        int i = atoi(ss.c_str());
        if (ss == "Q") done = true;
        else if (ss == "A" && cs()) {
            fillSec(sn);
            g = D.gfileList(D.gsecs[sn]);
            setOdc();
        } else if (ss == "D" && cs()) {
            nl();
            prt(2, "G-file number to delete? ");
            std::string ss1 = mmkey(2);
            i = atoi(ss1.c_str());
            if (i > 0 && i <= (int)g.size()) {
                prt(5, "Remove " + g[i - 1].desc + "? ");
                if (yn()) {
                    prt(5, "Erase file too? ");
                    if (yn()) D.removeFile((D.gfiles() + D.gsecs[sn].key + "/" + g[i - 1].name).c_str());
                    g.erase(g.begin() + i - 1);
                    D.saveGfileList(D.gsecs[sn], g);
                    nl();
                    pl("Deleted.");
                    nl();
                }
            }
        } else if (ss == "?") listGfiles(g);
        else if (i > 0 && i <= (int)g.size()) {
            bool ab = printfile(D.gsecs[sn].key + "/" + g[i - 1].name);
            if (!ab) sysoplog("Read G-file '" + g[i - 1].name + "'");
        }
    }
    odc = xdc;
}
void Session::gfiles() {
    std::vector<int> map;
    odc.clear();
    for (int i = 0; i < (int)D.gsecs.size(); ++i) {
        const GSection& g = D.gsecs[i];
        bool ok = true;
        if (thisuser.age() < g.age) ok = false;
        if (thisuser.sl < g.sl) ok = false;
        if (g.ar && !(thisuser.ar & g.ar)) ok = false;
        if (ok) {
            map.push_back(i);
            if (map.size() % 10 == 0) odc += (char)('0' + map.size() / 10);
        }
    }
    if (map.empty()) {
        nl();
        pl("No G-file sections available.");
        nl();
        return;
    }
    listSec(map);
    bool done = false;
    while (!done) {
        nl();
        tleft(true);
        checkHang();
        prt(2, "Which section (Q=Quit) ? ");
        std::string ss = mmkey(2);
        if (ss == "Q") done = true;
        else if (ss == "?") listSec(map);
        else if (ss == "A" && cs()) {
            int i1 = 0;
            for (int i = 0; i < (int)map.size() && !i1; ++i) {
                nl();
                pl("Now loading files for " + D.gsecs[map[i]].name);
                nl();
                i1 = fillSec(map[i]);
            }
        } else {
            int i = atoi(ss.c_str());
            if (i > 0 && i <= (int)map.size()) gfileSec(map[i - 1]);
        }
    }
}

// ================================================================== defaults
void Session::selectEditor() {
    helpl = 37;
    odc.clear();
    pl("0. Normal non-full screen editor");
    pl("1. Full Screen Editor");
    nl();
    prt(2, "Which editor (1-1, <C/R>=leave as is) ? ");
    std::string ss = mmkey(2);
    int i = atoi(ss.c_str());
    if (i == 1) thisuser.defed = 1;
    else if (ss == "0") thisuser.defed = 0;
}
void Session::printCurStat() {
    outchr(12);
    pl("1. Screen size       : " + S(thisuser.screenchars) + " X " + S(thisuser.screenlines));
    pl(std::string("2. ANSI              : ") +
       ((thisuser.sysstatus & SS_ANSI) ? ((thisuser.sysstatus & SS_COLOR) ? "Color" : "Monochrome") : "No ANSI"));
    pl(std::string("3. Pause on screen   : ") + ((thisuser.sysstatus & SS_PAUSE) ? "On" : "Off"));
    outstr("4. Mailbox           : ");
    if (!thisuser.forwardusr) pl("Normal");
    else {
        User ur = readUser(thisuser.forwardusr);
        if (ur.deleted) {
            thisuser.forwardusr = 0;
            pl("Normal");
        } else pl("Forward to " + nam(ur, thisuser.forwardusr));
    }
    pl("5. Configured Q-scan");
    pl("6. Change password");
    pl("7. Update macros");
    if (okansi()) {
        pl("8. Change colors");
        pl(std::string("9. Full screen editor: ") + (thisuser.defed == 1 ? "Full Screen Editor" : "None."));
        pl(std::string("A. Extended Colors   : ") + ((thisuser.sysstatus & SS_FUNKY) ? "Yes" : "No"));
    }
    pl("B. Optional lines    : " + S(thisuser.optional));
    pl("Q. Quit to main menu");
    nl();
    nl();
}
std::string Session::cn(int c) {
    if (checkcomp("Ami") || checkcomp("Mac")) return "Color #" + S(c);
    static const char* n[8] = {"Black", "Blue", "Green", "Cyan", "Red", "Magenta", "Yellow", "White"};
    return c >= 0 && c < 8 ? n[c] : "";
}
std::string Session::describe(int col) {
    std::string s;
    if (thisuser.sysstatus & SS_COLOR) s = cn(col & 0x07) + " on " + cn((col >> 4) & 0x07);
    else s = (col & 0x07) == 0 ? "Inversed" : "Normal";
    if (col & 0x08) s += (checkcomp("Ami") || checkcomp("Mac")) ? ", Bold" : ", Intense";
    if (col & 0x80) s += checkcomp("Ami") ? ", Italicized" : checkcomp("Mac") ? ", Underlined" : ", Blinking";
    return s;
}
void Session::colorList() {
    nl();
    nl();
    for (int i = 0; i < 8; ++i) {
        outstr(makeansi(i == 0 ? 0x70 : i));
        outstr(S(i) + ". " + cn(i));
        outstr(makeansi(0x07));
        nl();
    }
}
void Session::changeColors() {
    bool done = false;
    helpl = 36;
    nl();
    static const char* names[8] = {"Default           ", "Yes/No            ", "Prompt            ", "Note              ",
                                   "Input line        ", "Yes/No Question   ", "Notice!           ", "Border            "};
    do {
        if (!(thisuser.sysstatus & SS_COLOR)) {
            std::string s = "Monochrome base color : ";
            s += (thisuser.bwcolors[1] & 0x70) == 0 ? cn(thisuser.bwcolors[1] & 0x07) : cn((thisuser.bwcolors[1] >> 4) & 0x07);
            pl(s);
            nl();
        }
        for (int i = 0; i < 8; ++i) {
            ansic(i);
            pl(S(i) + ". " + names[i] + describe((thisuser.sysstatus & SS_COLOR) ? thisuser.colors[i] : thisuser.bwcolors[i]));
        }
        nl();
        prt(2, "Change which (0-7, Q=Quit) ? ");
        char ch = onek("Q01234567");
        if (ch == 'Q') done = true;
        else {
            int i1 = ch - '0', nc;
            if (thisuser.sysstatus & SS_COLOR) {
                colorList();
                ansic(0);
                nl();
                prt(2, "Foreground? ");
                nc = onek("01234567") - '0';
                prt(2, "Background? ");
                nc |= (onek("01234567") - '0') << 4;
            } else {
                nl();
                prt(5, "Inversed? ");
                int b1 = thisuser.bwcolors[1];
                if (yn()) nc = (b1 & 0x70) == 0 ? ((b1 & 0x07) << 4) : (b1 & 0x70);
                else nc = (b1 & 0x70) == 0 ? (b1 & 0x07) : ((b1 & 0x70) >> 4);
            }
            prt(5, (checkcomp("Ami") || checkcomp("Mac")) ? "Bold? " : "Intensified? ");
            if (yn()) nc |= 0x08;
            prt(5, checkcomp("Ami") ? "Italicized? " : checkcomp("Mac") ? "Underlined? " : "Blinking? ");
            if (yn()) nc |= 0x80;
            nl();
            nl();
            outstr(makeansi(nc));
            outstr(describe(nc));
            ansic(0);
            nl();
            nl();
            prt(5, "Is this OK? ");
            if (yn()) {
                nl();
                pl("Color saved.");
                nl();
                if (thisuser.sysstatus & SS_COLOR) thisuser.colors[i1] = (uint8_t)nc;
                else thisuser.bwcolors[i1] = (uint8_t)nc;
            } else {
                nl();
                pl("Not saved, then.");
                nl();
            }
        }
    } while (!done);
}
void Session::lConfigQscan() {
    bool abort = false;
    nl();
    pl("Boards to q-scan marked with '*'");
    nl();
    for (int i = 0; i < (int)usub.size() && !abort; ++i) {
        const Sub& sb = D.subs[usub[i].subnum];
        std::string s = thisuser.noqscan.count(sb.key) && thisuser.noqscan[sb.key] ? "  " : "* ";
        pla(s + usub[i].keys + ". " + sb.name, abort);
    }
    nl();
    nl();
}
void Session::configQscan() {
    lConfigQscan();
    bool done = false;
    do {
        nl();
        pl("Enter sub-board identifier, or Q to Quit");
        helpl = 7;
        outstr("Config: ");
        std::string s = mmkey(0);
        if (!s.empty())
            for (int i = 0; i < (int)usub.size(); ++i)
                if (usub[i].keys == s) {
                    std::string k = D.subs[usub[i].subnum].key;
                    thisuser.noqscan[k] = !(thisuser.noqscan.count(k) && thisuser.noqscan[k]);
                }
        if (s == "Q") done = true;
        if (s == "?") lConfigQscan();
    } while (!done);
}
void Session::listMacro(const std::string& s) {
    outchr('"');
    for (size_t i = 0; i < 80 && i < s.size(); ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 32) outchr(c);
        else {
            outchr('^');
            outchr((unsigned char)(c + 64));
        }
    }
    outchr('"');
    nl();
}
void Session::makeMacros() {
    bool done = false;
    do {
        nl();
        prt(2, "Macros: L:ist, M:ake, Q:uit  : ");
        helpl = 33;
        char ch = onek("QLM");
        switch (ch) {
            case 'Q': done = true; break;
            case 'L':
                nl();
                nl();
                pl("Ctrl-D macro: ");
                listMacro(thisuser.macros[0]);
                nl();
                pl("Ctrl-F macro: ");
                listMacro(thisuser.macros[1]);
                nl();
                pl("Ctrl-A macro: ");
                listMacro(thisuser.macros[2]);
                break;
            case 'M': {
                nl();
                prt(2, "Which (A,D,F, Q=quit) : ");
                char ch1 = onek("QADF");
                if (ch1 == 'Q') break;
                int i1 = ch1 == 'A' ? 2 : ch1 == 'D' ? 0 : 1;
                std::string old = thisuser.macros[i1];
                thisuser.macros[i1].clear();
                std::string tempmac;
                nl();
                pl("Enter your macro now, hit ctrl-Z when done.");
                nl();
                okskey = false;
                bool done1 = false;
                do {
                    int c = getkey();
                    if (c == 26) done1 = true;
                    else if (c == 8) {
                        if (!tempmac.empty()) {
                            unsigned char last = (unsigned char)tempmac.back();
                            tempmac.pop_back();
                            backspace();
                            if (last < 32) backspace();
                        }
                    } else {
                        tempmac += (char)c;
                        if (c >= 32) outchr((unsigned char)c);
                        else {
                            outchr('^');
                            outchr((unsigned char)(c + 64));
                        }
                    }
                    if (tempmac.size() >= 78) done1 = true;
                } while (!done1);
                okskey = true;
                nl();
                pl("You entered:");
                nl();
                nl();
                listMacro(tempmac);
                nl();
                prt(5, "Is this OK? ");
                if (yn()) {
                    thisuser.macros[i1] = tempmac;
                    nl();
                    pl("Macro saved.");
                } else {
                    nl();
                    thisuser.macros[i1] = old;
                    pl("Nothing saved, then.");
                }
                break;
            }
        }
    } while (!done);
}
void Session::inputPw1() {
    nl();
    prt(5, "Change password? ");
    if (yn()) {
        nl();
        pl("You must now enter your current password.");
        outstr(": ");
        echo = false;
        std::string s = input(8);
        if (s != thisuser.pw) {
            nl();
            pl("Incorrect.");
            nl();
            return;
        }
        nl();
        nl();
        pl("Enter your new password, 3 to 8 characters long.");
        outstr(": ");
        echo = false;
        s = input(8);
        nl();
        nl();
        pl("Repeat password for verification.");
        outstr(": ");
        echo = false;
        std::string s1 = input(8);
        if (s == s1) {
            thisuser.pw = s;
            nl();
            pl("Password changed.");
            nl();
            sysoplog("Changed Password.");
        } else {
            nl();
            pl("VERIFY FAILED.");
            pl("Password not changed.");
            nl();
        }
    }
}
void Session::modifyMailbox() {
    nl();
    helpl = 35;
    prt(5, "Do you want to forward your mail? ");
    if (!yn()) {
        thisuser.forwardusr = 0;
        return;
    }
    nl();
    nl();
    prt(2, "Forward to which user? ");
    std::string s = input(40);
    int i = finduser1(s);
    if (i == usernum) {
        thisuser.forwardusr = 0;
        nl();
        pl("Forwarding reset.");
        nl();
        return;
    }
    if (i > 0) {
        thisuser.forwardusr = i;
        nl();
        pl("Saved.");
        nl();
    }
}
void Session::optionalLines() {
    pl("You may specify your optional lines value from 0-10,");
    pl("0 being all, 10 being none.");
    prt(2, "What value? ");
    std::string s = input(2);
    int i = atoi(s.c_str());
    if (!s.empty() && i >= 0 && i < 11) thisuser.optional = i;
}
void Session::defaults() {
    bool done = false;
    printCurStat();
    do {
        nl();
        helpl = 4;
        char ch;
        if (okansi()) {
            prt(2, "Defaults: (1-9,A-B,?,Q) : ");
            ch = onek("Q?123456789AB");
        } else {
            prt(2, "Defaults: (1-7,B,?,Q) : ");
            ch = onek("Q?1234567B");
        }
        switch (ch) {
            case 'Q': done = true; break;
            case '?': printCurStat(); break;
            case '1': inputScreensize(); break;
            case '2': inputAnsistat(); break;
            case '3':
                thisuser.sysstatus &= ~SS_PAUSE;
                nl();
                prt(5, "Pause each screenfull? ");
                if (yn()) thisuser.sysstatus |= SS_PAUSE;
                break;
            case '4': modifyMailbox(); break;
            case '5': configQscan(); break;
            case '6': inputPw1(); break;
            case '7': makeMacros(); break;
            case '8': changeColors(); break;
            case '9': selectEditor(); break;
            case 'A':
                thisuser.sysstatus &= ~SS_FUNKY;
                nl();
                prt(5, "Use extended colors? ");
                if (yn()) thisuser.sysstatus |= SS_FUNKY;
                break;
            case 'B': optionalLines(); break;
        }
    } while (!done);
}
void Session::yourinfo() {
    outchr(12);
    pl("Your name      : " + nam(thisuser, usernum));
    pl("Phone number   : " + thisuser.phone);
    if (waiting(usernum)) pl("Mail waiting   : " + S(waiting(usernum)));
    pl("Sec Lev        : " + S(thisuser.sl));
    pl("Transfer SecLev: " + S(thisuser.dsl));
    pl("Last on        : " + thisuser.laston);
    pl("Times on       : " + S(thisuser.logons));
    pl("On today       : " + S(thisuser.ontoday));
    pl("Messages posted: " + S(thisuser.msgpost));
    pl("E-mail sent    : " + S(thisuser.emailsent + thisuser.feedbacksent));
    pl("Time spent on  : " + S((long long)((thisuser.timeon + timer() - timeon) / 60.0)) + " Minutes");
    nl();
}
void Session::uploadPost() {
    int maxli = thisuser.sl < 45 ? 30 : thisuser.sl < 60 ? 50 : thisuser.sl < 80 ? 60 : 80;
    long long l1 = 250LL * maxli;
    nl();
    pl("You may now upload a message, max " + S(l1) + " bytes.");
    nl();
    bool got = false;
    D.removeFile(workspacePath().c_str());
    receiveFile(workspacePath(), got);
    uint64_t sz = 0;
    if (got && xferExists(workspacePath(), &sz)) {
        if ((long long)sz > l1) {
            nl();
            pl("Sorry, your message is too long.  Not saved.");
            nl();
            D.removeFile(workspacePath().c_str());
        } else {
            useWorkspace = true;
            nl();
            pl("Message uploaded.  The next post or email will contain that text.");
            nl();
        }
    } else {
        nl();
        pl("Nothing saved.");
        nl();
    }
}

// ================================================================== on-line programs
void Session::runChain(int cn) {
    const Chain& c = D.chains[cn];
    sysoplog("!Ran '" + c.desc + "'");
    nl();
    pl("Can't run '" + c.file + "' here.");
    nl();
}
void Session::doChains() {
    std::vector<int> map;
    odc.clear();
    for (int i = 0; i < (int)D.chains.size(); ++i) {
        const Chain& c = D.chains[i];
        bool ok = true;
        if (c.ansi && !okansi()) ok = false;
        if (c.sl > thisuser.sl) ok = false;
        if (c.ar && !(c.ar & thisuser.ar)) ok = false;
        if (ok) {
            map.push_back(i);
            if (map.size() % 10 == 0) odc += (char)('0' + map.size() / 10);
        }
    }
    if (map.empty()) {
        nl();
        nl();
        pl("Sorry, no external programs available.");
        nl();
        return;
    }
    if (map.size() == 1) {
        runChain(map[0]);
        return;
    }
    auto show = [&]() {
        bool abort = false;
        nl();
        for (int i = 0; i < (int)map.size() && !abort; ++i) pla(S(i + 1) + ". " + D.chains[map[i]].desc, abort);
        nl();
    };
    show();
    bool done = false;
    do {
        prt(2, "Which (Q=Quit, ?=List) : ");
        std::string ss = mmkey(2);
        int i = atoi(ss.c_str());
        if (i > 0 && i <= (int)map.size()) {
            done = true;
            runChain(map[i - 1]);
        } else if (ss == "Q") done = true;
        else if (ss == "?") show();
    } while (!done);
}

// ================================================================== RetroWrite's document at the WFC
void Session::wfcEditDocument() {
    std::string title;
    std::vector<std::string> paras = H.documentLines(title);
    if (title.empty()) {
        outs("There is no document open.\r\n");
        wait1(18);
        return;
    }
    thisuser = D.users[0];
    usernum = 1;
    std::string t = title;
    if (externalEdit(paras, t, 9999, title)) {
        H.setDocumentLines(paras);
    }
}
void Session::wfcPostDocument() {
    std::string title;
    std::vector<std::string> paras = H.documentLines(title);
    if (title.empty()) {
        outs("There is no document open.\r\n");
        wait1(18);
        return;
    }
    thisuser = D.users[0];
    usernum = 1;
    realsl = thisuser.sl;
    useron = true;
    changedsl();
    useron = false;
    if (usub.empty()) return;
    std::string ss;
    do {
        nl();
        prt(2, "Post the document on which sub (?=list) ? ");
        ss = mmkey(0);
        if (ss == "?") sublist();
    } while (ss == "?");
    int us = -1;
    for (int i = 0; i < (int)usub.size(); ++i)
        if (usub[i].keys == ss) us = i;
    if (us < 0) return;
    cursub = us;
    Sub& sb = D.subs[usub[us].subnum];
    nl();
    prt(2, "Title: ");
    mpl(60);
    std::string t = inputl(60);
    if (t.empty()) {
        pl("Aborted.");
        return;
    }
    // the paragraphs, word-wrapped as the line editor would have (^A joins a wrapped line)
    std::vector<std::string> text;
    for (const std::string& p : paras) {
        std::string s = p;
        while ((int)s.size() > 79) {
            size_t cut = s.rfind(' ', 79);
            if (cut == std::string::npos || cut == 0) cut = 79;
            text.push_back(s.substr(0, cut) + "\x01");
            s = s.substr(cut < s.size() && s[cut] == ' ' ? cut + 1 : cut);
        }
        text.push_back(s);
    }
    Msg m;
    m.id = sb.nextId++;
    m.title = t;
    m.from = nam(thisuser, 1);
    m.fromNum = 1;
    m.date = D.now();
    m.text = text;
    if ((int)sb.msgs.size() >= sb.maxMsgs) {
        size_t dm = 0;
        for (size_t i = 0; i < sb.msgs.size(); ++i)
            if (!(sb.msgs[i].status & ST_NO_DELETE)) {
                dm = i;
                break;
            }
        sb.msgs.erase(sb.msgs.begin() + (long)dm);
    }
    sb.msgs.push_back(m);
    D.saveSub(usub[us].subnum);
    ++thisuser.msgpost;
    ++D.st.msgsToday;
    D.saveStatus();
    writeUser(1, thisuser);
    nl();
    pl("Posted on " + sb.name);
    wait1(18);
}

}  // namespace wwiv
