// test_wwiv.cpp - the WWIV 4.12 engine (apps/bbs/core), native: the board runs from the WFC,
// driven by keystrokes from the "local keyboard" and bytes from a "caller"; the local screen is
// read back from the board's own cells and the caller's copy from what went down the line; the
// files are checked after a reload; Zmodem and XMODEM transfers run against the communications
// app's own protocols on the other end.
#include <cctype>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include "wwiv.h"
#include "xfer.h"

static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace wwiv;
namespace fs = std::filesystem;

struct TestHost : Host {
    std::string remoteOut;              // everything sent to the caller
    bool up = false, callIn = false, avail = true;
    int hangups = 0, beeps = 0, dos = 0, terms = 0, quits = 0;
    bool pagingNow = false;
    std::string docTitle = "LETTER.TXT";
    std::vector<std::string> doc = {"Dear Sir,", "This is a long paragraph of a letter that goes on and on well past the width of one line of a BBS screen, so it has to wrap when it is posted.", "Yours truly"};
    std::vector<std::string> newDocLines;
    std::string newDocTitle;
    Transfer* remoteXfer = nullptr;     // a protocol on the caller's end
    std::deque<int> fromClient;         // what the caller's end sends back (delivered by the test's loop)
    void out(const std::string& b) override {
        remoteOut += b;
        if (remoteXfer) remoteXfer->feed(b.data(), b.size());
    }
    bool caller() override {
        if (!callIn) return false;
        callIn = false;
        up = true;
        return true;
    }
    bool carrier() override { return up; }
    void hangup() override {
        ++hangups;
        up = false;
    }
    std::string speed() override { return "38400"; }
    void beep(int) override { ++beeps; }
    void paging(bool on) override { pagingNow = on; }
    bool scrollLock() override { return avail; }
    void setScrollLock(bool on) override { avail = on; }
    void dropToDos() override { ++dos; }
    void terminal() override { ++terms; }
    void quit() override { ++quits; }
    std::vector<std::string> documentLines(std::string& t) override {
        t = docTitle;
        return doc;
    }
    bool setDocumentLines(const std::vector<std::string>& l) override {
        doc = l;
        return true;
    }
    void newDocument(const std::string& t, const std::vector<std::string>& l) override {
        newDocTitle = t;
        newDocLines = l;
    }
};

static std::string screen(const Bbs& b) {
    std::string s;
    const uint16_t* c = b.cells();
    for (int y = 0; y < 25; ++y) {
        for (int x = 0; x < 80; ++x) {
            unsigned char ch = c[y * 80 + x] & 0xff;
            s += ch >= 32 && ch < 128 ? (char)ch : ch == 0 ? ' ' : '#';
        }
        s += '\n';
    }
    return s;
}
static std::string row(const Bbs& b, int y) { return screen(b).substr(y * 81, 80); }
static bool shows(const Bbs& b, const std::string& t) { return screen(b).find(t) != std::string::npos; }
static std::string plain(const std::string& all) {
    std::string o;
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i] == 27 && i + 1 < all.size() && all[i + 1] == '[') {
            i += 2;
            while (i < all.size() && !isalpha((unsigned char)all[i])) ++i;
            continue;
        }
        o += all[i];
    }
    return o;
}
static bool said(TestHost& h, const std::string& t) { return plain(h.remoteOut).find(t) != std::string::npos; }

// the local screen keeps what the board writes there; this log keeps every screen seen (for text
// that has scrolled away)
struct Log {
    std::string text;
    std::string lastScreen;
    void grab(const Bbs& b) {
        std::string s = screen(b);
        if (s != lastScreen) {
            text += s;
            lastScreen = s;
        }
    }
    bool has(const std::string& t) const { return text.find(t) != std::string::npos; }
};
static Log L;

