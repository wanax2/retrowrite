// wwiv.h - WWIV v4.12 (Wayne Bell, 1988-1990), the bulletin board system, as its source has it:
// the WFC ("waiting for caller") screen with the sysop's top-of-screen data, the NN: / PW: / PH:
// logon and the new-user application, the [1] [General] : prompt with "T - hh:mm:ss" over it,
// Q-scan pointers, the Read:(1-n,^n),? : prompt, the line editor with its ruler and /ES /ABT /RL
// /TI /C: /SU commands, E-mail with its Mail {?} : prompt, G-files, the transfer section with
// XMODEM / XMODEM-CRC / YMODEM / batch (and Zmodem as an external protocol), the auto-message,
// BBS list, voting, defaults with eight colours, the sysop's F-keys and chat, and the sysop's
// editors (BOARDEDIT, DIREDIT, GFILEEDIT, UEDIT, IVOTES, TEDIT) with //commands. Menus come from
// GFILES\MENUS.MSG / MENUSANS.MSG and help from HELP.MSG, in WWIV's own format.
//
// No Windows dependencies: the look (apps/bbs/dos/wwivlook.cpp) supplies a Host - the caller's
// line, the PC speaker, Scroll Lock, RetroWrite's documents - and feeds keys in. The whole board,
// WFC included, runs as one program on a coroutine (its own thread, handing control back and
// forth with the caller as Salt does), so it reads like the sequential C it imitates. Like WWIV it
// writes the local screen itself (80 x 25 cells, the protected lines at the top included); the
// look paints those cells. Text is CP437, as on a DOS BBS; the board's files are CP437 text.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace wwiv {

const char* const kVersion = "WWIV v4.12";
// Bbs::flavor: the BBS program a call is run as (flavsess.cpp); 0 = WWIV or PCBoard (Bbs::pcb)
enum { FL_NONE = 0, FL_VISIONX, FL_TELEGARD, FL_RENEGADE, FL_WILDCAT };

// keys from the local keyboard that aren't characters: K_EXT + the BIOS scan code, as WWIV read
// them (a zero, then the scan code)
enum : int {
    K_EXT = 0x100,
    SC_F1 = 59,     // F1..F10 = 59..68
    SC_HOME = 71, SC_UP = 72, SC_PGUP = 73, SC_LEFT = 75, SC_RIGHT = 77, SC_END = 79, SC_DOWN = 80,
    SC_PGDN = 81, SC_INS = 82, SC_DEL = 83,
    SC_SF1 = 84,    // Shift-F1..F10 = 84..93
    SC_CF1 = 94,    // Ctrl-F1..F10 = 94..103
    SC_AF1 = 104,   // Alt-F1..F10 = 104..113
};
// the full-screen editor's own key codes (it reads ANSI cursor keys from callers too)
enum : int { E_UP = 0x1000, E_DOWN, E_LEFT, E_RIGHT, E_HOME, E_END, E_PGUP, E_PGDN, E_INS, E_DEL };

// user status bits (sysstatus)
enum : unsigned {
    SS_ANSI = 0x0001, SS_COLOR = 0x0002, SS_PAUSE = 0x0008, SS_EXPERT = 0x0010,
    SS_FULLSCREEN = 0x0040, SS_NSCAN_FILES = 0x0080, SS_FUNKY = 0x0100,
};
// restrictions, in the order of the letters "LCMA*PEVKNU"
enum : unsigned {
    R_LOGON = 0x0001, R_CHAT = 0x0002, R_VALIDATE = 0x0004, R_AUTOMSG = 0x0008, R_ANONY = 0x0010,
    R_POST = 0x0020, R_EMAIL = 0x0040, R_VOTE = 0x0080, R_AUTODEL = 0x0100, R_NET = 0x0200, R_UPLOAD = 0x0400,
};
const char* const kRestrictString = "LCMA*PEVKNU     ";
// abilities of a security level
enum : unsigned {
    AB_POST_ANONY = 0x01, AB_EMAIL_ANONY = 0x02, AB_READ_POST_ANONY = 0x04, AB_READ_EMAIL_ANONY = 0x08,
    AB_LIMITED_COSYSOP = 0x10, AB_COSYSOP = 0x20,
};
// exemptions
enum : int { EX_RATIO = 0x01, EX_TIME = 0x02, EX_ALL = 0x04, EX_POST = 0x08 };
// a message's anony value (who sent it)
enum : int { AN_SENDER = 0x01, AN_SENDER_DA = 0x02, AN_SENDER_PP = 0x03, AN_RECEIVER = 0x10, AN_RECEIVER_DA = 0x20, AN_RECEIVER_PP = 0x30 };
// a post's status
enum : int { ST_UNVALIDATED = 0x01, ST_DELETE = 0x02, ST_NO_DELETE = 0x04, ST_PENDING_NET = 0x08 };
// a directory's mask
enum : int { MASK_PD = 0x0001, MASK_NO_UPLOADS = 0x0004, MASK_ARCHIVE = 0x0008 };
const int kNumComputers = 10;
extern const char* const kComputers[kNumComputers];

