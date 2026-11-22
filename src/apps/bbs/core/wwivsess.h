// wwivsess.h - inside WWIV: the program that runs on Bbs's coroutine thread. The names follow
// WWIV 4.12's source (outchr, getkey, inli, mmkey, read_message1, topscreen, getcaller, logon,
// mainmenu, scan, inmsg, uedit ...) so the C it imitates can be read alongside. Split over
//   wwivio.cpp    the coroutine, the local screen, output, input, the top of the screen, chat
//   wwivcall.cpp  WFC, NN: logon, new users, logon / logoff, the main menu and its commands
//   wwivmsg.cpp   the message base, E-mail, the line editor and the full-screen editor
//   wwivxfer.cpp  the transfer section, protocols, batch, archives
//   wwivsys.cpp   the sysop's editors and commands, INIT
//   pcbsess.cpp   PCBoard: the same board run as PCBoard 14.5 ran a call (Bbs::pcb)
#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include "wwiv.h"

namespace wwiv {

struct Hangup {};   // the caller is gone (hangup was set): back to the main loop, which logs off
struct Stop {};     // Bbs::stop - RetroWrite closing

struct USub {       // usub[] / udir[]: what this user may use, with the keys typed for it
    std::string keys;
    int subnum = -1;
};

struct BatchRec {
    std::string filename;
    int dir = 0;
    double time = 0;
    bool sending = true;
    long long len = 0;
};

// a line of the full-screen editor: soft = the paragraph goes on (a word-wrap, not Enter)
struct ELine {
    std::string t;
    bool soft = false;
};

class Session {
public:
    explicit Session(Bbs& b);
    void main();                        // WWIV's main(): WFC, a call, WFC ...

    // the local screen (what WWIV wrote to video memory)
    uint16_t scr[25][80];
    int cx = 0, cy = 0;
    bool inXfer = false;
    bool useron = false, incom = false;
    bool atWfc() const { return wfc; }

private:
    Bbs& B;
    Data& D;
    Host& H;

    // ---------------------------------------------------------------- WWIV's globals
    User thisuser;
    int usernum = 0, realsl = 0;
    bool wfc = false, outcom = false, liveUser = true, hangup = false, echo = true, lecho = true;
    int usingModem = 0;                 // 1 a caller, 0 local, -1 fast logon
    bool okskey = true, okmacro = true, checkit = false;
    bool chatting = false, chatcall = false, chatFile = false, twoColor = false, sysopAlert = false;
    bool lastcon = false;
    int linesListed = 0, screenlinest = 25, topline = 0, topdata = 2;
    int screenbottom = 24, defscreenbottom = 24;
    int curatr = 7;
    bool changeColor = false;
    std::string ansistr;
    int oldx = 0, oldy = 0;
    std::string endofline;
    std::string charbuffer;             // a macro being typed
    size_t charbufferpointer = 0;
    int helpl = 0;
    bool ihelp = false;
    int cursub = 0, curdir = 0;
    bool curdloads = false;
    bool express = false, expressabort = false;
    int msgreadlogon = 0, fsenttoday = 0;
    bool useWorkspace = false;
    long long nscandate = 0;
    std::string irt, chatreason, curspeed = "KB", xdate;
    double timeon = 0, extratimecall = 0;
    std::vector<BatchRec> batch;
    double batchtime = 0;
    int numbatchdl = 0;
    std::vector<USub> usub, udir;
    std::string dc, dcd, odc;
    std::string globalCapture;          // Shift-F1: GLOBAL.TXT
    bool capturing = false;
    bool smwcheck = false, mailcheck = false;
    std::string rbuf;                   // bytes on their way to the caller
    int sinceYield = 0;                 // characters written since the board last let others run
    unsigned char andwith = 0xff;
    long long lastTick = 0, lastKeyMs = 0;
    int numListed = 0;
    std::string netEmailName, originStr;
    int deletedFlag = 0;
    bool realNameLine = false;          // inmsg: the sub wants the real name on the message
    bool fsedKeys = false;              // the full-screen editor is reading the cursor keys
    int modemSpeed = 2400;
    int lastFilesDone = 0;