static void pump(Bbs& b, TestHost& h, int ms) {
    for (int t = 0; t < ms; t += 20) {
        while (!h.fromClient.empty()) {
            int c = h.fromClient.front();
            h.fromClient.pop_front();
            b.input(c, false);
        }
        if (h.remoteXfer) h.remoteXfer->tick(20);
        b.tick(20);
        L.grab(b);
    }
}
static TestHost* gH = nullptr;
// let the board finish what it is printing (it prints a screenful per tick) before typing ahead
static void settle(Bbs& b) {
    std::string last = screen(b);
    int same = 0;
    for (int i = 0; i < 200 && same < 3; ++i) {
        if (shows(b, "[PAUSE]")) {   // more than a screenful: go on
            b.input(' ', true);
            same = 0;
        }
        pump(b, *gH, 20);
        std::string now = screen(b);
        same = now == last ? same + 1 : 0;
        last = now;
    }
}
static void key(Bbs& b, int c) {
    settle(b);
    b.input(c, true);
    L.grab(b);
}
static void type(Bbs& b, const std::string& s) {
    settle(b);
    for (unsigned char c : s) {
        b.input(c, true);
        L.grab(b);
    }
}
static void enter(Bbs& b, const std::string& s) {
    type(b, s);
    b.input('\r', true);
    L.grab(b);
}
static void rtype(Bbs& b, TestHost&, const std::string& s) {
    settle(b);
    for (unsigned char c : s) {
        b.input(c, false);
        L.grab(b);
    }
}
static void renter(Bbs& b, TestHost& h, const std::string& s) {
    if (s.empty()) settle(b);
    rtype(b, h, s);
    b.input('\r', false);
    L.grab(b);
}
static bool waitFor(Bbs& b, TestHost& h, const std::string& t, int ms = 3000) {
    for (int i = 0; i < ms; i += 20) {
        if (shows(b, t) || L.has(t) || said(h, t)) return true;
        if (t != "[PAUSE]" && shows(b, "[PAUSE]")) key(b, ' ');   // more than a screenful: go on
        pump(b, h, 20);
    }
    std::printf("-- waited for '%s' (running %d %s); the screen:\n%s", t.c_str(), (int)b.running(), b.ended.c_str(), screen(b).c_str());
    return false;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::string base = argc > 1 ? argv[1] : "/tmp";
    std::string dir = base + "/wwivtest";
    fs::remove_all(dir);

    // ---- a new board
    std::printf("== a new board\n");
    {
        Data d;
        std::string err;
        CHECK(d.open(dir, "Chris", err));
        CHECK(d.users.size() == 1);
        CHECK(d.users[0].name == "CHRIS");
        CHECK(d.users[0].sl == 255);
        CHECK(d.subs.size() == 4);
        CHECK(d.subs[0].msgs.size() == 1);
        CHECK(d.dirs.size() == 2);
        CHECK(d.dirs[1].files.size() == 2 && d.dirs[1].files[0].size > 0);
        CHECK(fs::exists(dir + "/GFILES/MENUS.MSG"));
        CHECK(fs::exists(dir + "/GFILES/HELP.MSG"));
        CHECK(d.findUser("chris") == 1);
        CHECK(d.findUser("1") == 1);
        CHECK(d.gfileList(d.gsecs[0]).size() == 2);
        CHECK(d.cfg.sl[255].ability == 0x3F);
        CHECK(d.cfg.autoval[0].sl == 20);
    }
    Data d;
    std::string err;
    CHECK(d.open(dir, "", err));
    CHECK(d.subs.size() == 4 && d.subs[0].name == "General");
    TestHost h;
    gH = &h;
    Bbs b(d, h);
    b.start();
    pump(b, h, 800);
    CHECK(b.running());
    CHECK(b.atWfc());

    // ---- the WFC: a blank screen, ? lists the commands
    std::printf("== the WFC\n");
    {
        std::string s = screen(b);
        CHECK(s.find_first_not_of(" \n") == std::string::npos);
        key(b, '?');
        CHECK(waitFor(b, h, "WFC COMMANDS"));
        CHECK(waitFor(b, h, "Drop to DOS"));   // the end of the menu (after a [PAUSE])
        CHECK(shows(b, "Configuration (INIT)"));
        CHECK(shows(b, "P>ost the Document"));
        key(b, ' ');   // (after the [PAUSE] settle() answers: 24 lines, and the sysop's pause is on)
        pump(b, h, 100);
        CHECK(screen(b).find_first_not_of(" \n") == std::string::npos);
        // S: the system status
        key(b, 'S');
        CHECK(waitFor(b, h, "Number Users    : 1"));
        CHECK(shows(b, "Board is        : Open"));
        key(b, ' ');
        pump(b, h, 100);
    }

    // ---- Space F: the sysop logs on fast
    std::printf("== the sysop's fast logon\n");
    {
        key(b, ' ');
        CHECK(waitFor(b, h, "Log on? "));
        key(b, 'F');
        // no birthdate yet: WWIV asks for it at logon
        CHECK(waitFor(b, h, "Please enter the following information:"));
        CHECK(waitFor(b, h, "Month you were born (1-12) : "));
        enter(b, "7");
        CHECK(waitFor(b, h, "Day of month you were born (1-31) : "));
        enter(b, "14");
        CHECK(waitFor(b, h, "Year you were born (1900-) : "));
        enter(b, "1970");
        CHECK(waitFor(b, h, "Birthdate: 07/14/70.  Correct? "));
        key(b, 'Y');
        CHECK(waitFor(b, h, "[1] [General] :"));
        CHECK(L.has("Name: Chris #1"));
        CHECK(L.has("System is      : WWIV v4.12   (Unregistered)"));
        CHECK(L.has("Sysop is       : Available"));
        CHECK(L.has("Auto message by: The Sysop #1"));
        CHECK(L.has("T - "));
        CHECK(L.has("SYSTEM FEATURES"));   // MENUSANS.MSG's main menu
        // the top of the screen: topdata 2, the sysop's data, the line of = at row 4
        CHECK(row(b, 0).rfind("Chris #1", 0) == 0);
        CHECK(row(b, 0).find("SL=255") != std::string::npos);
        CHECK(row(b, 4).find("Available") != std::string::npos);
        CHECK((unsigned char)(b.cells()[4 * 80] & 0xff) == 205);
        CHECK(row(b, 3).find("T-") != std::string::npos);
        CHECK(b.online());
    }

    // ---- N: the new-message scan
    std::printf("== N-scan\n");
    {
        key(b, 'N');
        CHECK(waitFor(b, h, "<< Q-Scan All >>"));
        CHECK(waitFor(b, h, "< Q-scan General 1 - 1 msgs >"));
        CHECK(waitFor(b, h, "1/1: Welcome to the board!"));
        CHECK(waitFor(b, h, "Name: The Sysop #1"));
        CHECK(waitFor(b, h, "Read:(1-1,^1),? :"));
        key(b, '\r');   // the end of the sub
        CHECK(waitFor(b, h, "Post on General? "));
        key(b, 'N');
        CHECK(waitFor(b, h, "< General Q-Scan Done >"));
        // the next sub
        CHECK(waitFor(b, h, "< Q-scan Retro Computing 2 - 1 msgs >"));
        CHECK(waitFor(b, h, "Read:(1-1,^1),? :"));
        enter(b, "Q");
        CHECK(waitFor(b, h, "<< Global Q-Scan Done >>"));
        CHECK(waitFor(b, h, "[1] [General] :"));
    }

    // ---- P: a post with the line editor
    std::printf("== posting\n");
    {
        L.text.clear();
        key(b, 'P');
        CHECK(waitFor(b, h, "Title: "));
        enter(b, "Line editor test");
        CHECK(waitFor(b, h, "Enter message now, max 80 lines."));
        CHECK(L.has("[---=----=----=----=----=----=----=----]"));
        enter(b, "First line.");
        enter(b, "Second line with a typo.");
        enter(b, "/SU/typo/fix");
        CHECK(waitFor(b, h, "Second line with a fix."));
        // word wrap: a long line goes on by itself
        type(b, "This is a long line that will run past the edge of the screen and wrap the last word down");
        enter(b, " here.");
        enter(b, "/C:Centered");
        enter(b, "/ES");
        CHECK(waitFor(b, h, "Anonymous? "));   // SL 255 may post anonymously
        key(b, 'N');
        CHECK(waitFor(b, h, "Posted on General"));
        const Msg& m = d.subs[0].msgs.back();
        CHECK(m.title == "Line editor test");
        CHECK(m.text.size() == 5);
        CHECK(m.text[1] == "Second line with a fix.");
        CHECK(!m.text[2].empty() && m.text[2].back() == 1);   // ^A: the line goes on
        CHECK(m.text[4] == "\x02" "Centered");
        CHECK(m.from == "Chris #1");
        // read it: the wrapped line is joined again
        L.text.clear();
        key(b, 'S');
        CHECK(waitFor(b, h, "2 msgs on General"));
        CHECK(waitFor(b, h, "Start listing at? "));
        enter(b, "S");
        CHECK(waitFor(b, h, "Read:(1-2,^0),? :"));
        enter(b, "2");
        CHECK(waitFor(b, h, "2/2: Line editor test"));
        CHECK(waitFor(b, h, "down here."));
        enter(b, "Q");
        CHECK(waitFor(b, h, "[1] [General] :"));
    }

    // ---- //commands and F-keys
    std::printf("== the sysop's keys\n");
    {
        L.text.clear();
        type(b, "//VER");
        key(b, '\r');
        CHECK(waitFor(b, h, "Wayne Bell"));
        CHECK(waitFor(b, h, "[1] [General] :"));
        key(b, K_EXT + SC_F1 + 1);   // F2: no top of the screen
        pump(b, h, 50);
        CHECK(row(b, 0).find("Chris #1") == std::string::npos);
        key(b, K_EXT + SC_F1 + 1);   // F2: the system's numbers
        pump(b, h, 50);
        CHECK(row(b, 0).find("Activity for") != std::string::npos);
        key(b, K_EXT + SC_F1 + 1);   // F2: the user's data again
        pump(b, h, 50);
        CHECK(row(b, 0).rfind("Chris #1", 0) == 0);
        // Ctrl-T: the time
        key(b, 20);
        CHECK(waitFor(b, h, "Time left = "));
        // Ctrl-O: help for the prompt
        key(b, 15);
        pump(b, h, 100);
    }

    // ---- defaults: the full-screen editor
    std::printf("== defaults\n");
    {
        L.text.clear();
        key(b, 'D');
        CHECK(waitFor(b, h, "Defaults: (1-9,A-B,?,Q) : "));
        CHECK(L.has("2. ANSI              : Color"));
        key(b, '9');
        CHECK(waitFor(b, h, "Which editor (1-1, <C/R>=leave as is) ? "));
        key(b, '1');
        key(b, '\r');
        pump(b, h, 50);
        key(b, 'Q');
        CHECK(waitFor(b, h, "[1] [General] :"));
    }

    // ---- E-mail with the full-screen editor
    std::printf("== E-mail with the full-screen editor\n");
    {
        L.text.clear();
        key(b, 'E');
        CHECK(waitFor(b, h, "Enter user's name or number."));
        enter(b, "1");
        CHECK(waitFor(b, h, "E-mailing Chris #1"));
        CHECK(waitFor(b, h, "Title: "));
        enter(b, "A note to myself");
        CHECK(waitFor(b, h, "WWIV Full-Screen Editor"));
        type(b, "Hello from the full-screen editor. This line is long enough that the words must wrap onto a second line.");
        key(b, '\r');
        type(b, "Third line");
        key(b, K_EXT + SC_UP);
        key(b, K_EXT + SC_HOME);
        type(b, ">");
        key(b, 27);
        type(b, "S");
        CHECK(waitFor(b, h, "Anonymous? "));
        key(b, 'N');
        CHECK(waitFor(b, h, "Mail sent to Chris #1"));
        CHECK(d.mail.size() == 1);
        if (!d.mail.empty()) {
            CHECK(d.mail[0].title == "A note to myself");
            CHECK(d.mail[0].text.size() == 3);
            CHECK(!d.mail[0].text[0].empty() && d.mail[0].text[0].back() == 1);
            CHECK(d.mail[0].text.size() > 1 && d.mail[0].text[1].rfind(">", 0) == 0);
            CHECK(d.mail[0].text.size() > 2 && d.mail[0].text[2] == "Third line");
        }
        // M: read it; E writes it to a file and a RetroWrite document
        L.text.clear();
        key(b, 'M');
        CHECK(waitFor(b, h, "(1/1): A note to myself"));
        CHECK(waitFor(b, h, "Mail {?} : "));
        key(b, 'E');
        CHECK(waitFor(b, h, "Save under what filename? "));
        enter(b, "NOTE.TXT");
        CHECK(waitFor(b, h, "Open it as a RetroWrite document too? "));
        key(b, 'Y');
        CHECK(waitFor(b, h, "Mail {?} : "));
        CHECK(fs::exists(dir + "/GFILES/NOTE.TXT"));
        CHECK(h.newDocTitle == "NOTE.TXT");
        CHECK(h.newDocLines.size() == 2);
        key(b, 'D');
        CHECK(waitFor(b, h, "[1] [General] :"));
        CHECK(d.mail.empty());
    }

    // ---- G-files, voting, the auto-message
    std::printf("== G-files, voting, the auto-message\n");
    {
        L.text.clear();
        key(b, 'G');
        CHECK(waitFor(b, h, "G-Files sections available:"));
        CHECK(waitFor(b, h, "Which section (Q=Quit) ? "));
        key(b, '1');
        key(b, '\r');
        CHECK(waitFor(b, h, "G-Files in this section:"));
        CHECK(waitFor(b, h, "Which G-file (Q=Quit) ? "));
        key(b, '1');
        key(b, '\r');
        CHECK(waitFor(b, h, "RULES OF THIS BOARD"));
        key(b, 'Q');
        key(b, '\r');
        key(b, 'Q');
        key(b, '\r');
        CHECK(waitFor(b, h, "[1] [General] :"));
        L.text.clear();
        key(b, 'V');
        CHECK(waitFor(b, h, "Voting: Number,Q,? : "));
        key(b, '1');
        CHECK(waitFor(b, h, "Change it? "));
        key(b, 'Y');
        CHECK(waitFor(b, h, "Which? "));
        key(b, '3');
        pump(b, h, 100);
        CHECK(d.votes[0].counts.size() > 2 && d.votes[0].counts[2] == 1);
        type(b, "Q");
        key(b, '\r');
        CHECK(waitFor(b, h, "[1] [General] :"));
        L.text.clear();
        key(b, 'A');
        CHECK(waitFor(b, h, "A-msg: R:ead, W:rite, A:uto-reply, Q:uit  : "));
        key(b, 'W');
        CHECK(waitFor(b, h, "1:"));
        enter(b, "Line one");
        enter(b, "Line two");
        enter(b, "Line three");
        CHECK(waitFor(b, h, "Anonymous? "));
        key(b, 'N');
        CHECK(waitFor(b, h, "Is this OK? "));
        key(b, 'Y');
        CHECK(waitFor(b, h, "Auto-message saved."));
        key(b, 'Q');
        CHECK(waitFor(b, h, "[1] [General] :"));
    }

    // ---- O: log off, back to the WFC
    std::printf("== logoff\n");
    {
        L.text.clear();
        key(b, 'O');
        CHECK(waitFor(b, h, "Log Off? "));
        key(b, 'Y');
        pump(b, h, 800);
        CHECK(b.atWfc());
        CHECK(!b.online());
        CHECK(d.users[0].year == 70);
        CHECK(d.users[0].defed == 1);
        CHECK(d.users[0].logons == 1);
    }

    // ---- a caller: the welcome screen, NEW, the application, validation feedback
    std::printf("== a new caller\n");
    {
        L.text.clear();
        h.remoteOut.clear();
        h.callIn = true;
        CHECK(waitFor(b, h, "Logging on at 38400..."));
        // check_ansi: the terminal answers the cursor-position request
        for (int i = 0; i < 50 && h.remoteOut.find("\x1b[6n") == std::string::npos; ++i) pump(b, h, 20);
        CHECK(h.remoteOut.find("\x1b[6n") != std::string::npos);
        for (char c : std::string("\x1b[24;80R")) h.fromClient.push_back((unsigned char)c);
        CHECK(waitFor(b, h, "NN: "));
        CHECK(said(h, "Enter number or name or 'NEW'"));
        CHECK(h.remoteOut.find("\xdb\xdb") != std::string::npos);   // WELCOME.ANS
        renter(b, h, "new");
        CHECK(waitFor(b, h, "Enter your full name, or your alias."));
        renter(b, h, "Night Owl");
        CHECK(waitFor(b, h, "Enter your real name."));
        renter(b, h, "Jane Doe");
        CHECK(waitFor(b, h, "###-###-####"));
        renter(b, h, "212-555-0100");
        CHECK(waitFor(b, h, "callsign"));
        renter(b, h, "");
        CHECK(waitFor(b, h, "Your gender (M,F) :"));
        rtype(b, h, "F");
        CHECK(waitFor(b, h, "Month you were born (1-12) : "));
        renter(b, h, "3");
        renter(b, h, "9");
        renter(b, h, "1975");
        CHECK(waitFor(b, h, "Known computer types:"));
        renter(b, h, "3");
        CHECK(waitFor(b, h, "How wide is your screen"));
        renter(b, h, "");
        CHECK(waitFor(b, h, "How tall is your screen"));
        renter(b, h, "");
        CHECK(waitFor(b, h, "bold, inversed, or blinking? "));
        rtype(b, h, "Y");
        CHECK(waitFor(b, h, "Do you want color? "));
        rtype(b, h, "Y");
        CHECK(waitFor(b, h, "Random password: "));
        CHECK(waitFor(b, h, "Enter new password (Y/N)? "));
        rtype(b, h, "Y");
        CHECK(waitFor(b, h, "Please enter a password, 3-8 chars."));
        renter(b, h, "OWLPASS");
        CHECK(waitFor(b, h, "Which (1-9,Q) : "));
        CHECK(said(h, "4. Phone No.     : 212-555-0100"));
        rtype(b, h, "Q");
        CHECK(waitFor(b, h, "Your user number is 2."));
        CHECK(said(h, "Your password is 'OWLPASS'."));
        renter(b, h, "OWLPASS");
        CHECK(waitFor(b, h, "E-mailing Chris #1"));
        // the password went out as X's
        CHECK(h.remoteOut.find("XXXXXXX") != std::string::npos);
        CHECK(waitFor(b, h, "Title: "));
        renter(b, h, "");
        CHECK(waitFor(b, h, "Enter message now, max 30 lines."));
        renter(b, h, "Hi, I heard of this board from a friend.");
        renter(b, h, "/ES");
        CHECK(waitFor(b, h, "Mail sent to Chris #1"));
        CHECK(d.mail.size() == 1 && d.mail[0].toNum == 1);
        CHECK(!d.mail.empty() && d.mail[0].text.size() >= 3 && d.mail[0].text[0].rfind("RE: Validation Feedback", 0) == 0);
        CHECK(waitFor(b, h, "Name: Night Owl #2"));
        CHECK(waitFor(b, h, "[1] [General] :", 5000));
        CHECK(d.users.size() == 2 && d.users[1].name == "NIGHT OWL" && d.users[1].sl == 10);
        CHECK(b.remote());
        // SL 10 can't post on General (post SL 20)
        rtype(b, h, "P");
        CHECK(waitFor(b, h, "You can't post here."));
        // C: a chat call
        h.avail = true;
        L.text.clear();
        rtype(b, h, "C");
        CHECK(waitFor(b, h, "Reason: "));
        renter(b, h, "A question about the board");
        CHECK(waitFor(b, h, "Chat call turned ON."));
        CHECK(h.pagingNow);
        CHECK(row(b, 4).find("Chat: A question about the board") != std::string::npos);
        // F10: chat
        key(b, K_EXT + SC_F1 + 9);
        CHECK(waitFor(b, h, "Chris's here..."));
        CHECK(!h.pagingNow);
        // two-way chat for ANSI callers: the screen split by the Two Way Chat line
        CHECK(waitFor(b, h, "Two Way Chat"));
        type(b, "Hello there");
        key(b, '\r');
        rtype(b, h, "Hi sysop");
        b.input('\r', false);
        pump(b, h, 100);
        CHECK(said(h, "Hello there"));
        key(b, K_EXT + SC_F1 + 9);
        CHECK(waitFor(b, h, "Chat mode over..."));
        // F1: validate the caller (the local window)
        key(b, K_EXT + SC_F1);
        CHECK(waitFor(b, h, "RSTR: "));
        key(b, 8);
        key(b, 8);
        type(b, "30");
        key(b, 27);
        pump(b, h, 100);
        CHECK(!shows(b, "RSTR: "));
        rtype(b, h, "O");
        CHECK(waitFor(b, h, "Log Off? "));
        rtype(b, h, "Y");
        pump(b, h, 500);
        CHECK(!h.up);
        CHECK(h.hangups >= 1);
        CHECK(b.atWfc());
        CHECK(d.users[1].sl == 30);
    }

    // ---- the caller again: logon, the transfer section, Zmodem both ways, XMODEM-CRC
    std::printf("== a caller's transfers\n");
    {
        L.text.clear();
        h.remoteOut.clear();
        h.callIn = true;
        for (int i = 0; i < 100 && h.remoteOut.find("\x1b[6n") == std::string::npos; ++i) pump(b, h, 20);
        for (char c : std::string("\x1b[24;80R")) h.fromClient.push_back((unsigned char)c);
        CHECK(waitFor(b, h, "NN: "));
        renter(b, h, "NIGHT OWL");
        CHECK(waitFor(b, h, "PW: "));
        renter(b, h, "OWLPASS");
        CHECK(waitFor(b, h, "PH: ###-###-"));
        renter(b, h, "0100");
        CHECK(waitFor(b, h, "[1] [General] :", 5000));
        rtype(b, h, "T");
        CHECK(waitFor(b, h, "(1)-(Miscellaneous) :"));
        CHECK(said(h, "WWIV File Transfer Menu"));
        rtype(b, h, "L");
        CHECK(waitFor(b, h, "File mask: "));
        renter(b, h, "");
        CHECK(waitFor(b, h, "Miscellaneous - #1, 2 files."));
        CHECK(waitFor(b, h, "README  .TXT:"));
        CHECK(waitFor(b, h, "Files listed: 2"));
        // D: download README.TXT with Zmodem (6)
        rtype(b, h, "D");
        CHECK(waitFor(b, h, "Filename: "));
        renter(b, h, "README.TXT");
        CHECK(waitFor(b, h, "Protocol (?=list) : "));
        std::string rxDir = base + "/wwivtest_rx";
        fs::remove_all(rxDir);
        fs::create_directories(rxDir);
        auto rx = makeTransfer(XP_ZMODEM, false);
        rx->dir = rxDir;
        rx->send = [&](const std::string& bytes) {
            for (unsigned char c : bytes) h.fromClient.push_back(c);
        };
        size_t mark = h.remoteOut.size();
        rtype(b, h, "6");
        // the caller's terminal starts its Zmodem when the board's ZRQINIT arrives
        for (int i = 0; i < 200 && h.remoteOut.find("**\x18" "B00", mark) == std::string::npos; ++i) pump(b, h, 20);
        h.remoteXfer = rx.get();
        rx->start();
        for (int i = 0; i < 1000 && !rx->done; ++i) pump(b, h, 20);
        CHECK(rx->done && rx->ok);
        h.remoteXfer = nullptr;
        CHECK(fs::exists(rxDir + "/readme.txt") || fs::exists(rxDir + "/README.TXT"));
        CHECK(waitFor(b, h, "Your ratio is now: "));
        CHECK(d.dirs[1].files[0].dls == 1 || d.dirs[1].files[1].dls == 1);
        // U: upload a file with Zmodem
        std::string up = rxDir + "/UPLOAD.TXT";
        {
            FILE* f = fopen(up.c_str(), "wb");
            for (int i = 0; i < 300; ++i) fprintf(f, "Line %d of a file that a caller sent the board.\r\n", i);
            fclose(f);
        }
        CHECK(waitFor(b, h, "(1)-(Miscellaneous) :"));
        L.text.clear();
        rtype(b, h, "U");
        CHECK(waitFor(b, h, "Filename: "));
        renter(b, h, "UPLOAD.TXT");
        CHECK(waitFor(b, h, "Upload 'UPLOAD  .TXT' to Miscellaneous? "));
        rtype(b, h, "Y");
        CHECK(waitFor(b, h, "Please enter a one line description."));
        renter(b, h, "A test upload");
        CHECK(waitFor(b, h, "Enter an extended description? "));
        rtype(b, h, "N");
        CHECK(waitFor(b, h, "Protocol (?=list) : "));
        auto tx = makeTransfer(XP_ZMODEM, true);
        tx->files = {up};
        tx->send = [&](const std::string& bytes) {
            for (unsigned char c : bytes) h.fromClient.push_back(c);
        };
        h.remoteXfer = tx.get();
        rtype(b, h, "6");
        pump(b, h, 200);
        tx->start();
        for (int i = 0; i < 2000 && !tx->done; ++i) {
            for (int k = 0; k < 16 && tx->wantsPump(); ++k) tx->pump();
            pump(b, h, 20);
        }
        CHECK(tx->done && tx->ok);
        h.remoteXfer = nullptr;
        CHECK(waitFor(b, h, "File uploaded."));
        CHECK(fs::exists(dir + "/DLOADS/MISC/UPLOAD.TXT"));
        CHECK(fs::exists(dir + "/DLOADS/MISC/UPLOAD.TXT") && fs::file_size(dir + "/DLOADS/MISC/UPLOAD.TXT") == fs::file_size(up));
        CHECK(d.dirs[1].files[0].name == "UPLOAD.TXT" && d.dirs[1].files[0].desc == "A test upload");
        CHECK(d.dirs[1].files[0].owner == 2);
        // XMODEM-CRC download (3)
        CHECK(waitFor(b, h, "(1)-(Miscellaneous) :"));
        rtype(b, h, "D");
        CHECK(waitFor(b, h, "Filename: "));
        renter(b, h, "RULES.TXT");
        CHECK(waitFor(b, h, "Protocol (?=list) : "));
        auto xr = makeTransfer(XP_XMODEM_CRC, false);
        xr->dir = rxDir;
        xr->rxName = "RULES.XM";
        xr->send = [&](const std::string& bytes) {
            for (unsigned char c : bytes) h.fromClient.push_back(c);
        };
        h.remoteXfer = xr.get();
        rtype(b, h, "3");
        pump(b, h, 100);
        xr->start();
        for (int i = 0; i < 2000 && !xr->done; ++i) pump(b, h, 20);
        CHECK(xr->done && xr->ok);
        h.remoteXfer = nullptr;
        CHECK(waitFor(b, h, "> File transmission complete."));
        CHECK(fs::exists(rxDir + "/RULES.XM"));
        // the local status box went up at the top right
        CHECK(L.has("Consec Errors:"));
        // Q back to the main menu, /O to hang up fast
        CHECK(waitFor(b, h, "(1)-(Miscellaneous) :"));
        rtype(b, h, "Q");
        CHECK(waitFor(b, h, "[1] [General] :"));
        rtype(b, h, "/O");
        pump(b, h, 500);
        CHECK(b.atWfc());
        CHECK(d.users[1].uploaded == 1 && d.users[1].downloaded == 2);
    }

    // ---- WFC: the open document - P posts it, O edits it
    std::printf("== the document at the WFC\n");
    {
        L.text.clear();
        key(b, 'P');
        CHECK(waitFor(b, h, "Post the document on which sub (?=list) ? "));
        key(b, '3');
        CHECK(waitFor(b, h, "Title: "));
        enter(b, "A letter");
        CHECK(waitFor(b, h, "Posted on Writers' Corner"));
        const Msg& m = d.subs[2].msgs.back();
        CHECK(m.title == "A letter");
        CHECK(m.text.size() == 4 && m.text[1].back() == 1);
        pump(b, h, 1500);
        key(b, 'O');
        CHECK(waitFor(b, h, "WWIV Full-Screen Editor"));
        key(b, K_EXT + SC_PGDN);
        key(b, K_EXT + SC_HOME);
        type(b, "P.S. ");
        key(b, 27);
        type(b, "S");
        pump(b, h, 200);
        CHECK(h.doc.size() == 3 && h.doc[2] == "P.S. Yours truly");
        CHECK(b.atWfc());
    }

    // ---- the sysop's editors at the WFC: the system password first
    std::printf("== WFC editors\n");
    {
        L.text.clear();
        key(b, 'B');
        CHECK(waitFor(b, h, "SY: "));
        enter(b, "SYSOP");
        CHECK(waitFor(b, h, "Subs: D:elete, I:nsert, M:odify, Q:uit, ? : "));
        CHECK(L.has("NN K AR Name"));
        key(b, 'M');
        enter(b, "1");
        CHECK(waitFor(b, h, "Which (A-M,Q) ? "));
        key(b, 'A');
        enter(b, "Retro Computers");
        key(b, 'Q');
        CHECK(waitFor(b, h, "Subs: D:elete, I:nsert, M:odify, Q:uit, ? : "));
        key(b, 'Q');
        pump(b, h, 200);
        CHECK(d.subs[1].name == "Retro Computers");
        // U: the user editor
        L.text.clear();
        key(b, 'U');
        CHECK(waitFor(b, h, "Uedit : "));
        CHECK(L.has("Name: Chris #1"));
        key(b, ']');
        CHECK(waitFor(b, h, "Name: Night Owl #2"));
        CHECK(L.has("PW  : OWLPASS"));
        key(b, 'Q');
        pump(b, h, 200);
        // C: INIT
        L.text.clear();
        key(b, 'C');
        CHECK(waitFor(b, h, "WWIV v4.12 INITIALIZATION"));
        key(b, '1');
        enter(b, "The Retro Room");
        key(b, 'Q');
        pump(b, h, 200);
        CHECK(d.cfg.systemName == "The Retro Room");
        // Z: the activity log
        key(b, 'Z');
        CHECK(waitFor(b, h, "Calls  Active"));
        key(b, ' ');
        pump(b, h, 100);
        // Q: the look picker, F: a command prompt, T: the terminal
        key(b, 'Q');
        key(b, 'F');
        key(b, 'T');
        pump(b, h, 100);
        CHECK(h.quits == 1 && h.dos == 1 && h.terms == 1);
    }

    // ---- the sysop logs on the long way: NN:, PW:, PH:, mail waiting (the feedback)
    std::printf("== the sysop reads feedback\n");
    {
        L.text.clear();
        key(b, ' ');
        CHECK(waitFor(b, h, "Log on? "));
        key(b, 'Y');
        CHECK(waitFor(b, h, "NN: "));
        enter(b, "1");
        CHECK(waitFor(b, h, "PW: "));
        enter(b, "SYSOP");
        CHECK(waitFor(b, h, "PH: ###-###-"));
        enter(b, "0000");
        CHECK(waitFor(b, h, "Mail waiting   : 1"));
        CHECK(waitFor(b, h, "Read your mail now? "));
        key(b, 'Y');
        CHECK(waitFor(b, h, "RE: Validation Feedback"));
        CHECK(waitFor(b, h, "Mail {?} : "));
        key(b, 'D');
        CHECK(waitFor(b, h, "[1] [General] :"));
        CHECK(d.mail.empty());
        CHECK(!d.smw.empty() && d.smw[0].to == 2);   // "Chris #1 read your mail on ..."
        type(b, "/O");
        pump(b, h, 500);
        CHECK(b.atWfc());
    }

    // ---- reload everything: the same board
    std::printf("== reload\n");
    {
        b.stop();
        Data d2;
        CHECK(d2.open(dir, "", err));
        CHECK(d2.users.size() == 2);
        CHECK(d2.users[1].pw == "OWLPASS" && d2.users[1].phone == "212-555-0100" && d2.users[1].sex == 'F');
        CHECK(d2.users[1].year == 75 && d2.users[1].month == 3 && d2.users[1].day == 9);
        CHECK(d2.users[1].sl == 30);
        CHECK(d2.subs[0].msgs.size() == 2);
        CHECK(d2.subs[0].msgs.size() == 2 && d2.subs[0].msgs[1].text.size() == 5 && d2.subs[0].msgs[1].text[4] == "\x02" "Centered");
        CHECK(d2.subs[2].msgs.back().title == "A letter");
        CHECK(d2.dirs[1].files.size() == 3);
        CHECK(d2.cfg.systemName == "The Retro Room");
        CHECK(d2.votes[0].counts.size() > 2 && d2.votes[0].counts[2] == 1);
        CHECK(d2.st.callernum >= 2);
        CHECK(fs::exists(d2.logName(0)));
        std::string log = d2.readText(d2.logName(0));
        CHECK(log.find("NEW USER") != std::string::npos);
        CHECK(log.find("Night Owl #2") != std::string::npos);
        CHECK(d2.readText(dir + "/GFILES/LASTON.TXT").find("Night Owl #2") != std::string::npos);
        CHECK(d2.readText(dir + "/GFILES/AUTO.MSG").find("Line two") != std::string::npos);
    }

    // ---- PCBoard: the same engine running calls as PCBoard 14.5
    std::printf("== PCBoard\n");
    {
        std::string pdir = base + "/pcbtest";
        fs::remove_all(pdir);
        Data pd;
        CHECK(pd.open(pdir, "Chris", err));
        size_t msgs0 = pd.subs[0].msgs.size();
        TestHost ph;
        gH = &ph;
        Bbs pb(pd, ph);
        pb.pcb = true;
        pb.start();
        pump(pb, ph, 800);
        CHECK(pb.atWfc());
        CHECK(waitFor(pb, ph, "Call Waiting"));
        CHECK(shows(pb, "Sysop functions"));
        // a local logon as a new caller
        key(pb, ' ');
        CHECK(waitFor(pb, ph, "What is your first name?"));
        enter(pb, "jane");
        CHECK(waitFor(pb, ph, "What is your last name?"));
        enter(pb, "doe");
        CHECK(waitFor(pb, ph, "JANE DOE not found"));
        key(pb, 'C');
        CHECK(waitFor(pb, ph, "City and State"));
        enter(pb, "Buffalo, NY");
        CHECK(waitFor(pb, ph, "Enter a password"));
        enter(pb, "secret");
        CHECK(waitFor(pb, ph, "Re-enter your password"));
        CHECK(!L.has("SECRET"));   // dots echo
        enter(pb, "secret");
        CHECK(waitFor(pb, ph, "Business or data phone"));
        enter(pb, "716-555-0101");
        CHECK(waitFor(pb, ph, "Home or voice phone"));
        enter(pb, "716-555-0102");
        CHECK(waitFor(pb, ph, "Page length"));
        enter(pb, "");
        CHECK(waitFor(pb, ph, "Expert mode"));
        key(pb, 'N');
        CHECK(waitFor(pb, ph, "Is the information correct"));
        key(pb, '\r');
        CHECK(waitFor(pb, ph, "Main Board Command?"));
        CHECK(L.has("(E) Enter a Message"));
        CHECK(row(pb, 23).find("JANE DOE - BUFFALO, NY") != std::string::npos);   // the sysop's status line
        // a message to ALL in the Main Board
        enter(pb, "E");
        CHECK(waitFor(pb, ph, "To (Enter)='ALL'?"));
        enter(pb, "");
        CHECK(waitFor(pb, ph, "Subject"));
        enter(pb, "Hello from Buffalo");
        CHECK(waitFor(pb, ph, "Enter your text."));
        enter(pb, "First line of the message.");
        enter(pb, "Second line.");
        enter(pb, "");
        CHECK(waitFor(pb, ph, "Text Entry Command"));
        enter(pb, "S");
        CHECK(waitFor(pb, ph, "Saving Message"));
        CHECK(pd.subs[0].msgs.size() == msgs0 + 1);
        CHECK(pd.subs[0].msgs.back().title == "Hello from Buffalo" && pd.subs[0].msgs.back().from == "JANE DOE");
        // read it back with the header
        int id = pd.subs[0].msgs.back().id;
        enter(pb, "R " + std::to_string(id));
        CHECK(waitFor(pb, ph, "Subj: Hello from Buffalo"));
        CHECK(L.has("From: JANE DOE"));
        CHECK(L.has("Second line."));
        CHECK(waitFor(pb, ph, "Message Read Command?"));
        enter(pb, "Q");
        // a receiver-only message to the sysop
        enter(pb, "C");
        CHECK(waitFor(pb, ph, "Subject"));
        enter(pb, "A question");
        CHECK(waitFor(pb, ph, "Enter your text."));
        enter(pb, "Can I have more time?");
        enter(pb, "");
        enter(pb, "S");
        CHECK(waitFor(pb, ph, "receiver only"));
        CHECK(!pd.mail.empty() && pd.mail.back().toNum == 1 && pd.mail.back().title == "A question");
        // conferences, files, the user list
        enter(pb, "J 1");
        CHECK(waitFor(pb, ph, "Conference Joined"));
        CHECK(waitFor(pb, ph, "(1) Command?"));
        enter(pb, "A");
        CHECK(waitFor(pb, ph, "Main Board (0) Joined"));
        enter(pb, "F 1");
        CHECK(waitFor(pb, ph, "Description of File Contents"));
        CHECK(L.has(pd.dirs[1].files[0].name));
        enter(pb, "L *.TXT");
        CHECK(waitFor(pb, ph, "file(s) found"));
        enter(pb, "USER");
        CHECK(waitFor(pb, ph, "BUFFALO, NY"));
        enter(pb, "XYZZY");
        CHECK(waitFor(pb, ph, "Invalid Entry!"));
        // goodbye: back to Call Waiting
        enter(pb, "G");
        CHECK(waitFor(pb, ph, "Log off now"));
        key(pb, '\r');
        CHECK(waitFor(pb, ph, "Thanks for calling"));
        for (int i = 0; i < 200 && !(pb.atWfc() && shows(pb, "Call Waiting")); ++i) pump(pb, ph, 20);
        CHECK(shows(pb, "Call Waiting"));
        CHECK(pb.atWfc());
        // a caller on the line: graphics, then the name and the password in dots
        ph.callIn = true;
        pump(pb, ph, 400);
        CHECK(waitFor(pb, ph, "Do you want ANSI graphics"));
        renter(pb, ph, "N");
        CHECK(waitFor(pb, ph, "What is your first name?"));
        renter(pb, ph, "JANE DOE");
        CHECK(waitFor(pb, ph, "Password (Dots will echo)?"));
        renter(pb, ph, "secret");
        CHECK(waitFor(pb, ph, "Main Board Command?"));
        CHECK(said(ph, "Password (Dots will echo)? ......"));
        renter(pb, ph, "BYE");
        for (int i = 0; i < 200 && !pb.atWfc(); ++i) pump(pb, ph, 20);
        CHECK(said(ph, "Thanks for calling"));
        CHECK(ph.hangups >= 1);
        pb.stop();
        Data pd2;
        CHECK(pd2.open(pdir, "", err));
        CHECK(pd2.findUser("JANE DOE") == 2);
        CHECK(pd2.users.size() == 2 && pd2.users[1].note == "BUFFALO, NY" && pd2.users[1].pw == "SECRET");
        CHECK(pd2.users[1].logons == 2);
        CHECK(pd2.subs[0].msgs.back().title == "Hello from Buffalo");
    }

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