struct User {
    int num = 0;
    std::string name, realName, phone, callsign, note, pw, laston = "Never.", firston;
    char sex = 'M';
    int month = 0, day = 0, year = 0;      // birthdate (year - 1900); 0 = not given
    int comp = 0;                          // index into kComputers
    int sl = 10, dsl = 10, exempt = 0, sysopsub = 255;
    unsigned restrict = 0, ar = 0, dar = 0, sysstatus = SS_PAUSE | SS_NSCAN_FILES;
    bool deleted = false;
    int screenchars = 80, screenlines = 25;
    int defed = 0;                         // 0 the line editor, n the n'th full-screen editor
    int defprot = 0;                       // 0 none, 2 XMODEM ...
    int optional = 0;                      // optional lines (0 all .. 10 none)
    int numExtended = 0;                   // lines of extended file descriptions to list
    int assPts = 0;
    uint8_t colors[8] = {7, 11, 14, 5, 31, 2, 140, 9};
    uint8_t bwcolors[8] = {7, 15, 15, 15, 112, 15, 143, 7};
    std::string macros[3];                 // ^D ^F ^A
    int logons = 0, ontoday = 0, illegal = 0;
    int msgpost = 0, emailsent = 0, feedbacksent = 0, posttoday = 0, etoday = 0, fsenttoday = 0;
    int msgread = 0, uploaded = 0, downloaded = 0;
    long long uk = 0, dk = 0;              // kilobytes
    double timeon = 0, timeontoday = 0, extratime = 0;   // seconds
    int forwardusr = 0;
    long long daten = 0;                   // time of the last logoff (the new-files date)
    std::map<std::string, int> qscnptr;    // sub key -> the newest message read there
    std::map<std::string, bool> noqscan;   // subs taken out of the Q-scan
    std::map<std::string, bool> nonscan;   // directories taken out of the N-scan
    std::map<int, int> votes;              // question (0-19) -> answer (1-based)
    int age() const;
};

struct Msg {
    int id = 0;                            // the Q-scan number: grows, never reused in a sub
    std::string title, from;               // from: "Night Owl #12" (the message's name line)
    int fromNum = 0;
    long long date = 0;
    int anony = 0;                         // AN_SENDER ...
    int status = 0;                        // ST_ ...
    std::vector<std::string> text;         // the body (after WWIV's name and date lines)
};

struct Sub {
    std::string key, name;                 // key: the file name (GENERAL)
    char keych = 0;                        // a key of its own instead of a number
    int readSL = 10, postSL = 20, age = 0, maxMsgs = 50;
    char anony = 'N';                      // N Y D(ear Abby) F(orced) R(eal name)
    unsigned ar = 0;
    int type = 0, storage = 2;             // WWIVnet sub type; storage type (kept for the editor)
    bool valNet = false, ansiOnly = false;
    std::vector<Msg> msgs;
    int nextId = 1;
};

struct FileRec {
    std::string name, desc, by, date;      // name "README.TXT"; date "mm/dd/yy"
    long long daten = 0;
    unsigned long long size = 0;
    int dls = 0, owner = 0, mask = 0;
    std::string ext;                       // the extended description (lines, CR LF)
};