    // ---------------------------------------------------------------- wwivio.cpp
public:
    void yieldB();                      // B.yield(), with the caller's bytes sent first
private:
    void flushRemote();
    void sleepMs(int ms);
    void wait1(long ticks) { sleepMs((int)(ticks * 55)); }
    // the local screen
    void scrollUp(int t, int b, int l);
    void movecsr(int x, int y);
    int wherex() const { return cx; }
    int wherey() const { return cy - topline; }
    void lf();
    void cr() { cx = 0; }
    void clrscrb();
    void bsLocal();
    void out1chx(unsigned char ch);
    void out1ch(unsigned char ch);
public:
    void outs(const std::string& s);    // to the local screen only
private:
    void setProtect(int l);
    struct ScreenSave {
        uint16_t s[25][80];
        int x, y, top, atr;
    };
    void savescreen(ScreenSave& s);
    void restorescreen(const ScreenSave& s);
    void makewindow(int x, int y, int xlen, int ylen);
    enum { PREV = 1, NEXT = 2, DONE = 4, NUM_ONLY = 1, UPPER_ONLY = 2, ALL = 4, SET = 8 };
    void editline(std::string& s, int len, int status, int& rc, const std::string& ss);
    void prWait(bool on);
    // output
    std::string makeansi(int attr);
    void executeAnsi();
public:
    void outchr(unsigned char c);
    void outstr(const std::string& s);
    void nl();
    void pl(const std::string& s);
private:
    void backspace();
    void setc(int attr);
    void pausescr();
    void ansic(int n);
    void prt(int i, const std::string& s);
    void mpl(int n);
    // input
    void checkhangup();
    void checkHang() {
        if (hangup) throw Hangup{};
    }
    bool empty();
    bool localWaiting();
    int getchd();                       // a local key (scan codes as K_EXT + scan)
    int inkey();
    void skey(int scan);
    void skey1(int& ch);
    void ptime();
    void reprint();
    void printHelp(int n);
    struct SavedLine {
        std::vector<uint16_t> cells;
        std::string eol;
        int atr;
    };
    SavedLine savel();
    void restorel(const SavedLine& l);
public:
    int getkey();
private:
    void input1(std::string& s, int maxlen, bool lc, bool crend);
    std::string input(int len);
    std::string inputl(int len);
    bool yn();
    bool ny();
    char onek(const std::string& s);
    std::string mmkey(int dl);
    void inli(std::string& s, std::string& rollover, int maxlen, bool crend);
    void checka(bool& abort, bool& next);
    void pla(const std::string& s, bool& abort);
    void plan(const std::string& s, bool& abort, bool& next);
    void osan(const std::string& s, bool& abort, bool& next);
    // the top of the screen
    void topscreen();
    void tleft(bool x);
    // chat, the sysop's keys
    void chat1(const std::string& chatline, bool twoWay);
    void twoWayChat(std::string& s, std::string& rollover, int maxlen, bool crend);
    int tx1 = 1, ty1 = 1, tx2 = 1, ty2 = 13, cp0 = 0, cp1 = 0;
    char side0[12][162], side1[12][162];
    void reqchat();
    void valCurUser();
    void setAutoval(int n);
    // text files, menus, messages on the screen
    void showText(const std::string& body, bool& abort, bool& next, bool isFile);
    void readMessage1(const std::string& name, const std::string& date, const std::vector<std::string>& text, int an, bool readit, bool& next);
    bool printfile(const std::string& fn);
    std::string menuSection(const std::string& file, int n);
    void printmenu(int i);

    // utilities
    std::string nam(const User& u, int un);
    std::string date() { return D.date(); }
    std::string times() { return D.times(); }
    double timer() { return (double)D.now(); }
    std::string ctim(double d);
    double nsl();
    bool so() { return thisuser.sl == 255; }
    bool cs();
    bool lcs();
    bool dcs();
    bool okansi() { return (thisuser.sysstatus & SS_ANSI) != 0; }
    bool checkcomp(const char* s);
    bool sysop1() { return H.scrollLock(); }
    bool sysop2();
    bool okfsed();
    double ratio();
    double postRatio();
    int yearsOld(int m, int d, int y);
    void sysoplog(const std::string& s);
    void sysopchar(const std::string& s);
    void sl1(const std::string& s) { D.sl1(s); }
    User readUser(int un);
    void writeUser(int un, const User& u);
    int finduser(const std::string& s);
    int finduser1(const std::string& s);
    std::vector<int> namesList();       // smallist: user numbers in name order
    void changedsl();
    void ssm(int un, const std::string& s);
    void rsm(int un);
    int waiting(int un) { return D.waiting(un); }
    int fwaiting() { return D.waiting(1); }
    void frequentInit();
    int checkpw();
    const SlRec& slr() { return D.cfg.sl[std::max(0, std::min(255, thisuser.sl))]; }
    int subOf(int us) { return us >= 0 && us < (int)usub.size() ? usub[us].subnum : -1; }
    int dirOf(int ud) { return ud >= 0 && ud < (int)udir.size() ? udir[ud].subnum : -1; }