struct Dir {
    std::string key, name, path;           // path: the folder (UTF-8)
    int dsl = 10, age = 0, maxFiles = 200, mask = 0, type = 0;
    unsigned dar = 0;
    std::vector<FileRec> files;
};

struct GSection {
    std::string key, name;                 // key: the folder under GFILES
    int sl = 10, age = 0, maxFiles = 99;
    unsigned ar = 0;
};

struct GFile {
    std::string name, desc;
    long long daten = 0;
};

struct Vote {
    std::string question;                  // empty: no question in this slot
    std::vector<std::string> answers;
    std::vector<int> counts;
};

struct Mail {
    int id = 0;
    int fromNum = 0, toNum = 0;
    std::string from, title;               // from: the name line
    long long date = 0;
    int anony = 0;
    std::vector<std::string> text;
};

struct Chain {
    std::string desc, file;
    int sl = 10;
    unsigned ar = 0;
    bool ansi = false, noDos = false, no300 = false, shrink = false;
};

struct SlRec {
    int perDay = 60, perLogon = 30, msgsRead = 255, emails = 5, posts = 10;
    unsigned ability = 0;
};

struct AutoVal {
    int sl = 10, dsl = 10;
    unsigned ar = 0, dar = 0, restrict = 0;
};

struct Config {
    std::string systemName = "RetroWrite BBS", sysopName = "The Sysop";
    std::string sysPassword = "SYSOP";     // SY:
    std::string newUserPassword;           // empty: anyone may apply
    bool closed = false, freePhone = false, noAlias = false, twoWay = true, twoColor = false, noXfer = false;
    int maxUsers = 500, maxWaiting = 50, newUserSL = 10, newUserDSL = 10;
    unsigned newUserRestrict = 0;
    int newUploads = 0;                    // the directory uploads from unvalidated callers go to
    double reqRatio = 0, postCallRatio = 0;
    int sysopLow = 0, sysopHigh = 0;       // sysop hours (minutes after midnight); equal = any time
    int answer = 0;                        // 0 off, 1 Telnet, 2 modem
    int telnetPort = 2323;
    std::string comPort = "COM1";
    int baud = 38400;
    std::string modemInit = "ATZ|~ATE0V1S0=0M0|", answerCmd = "ATA|";
    SlRec sl[256];
    AutoVal autoval[10];
    Config();
};

struct Status {
    std::string date1, date2, date3;       // mm/dd/yy: today, yesterday ...
    int callsToday = 0, msgsToday = 0, emailToday = 0, fbToday = 0, ulToday = 0, activeToday = 0;
    long long callernum = 0;
    int amsgUser = 0, amsgAnony = 0;
};

struct ShortMsg {
    int to = 0;
    std::string text;
};

class Data {
public:
    std::string dir;                       // the BBS folder (UTF-8)
    Config cfg;
    Status st;
    std::vector<User> users;               // index = number - 1
    std::vector<Sub> subs;
    std::vector<Dir> dirs;
    std::vector<GSection> gsecs;
    std::vector<Vote> votes;               // 20 slots
    std::vector<Mail> mail;
    std::vector<ShortMsg> smw;
    std::vector<Chain> chains;
    int nextMail = 1;
    std::function<long long()> clock;      // time_t; tests set it

    // load (creating a fresh board - subs, files, G-files, menus, a vote - when the folder is new)
    bool open(const std::string& folder, const std::string& sysopName, std::string& err);
    void saveConfig();
    void saveStatus();
    void saveUsers();
    void saveSubs();
    void saveSub(int i);
    void saveDirs();
    void saveDir(int i);
    void saveGsecs();
    void saveVotes();
    void saveMail();
    void saveSmw();
    void saveChains();