    // ---------------------------------------------------------------- wwivcall.cpp
    void endBbs();
    void getcaller();
    void getuser();
    bool checkName(const std::string& nn);
    void inputName();
    void inputRealname();
    void inputCallsign();
    void inputPhone();
    void inputSex();
    void inputAge(User& u);
    void inputComptype();
    void inputScreensize();
    void inputPw();
    void inputAnsistat();
    void newuser();
    void logon();
    void logoff();
    void mainmenu();
    void sublist();
    void dirlist();
    void textEdit();
    void sendEmail();
    void readAutomessage();
    void writeAutomessage1();
    void writeAutomessage();
    void bbslist();
    void killOldEmail();
    void listUsers();
    void printQuest(const std::vector<int>& map);
    bool printQuestion(int i, int ii);
    void voteQuestion(int i, int ii);
    void vote();
    void listSec(const std::vector<int>& map);
    void listGfiles(const std::vector<GFile>& g);
    void gfileSec(int sn);
    void gfiles();
    int fillSec(int sn);
    void selectEditor();
    void printCurStat();
    std::string cn(int c);
    std::string describe(int col);
    void colorList();
    void changeColors();
    void lConfigQscan();
    void configQscan();
    void listMacro(const std::string& s);
    void makeMacros();
    void inputPw1();
    void modifyMailbox();
    void optionalLines();
    void defaults();
    void yourinfo();
    void uploadPost();
    void doChains();
    void runChain(int cn);
    void printLocalFile(const std::string& a, const std::string& b);
    void wfcEditDocument();
    void wfcPostDocument();

    // ---------------------------------------------------------------- wwivmsg.cpp
    std::string workspacePath() { return D.temp() + "INPUT.MSG"; }
    void loadWorkspace(const std::string& fn, bool noEdit);
    bool inmsg(std::vector<std::string>& text, std::string& title, int& anony, bool needtitle, bool fsed);
    std::string nameLine();
    int forwardm(int un);
    void email(int un, bool forceit, int anony);
    void imail(int un);
    int curlsub() { return subOf(cursub); }
    void deletePost(int sn, int mn);   // mn 1-based
    void post();
    void extractOut(const std::vector<std::string>& text, const std::string& head);
    void readMessage(int sn, int n, bool& next, int& val);
    void scan(int msgnum, int optype, int& nextsub);
    void qscan(int bn, int& ns);
    void nscan(int ss);
    void scan2();
    void delmail(int id);
    void readmail();
    void removePost();
    void multimail(const std::vector<int>& un);
    int oneuser(std::vector<std::string>& mml);
    void addList(std::vector<int>& un, int maxu, bool allowdup, std::vector<std::string>* mml);
    void slashE();
    void mailr();
    // the full-screen editor ("external" in WWIV: defaults 9 picks it)
    bool externalEdit(std::vector<std::string>& paras, std::string& title, int maxLines, const std::string& heading);
    int fsKey();
    bool fullScreen(std::vector<ELine>& L, std::string& title, int maxLines, const std::string& heading);
    static std::vector<ELine> toELines(const std::vector<std::string>& paras, int width);
    static std::vector<std::string> fromELines(const std::vector<ELine>& L);

    // ---------------------------------------------------------------- wwivxfer.cpp
    void dlmainmenu();
    bool okfn(const std::string& s);
    std::string align(std::string s);
    bool compare(const std::string& a, const std::string& b);
    std::string stripfn(const std::string& fn);
    bool ratioOk();
    int recno(int dn, const std::string& s, int from = 0);
    void printinfo(int dn, const FileRec& u, bool& abort);
    void printtitle(int ud, bool& abort);
    std::string fileMask();
    void listfiles();
    void nscandir(int ud, bool& abort, bool title);
    void nscanall();
    void searchall();
    bool printfileinfo(const FileRec& u, int dn);
    void upload(int dn);
    int tryToDownload(const std::string& s, int dn, bool title);
    void download();
    void setldate();
    void finddescription();
    void arcL();
    bool listArcOut(const std::string& fn, const std::string& dir);
    void yourinfodl();
    void lConfigNscan();
    void configNscan();
    void xferDefaults();
    void removefile();
    void printExtended(const std::string& ext, bool& abort, int numlist, bool indent);
    void modifyExtendedDescription(std::string& ext);
    void moveFile();
    void sortdir(int dn, int type);
    void sortAll(int type);
    void renameFile();
    bool uploadFile(const std::string& fn, int dn);
    bool uploadall(int dn);
    void downloadTempArc();
    void addTempArc();
    void delTemp();
    void listTempDir();
    void tempExtract();
    void listTempText();
    void temporaryStuff();
    void listbatch();
    void delbatch(int i);
    void downloaded(const std::string& fn);
    void ymbatchdl(bool had);
    void zbatchdl(bool had);
    void batchdl();
    int getProtocol(int dl);
    void sendFile(const std::string& fn, bool& sent, bool& abort, const std::string& sfn, int dn, long long fs);
    void receiveFile(const std::string& fn, bool& received);
    bool asciiSend(const std::string& fn, double& percent);
    bool runTransfer(int proto, bool sending, const std::vector<std::string>& files, const std::string& rxDir,
                     const std::string& rxName, std::vector<std::string>& received, double* percent = nullptr);