    long long now() const;
    std::string date() const;              // "mm/dd/yy"
    std::string times() const;             // "hh:mm:ss"
    double timer() const;                  // seconds since midnight
    void beginDay();                       // a new day: ZLOG, the "today" counters, the old logs
    std::vector<std::string> zlog() const; // newest first: "date|calls|active|posts|email|fback|up"
    int findUser(const std::string& nameOrNumber) const;   // 0 if none
    int activeUsers() const;
    int waiting(int user) const;
    std::string gfiles() const { return dir + "/GFILES/"; }
    std::string temp() const { return dir + "/TEMP/"; }
    std::string logName(int daysAgo) const;                // "GFILES/yymmdd.LOG"
    void sl1(const std::string& line);                     // a line of the sysop's log, as is
    void sysoplog(const std::string& line);                // a line, indented
    void sysopchar(const std::string& cmd);                // a command, run together on one line
    std::vector<GFile> gfileList(const GSection& g) const; // in the section's order
    void saveGfileList(const GSection& g, const std::vector<GFile>& l);
    void addShortMsg(int to, const std::string& text);
    std::string readText(const std::string& path) const;
    bool writeText(const std::string& path, const std::string& text) const;
    bool appendText(const std::string& path, const std::string& text) const;
    bool exists(const std::string& path) const;
    void removeFile(const std::string& path) const;

private:
    int logMid = 0;
};

// what the board needs from its surroundings
struct Host {
    virtual ~Host() {}
    virtual void out(const std::string& bytes) = 0;          // to the caller (only while one is on)
    virtual bool caller() { return false; }                  // a call has come in (the WFC logs it on)
    virtual bool carrier() = 0;                              // the caller is still there
    virtual void hangup() = 0;
    virtual std::string speed() { return "2400"; }           // curspeed: "2400", "Telnet"
    virtual size_t pending() { return 0; }                   // bytes not yet sent to the caller
    virtual void transferMode(bool on) {}                    // Telnet: raw bytes while a protocol runs
    virtual void beep(int ms) {}                             // the PC speaker
    virtual void paging(bool on) {}                          // a chat call is waiting (the speaker ticks)
    virtual bool scrollLock() { return true; }               // the sysop is available
    virtual void setScrollLock(bool on) {}
    virtual void answer() {}                                 // WFC A: pick up the phone (ATA)
    virtual void lineChanged() {}                            // the answering settings changed
    virtual void dropToDos() {}                              // WFC F, //DOS, Shift-F10: a command prompt
    virtual void terminal() {}                               // WFC T: the terminal program
    virtual void quit() {}                                   // WFC Q
    // RetroWrite's open document as CP437 lines (paragraphs); empty title = none
    virtual std::vector<std::string> documentLines(std::string& title) { return {}; }
    virtual bool setDocumentLines(const std::vector<std::string>& lines) { return false; }
    virtual void newDocument(const std::string& title, const std::vector<std::string>& lines) {}
};

struct In {
    int c;
    bool local;
};

class Session;

class Bbs {
public:
    Bbs(Data& d, Host& h);
    ~Bbs();
    void start();                        // the board: WFC, calls, WFC ...
    void stop();                         // ends at once (RetroWrite closing)
    void tick(int ms);                   // time passes; lets the board run
    void input(int c, bool local);       // a key / byte
    bool running() const { return run; }
    bool pcb = false;                    // run calls as PCBoard 14.5 (pcbsess.cpp); set before start()
    int flavor = 0;                      // FL_VISIONX ... : run calls as that program (flavsess.cpp)

    // the local screen, as WWIV wrote it: 25 rows of 80 cells (character | attribute << 8)
    const uint16_t* cells() const;
    int curX() const;
    int curY() const;
    bool online() const;                 // a user is on (not at the WFC)
    bool remote() const;                 // ... over the line
    bool inTransfer() const;
    bool atWfc() const;                  // waiting for a caller (calls may come in)
    std::string ended;                   // why the board stopped (an error)

private:
    friend class Session;
    Data& D;
    Host& H;
    std::unique_ptr<Session> s;
    std::thread th;
    std::mutex mu;
    std::condition_variable cv;
    bool myTurn = false, run = false, stopping = false, finished = false;
    std::deque<In> inq;
    long long ms = 0;                    // the board's clock (tick)
    void resume();
    void yield();                        // board side (throws when stopping)
    void body();
};

}  // namespace wwiv