    // ---------------------------------------------------------------- wwivsys.cpp
    void boarddata(int n, std::string& s);
    void showsubs();
    void modifySub(int n);
    void insertSub(int n);
    void deleteSub(int n);
    void boardedit();
    void showdirs();
    void modifyDir(int n);
    void insertDir(int n);
    void deleteDir(int n);
    void dlboardedit();
    void showsec();
    void modifySec(int n);
    void gfileedit();
    void showchains();
    void modifyChain(int n);
    void chainedit();
    void printQuests();
    void setQuestion(int ii);
    void ivotes();
    void voteprint();
    void deluser(int un);
    void printData(int un, const User& u, bool full);
    std::string searchPattern;
    size_t spPos = 0;
    bool matchUser(const User& u);
    void changeopt();
    void uedit(int usern);
    void valuser(int un);
    void prstatus();
    void zlog();
    void chuser();
    void tedit(const std::string& fn);
    void printPendingList();
    void printNetListing();
    void initConfig();                  // WFC C: what INIT.EXE set

    // ---------------------------------------------------------------- pcbsess.cpp: PCBoard
    bool pcbBottom = false;             // the two status lines at the bottom of the sysop's screen
    bool pcbMenuShown = false;
    void pcbMain();
    void pcbWfc();
    void pcbWfcScreen();
    void pcbStatus();
    void pcbColor(int a);
    void pcbPrompt(const std::string& s);
    std::string pcbAsk(const std::string& s, int len, bool up);
    bool pcbYes(const std::string& s, bool def);
    std::string pcbPassword(const std::string& s);
    std::string pcbConfName(int us);
    int pcbMinutes();
    void pcbGetuser();
    bool pcbNewuser(const std::string& name);
    void pcbLogon();
    void pcbNews();
    void pcbMenu();
    void pcbCommand();
    void pcbHelp(const std::string& topic);
    void pcbJoin(const std::string& arg, bool abandon);
    void pcbHeader(const std::string& to, const std::string& from, const std::string& subj, long long date, int num, int of,
                   const std::string& status, const std::string& conf);
    void pcbRead(const std::vector<std::string>& args, bool quick);
    bool pcbEditor(std::vector<std::string>& text);
    void pcbEnter(int toUser, const std::string& reTitle, const std::string& reTo);
    void pcbKill(const std::vector<std::string>& args);
    void pcbMail();
    void pcbZippy(const std::string& arg);
    void pcbBulletins(const std::vector<std::string>& args);
    void pcbListDir(int ud, bool& abort, const std::string& onlyNewSince, const std::string& match);
    void pcbFiles(const std::vector<std::string>& args);
    void pcbNewFiles(const std::string& since);
    void pcbLocate(const std::string& arg, bool quiet);
    void pcbDownload(const std::vector<std::string>& args);
    void pcbUpload();
    std::string pcbProtoName(int p);
    void pcbProtocol(const std::string& arg);
    void pcbPage();
    void pcbDoor(const std::string& arg);
    void pcbUsers(const std::string& arg);
    void pcbView();
    void pcbWrite();
    void pcbGoodbye(bool fast);

    // ---------------------------------------------------------------- flavsess.cpp: ViSiON-X, Telegard, Renegade, Wildcat!
    bool flBottom = false;              // the status line at the bottom of the sysop's screen
    bool flMenuShown = false;
    int flMenuId = 0;                   // 0 main, 1 messages, 2 files, 3 e-mail
    const char* flName() const;
    const char* flVersion() const;
    void flMain();
    void flWfc();
    void flWfcScreen();
    void flStatus();
    void flColor(int a);
    std::string flAsk(const std::string& s, int len, bool upper);
    std::string flSecret(const std::string& s);
    int flMinutes();
    bool flCheckPw(int un);
    void flGetuser();
    void flShowMenu();
    void flCommand();
    void flAskArea(bool files);
    void flTextFile(const std::string& name, const std::string& title, bool add, int maxLines);
    void flAction(int a);
};

}  // namespace wwiv
