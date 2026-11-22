// wwivsys.cpp - WWIV 4.12's sysop side: BOARDEDIT (subs), DIREDIT (directories), GFILEEDIT,
// CHAINEDIT, IVOTES / VOTEPRINT, UEDIT with its search patterns, ! (validate a user), STATUS,
// ZLOG, CHUSER, the line-oriented text editor (TEDIT), and - standing in for INIT.EXE - the
// configuration the WFC's C key edits. From SUBEDIT.C, DIREDIT.C, GFLEDIT.C, CHNEDIT.C,
// VOTEEDIT.C, UEDIT.C, SYSOPF.C and TEDIT.C.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include "wwivsess.h"

namespace fs = std::filesystem;

namespace wwiv {

namespace {
std::string S(long long v) { return std::to_string(v); }
std::string arLetter(unsigned ar) {
    for (int i = 15; i >= 0; --i)
        if (ar & (1u << i)) return std::string(1, (char)('A' + i));
    return "";
}
std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> v;
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find('\n', i);
        if (e == std::string::npos) e = s.size();
        std::string l = s.substr(i, e - i);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        v.push_back(l);
        i = e + 1;
    }
    if (!v.empty() && v.back() == "\x1a") v.pop_back();
    if (!v.empty() && !v.back().empty() && v.back().back() == 26) v.back().pop_back();
    return v;
}
}  // namespace

// ================================================================== BOARDEDIT
void Session::boarddata(int n, std::string& s) {
    const Sub& r = D.subs[n];
    std::string x = r.ar ? arLetter(r.ar) : " ";
    char k = r.keych ? r.keych : ' ';
    char b[200];
    snprintf(b, sizeof b, "%2d %1c %1s  %-40.40s  %-8.8s %-3d %-3d %-3d %-3d %1c", n, k, x.c_str(), r.name.c_str(), r.key.c_str(), r.readSL, r.postSL,
             r.age, r.maxMsgs, r.anony);
    s = b;
}
void Session::showsubs() {
    outchr(12);
    bool abort = false;
    pla("NN K AR Name                                      FN       RSL PSL AGE MSG ANON", abort);
    pla("== - == ----------------------------------------  ======== --- === --- === ----", abort);
    for (int i = 0; i < (int)D.subs.size() && !abort; ++i) {
        std::string s;
        boarddata(i, s);
        pla(s, abort);
    }
}
void Session::modifySub(int n) {
    Sub r = D.subs[n];
    bool done = false;
    do {
        outchr(12);
        pl("A. Name       : " + r.name);
        pl("B. Filename   : " + r.key);
        pl("C. Key        : " + (r.keych ? std::string(1, r.keych) : std::string("None")));
        pl("D. Read SL    : " + S(r.readSL));
        pl("E. Post SL    : " + S(r.postSL));
        const char* an = r.anony == 'N' ? "No." : r.anony == 'Y' ? "Yes." : r.anony == 'D' ? "Dear Abby." : r.anony == 'F' ? "Forced." : r.anony == 'R' ? "Real Name." : "Real screwed up.";
        pl(std::string("F. Anony      : ") + an);
        pl("G. Min. Age   : " + S(r.age));
        pl("H. Max Msgs   : " + S(r.maxMsgs));
        pl("I. AR         : " + (r.ar ? arLetter(r.ar) : std::string("None.")));
        pl("J. Sub Type   : " + S(r.type));
        pl("K. Storage typ: " + S(r.storage));
        pl(std::string("L. Val network: ") + (r.valNet ? "Yes" : "No"));
        pl(std::string("M. Req ANSI   : ") + (r.ansiOnly ? "Yes" : "No"));
        nl();
        prt(2, "Which (A-M,Q) ? ");
        char ch = onek("QABCDEFGHIJKLM");
        std::string s;
        int i;
        switch (ch) {
            case 'Q': done = true; break;
            case 'A':
                nl();
                prt(2, "New Name? ");
                s = inputl(40);
                if (!s.empty()) r.name = s;
                break;
            case 'B':
                nl();
                prt(2, "New Filename? ");
                s = input(8);
                if (!s.empty() && s.find('.') == std::string::npos) r.key = s;
                break;
            case 'C': {
                nl();
                prt(2, "New Key (spc=none) ? ");
                char c2 = onek("@#$%^&()-_=+\\|][{};:'\",<>`~ ");
                r.keych = c2 == ' ' ? 0 : c2;
                break;
            }
            case 'D':
                nl();
                prt(2, "New Read SL? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i >= 0 && i < 256 && !s.empty()) r.readSL = i;
                break;
            case 'E':
                nl();
                prt(2, "New Post SL? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i >= 0 && i < 256 && !s.empty()) r.postSL = i;
                break;
            case 'F':
                nl();
                prt(2, "New Anony (Y,N,D,F,R) ? ");
                r.anony = onek("NYDFR");
                break;
            case 'G':
                nl();
                prt(2, "New Min Age? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i >= 0 && i < 128 && !s.empty()) r.age = i;
                break;
            case 'H':
                nl();
                prt(2, "New Max Msgs? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i > 0 && i < 255 && !s.empty()) r.maxMsgs = i;
                break;
            case 'I': {
                nl();
                prt(2, "New AR (<SPC>=None) ? ");
                char c2 = onek("ABCDEFGHIJKLMNOP ");
                r.ar = c2 == ' ' ? 0 : 1u << (c2 - 'A');
                break;
            }
            case 'J':
                nl();
                prt(2, "New Sub Type? ");
                s = input(5);
                if (!s.empty()) r.type = atoi(s.c_str());
                break;
            case 'K':
                nl();
                prt(2, "New Storage Type (0,1,2) ? ");
                s = input(4);
                i = atoi(s.c_str());
                if (!s.empty() && i >= 0 && i <= 2) r.storage = i;
                break;
            case 'L':
                nl();
                prt(5, "Require sysop validation for network posts? ");
                r.valNet = yn();
                break;
            case 'M':
                nl();
                prt(5, "Require ANSI to read this sub? ");
                r.ansiOnly = yn();
                break;
        }
    } while (!done);
    D.subs[n] = r;
    if (!wfc) changedsl();
}
void Session::insertSub(int n) {
    Sub r;
    r.name = "** NEW SUB **";
    r.key = "NONAME";
    D.subs.insert(D.subs.begin() + n, r);
    for (User& u : D.users)
        if (u.sysopsub != 255 && u.sysopsub >= n) ++u.sysopsub;
    modifySub(n);
}
void Session::deleteSub(int n) {
    D.subs.erase(D.subs.begin() + n);
    for (User& u : D.users) {
        if (u.sysopsub == n) u.sysopsub = 255;
        else if (u.sysopsub > n && u.sysopsub != 255) --u.sysopsub;
    }
    if (!wfc) changedsl();
}
void Session::boardedit() {
    if (!checkpw()) return;
    showsubs();
    bool done = false;
    do {
        nl();
        prt(2, "Subs: D:elete, I:nsert, M:odify, Q:uit, ? : ");
        char ch = onek("QDIM?");
        std::string s;
        int i;
        switch (ch) {
            case '?': showsubs(); break;
            case 'Q': done = true; break;
            case 'M':
                nl();
                prt(2, "Sub number? ");
                s = input(2);
                i = atoi(s.c_str());
                if (!s.empty() && i >= 0 && i < (int)D.subs.size()) modifySub(i);
                break;
            case 'I':
                if (D.subs.size() < 32) {
                    nl();
                    prt(2, "Insert before which sub? ");
                    s = input(2);
                    i = atoi(s.c_str());
                    if (!s.empty() && i >= 0 && i <= (int)D.subs.size()) insertSub(i);
                }
                break;
            case 'D':
                nl();
                prt(2, "Delete which sub? ");
                s = input(2);
                i = atoi(s.c_str());
                if (!s.empty() && i >= 0 && i < (int)D.subs.size()) {
                    nl();
                    prt(5, "Delete " + D.subs[i].name + "? ");
                    if (yn()) deleteSub(i);
                }
                break;
        }
    } while (!done);
    D.saveSubs();
    for (int i = 0; i < (int)D.subs.size(); ++i) D.saveSub(i);
    D.saveUsers();
}

// ================================================================== DIREDIT
void Session::showdirs() {
    outchr(12);
    bool abort = false;
    pla("NN DAR Name                                      FN       DSL AGE FIL PATH", abort);
    pla("== --- ========================================  -------- === --- === ---------", abort);
    for (int i = 0; i < (int)D.dirs.size() && !abort; ++i) {
        const Dir& r = D.dirs[i];
        std::string x = r.dar ? arLetter(r.dar) : " ";
        std::string p = r.path;
        if (p.rfind(D.dir, 0) == 0) p = p.substr(D.dir.size() + 1);
        char b[200];
        snprintf(b, sizeof b, "%2d  %1s  %-40.40s  %-8.8s %-3d %-3d %-3d %-9.9s", i, x.c_str(), r.name.c_str(), r.key.c_str(), r.dsl, r.age, r.maxFiles,
                 p.c_str());
        pla(b, abort);
    }
}
void Session::modifyDir(int n) {
    Dir r = D.dirs[n];
    bool done = false;
    do {
        outchr(12);
        pl("A. Name       : " + r.name);
        pl("B. Filename   : " + r.key);
        pl("C. Path       : '" + r.path + "'");
        pl("D. DSL        : " + S(r.dsl));
        pl("E. Min. Age   : " + S(r.age));
        pl("F. Max Files  : " + S(r.maxFiles));
        pl("G. DAR        : " + (r.dar ? arLetter(r.dar) : std::string("None.")));
        std::string bin;
        for (int b = 15; b >= 0; --b)
            if (!bin.empty() || (r.mask & (1 << b))) bin += (r.mask & (1 << b)) ? '1' : '0';
        pl("H. Mask       : " + (bin.empty() ? std::string("0") : bin));
        pl("I. Dir Type   : " + S(r.type));
        pl(std::string("J. Uploads    : ") + ((r.mask & MASK_NO_UPLOADS) ? "Disallowed" : "Allowed"));
        pl(std::string("K. Arch. only : ") + ((r.mask & MASK_ARCHIVE) ? "Yes" : "No"));
        nl();
        prt(2, "Which (A-J,Q) ? ");
        char ch = onek("QABCDEFGHIJK");
        std::string s;
        int i;
        switch (ch) {
            case 'Q': done = true; break;
            case 'A':
                nl();
                prt(2, "New Name? ");
                s = inputl(40);
                if (!s.empty()) r.name = s;
                break;
            case 'B':
                nl();
                prt(2, "New Filename? ");
                s = input(8);
                if (!s.empty() && s.find('.') == std::string::npos) r.key = s;
                break;
            case 'C':
                nl();
                pl("Enter new path, optionally with drive specifier.");
                pl("No backslash on end.");
                prt(2, "New Path? ");
                s = input(80);
                if (!s.empty()) {
                    std::string p = (s.find(':') != std::string::npos || s[0] == '\\' || s[0] == '/') ? s : D.dir + "/" + s;
                    std::error_code ec;
                    if (!fs::is_directory(fs::u8path(p), ec) && !fs::create_directories(fs::u8path(p), ec)) {
                        pl("Unable to create or change to directory.");
                        pl("Hit any key.");
                        getkey();
                    } else {
                        r.path = p;
                        pl("Path for directory changed.");
                        pl("If there are any files in it, you must");
                        pl("manually move them to the new directory.");
                        pl("Hit any key.");
                        getkey();
                    }
                }
                break;
            case 'D':
                nl();
                prt(2, "New DSL? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i >= 0 && i < 256 && !s.empty()) r.dsl = i;
                break;
            case 'E':
                nl();
                prt(2, "New Min Age? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i >= 0 && i < 128 && !s.empty()) r.age = i;
                break;
            case 'F':
                nl();
                prt(2, "New Max files? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i > 0 && i < 500 && !s.empty()) r.maxFiles = i;
                break;
            case 'G': {
                nl();
                prt(2, "New DAR (<SPC>=None) ? ");
                char c2 = onek("ABCDEFGHIJKLMNOP ");
                r.dar = c2 == ' ' ? 0 : 1u << (c2 - 'A');
                break;
            }
            case 'H':
                nl();
                prt(2, "New Mask? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i >= 0 && i < 32767 && !s.empty()) r.mask = i;
                break;
            case 'I':
                nl();
                prt(2, "New Dir Type? ");
                s = input(4);
                if (!s.empty()) r.type = atoi(s.c_str());
                break;
            case 'J':
                r.mask &= ~MASK_NO_UPLOADS;
                nl();
                prt(5, "Allow uploads to this directory? ");
                if (!ny()) r.mask |= MASK_NO_UPLOADS;
                break;
            case 'K':
                r.mask &= ~MASK_ARCHIVE;
                nl();
                prt(5, "Require uploads to be archived? ");
                if (yn()) r.mask |= MASK_ARCHIVE;
                break;
        }
    } while (!done);
    D.dirs[n] = r;
    if (!wfc) changedsl();
}
void Session::insertDir(int n) {
    Dir r;
    r.name = "** NEW DIR **";
    r.key = "NONAME";
    r.path = D.dir + "/DLOADS";
    r.maxFiles = 50;
    D.dirs.insert(D.dirs.begin() + n, r);
    modifyDir(n);
}
void Session::deleteDir(int n) {
    D.dirs.erase(D.dirs.begin() + n);
    if (!wfc) changedsl();
}
void Session::dlboardedit() {
    if (!checkpw()) return;
    showdirs();
    bool done = false;
    do {
        nl();
        prt(2, "Dirs: D:elete, I:nsert, M:odify, Q:uit, ? : ");
        char ch = onek("QDIM?");
        std::string s;
        int i;
        switch (ch) {
            case '?': showdirs(); break;
            case 'Q': done = true; break;
            case 'M':
                nl();
                prt(2, "Dir number? ");
                s = input(2);
                i = atoi(s.c_str());
                if (!s.empty() && i >= 0 && i < (int)D.dirs.size()) modifyDir(i);
                break;
            case 'I':
                if (D.dirs.size() < 64) {
                    nl();
                    prt(2, "Insert before which dir? ");
                    s = input(2);
                    i = atoi(s.c_str());
                    if (!s.empty() && i >= 0 && i <= (int)D.dirs.size()) insertDir(i);
                }
                break;
            case 'D':
                nl();
                prt(2, "Delete which dir? ");
                s = input(2);
                i = atoi(s.c_str());
                if (!s.empty() && i >= 0 && i < (int)D.dirs.size()) {
                    nl();
                    prt(5, "Delete " + D.dirs[i].name + "? ");
                    if (yn()) deleteDir(i);
                }
                break;
        }
    } while (!done);
    D.saveDirs();
    for (int i = 0; i < (int)D.dirs.size(); ++i) D.saveDir(i);
}

// ================================================================== GFILEEDIT
void Session::showsec() {
    outchr(12);
    bool abort = false;
    pla("NN AR Name                                      FN       SL  AGE MAX", abort);
    pla("-- == ----------------------------------------  ======== --- === ---", abort);
    for (int i = 0; i < (int)D.gsecs.size() && !abort; ++i) {
        const GSection& r = D.gsecs[i];
        char b[200];
        snprintf(b, sizeof b, "%2d %1s  %-40.40s  %-8.8s %-3d %-3d %-3d", i, r.ar ? arLetter(r.ar).c_str() : " ", r.name.c_str(), r.key.c_str(), r.sl,
                 r.age, r.maxFiles);
        pla(b, abort);
    }
}
void Session::modifySec(int n) {
    GSection r = D.gsecs[n];
    bool done = false;
    auto existDir = [&](const std::string& k) {
        std::error_code ec;
        return fs::is_directory(fs::u8path(D.gfiles() + k), ec);
    };
    do {
        outchr(12);
        pl("A. Name       : " + r.name);
        pl("B. Filename   : " + r.key);
        pl("C. SL         : " + S(r.sl));
        pl("D. Min. Age   : " + S(r.age));
        pl("E. Max Files  : " + S(r.maxFiles));
        pl("F. AR         : " + (r.ar ? arLetter(r.ar) : std::string("None.")));
        nl();
        prt(2, "Which (A-F,Q) ? ");
        char ch = onek("QABCDEF");
        std::string s;
        int i;
        switch (ch) {
            case 'Q': done = true; break;
            case 'A':
                nl();
                prt(2, "New Name? ");
                s = inputl(40);
                if (!s.empty()) r.name = s;
                break;
            case 'B':
                nl();
                if (existDir(r.key)) {
                    nl();
                    pl("There is currently a directory for this g-file section.");
                    pl("If you change the filename, the directory will still be there.");
                    nl();
                }
                nl();
                prt(2, "New Filename? ");
                s = input(8);
                if (!s.empty() && s.find('.') == std::string::npos) {
                    r.key = s;
                    if (!existDir(r.key)) {
                        nl();
                        prt(5, "Create directory for this section? ");
                        if (yn()) {
                            std::error_code ec;
                            fs::create_directories(fs::u8path(D.gfiles() + r.key), ec);
                        } else {
                            nl();
                            pl("You will have to create the directory manually, then.");
                            nl();
                        }
                    } else {
                        nl();
                        pl("A directory already exists under this filename.");
                        nl();
                    }
                    pausescr();
                }
                break;
            case 'C':
                nl();
                prt(2, "New SL? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i >= 0 && i < 256 && !s.empty()) r.sl = i;
                break;
            case 'D':
                nl();
                prt(2, "New Min Age? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i >= 0 && i < 128 && !s.empty()) r.age = i;
                break;
            case 'E':
                nl();
                pl("Max 99 files/section.");
                prt(2, "New Max Files? ");
                s = input(3);
                i = atoi(s.c_str());
                if (i >= 0 && i < 99 && !s.empty()) r.maxFiles = i;
                break;
            case 'F': {
                nl();
                prt(2, "New AR (<SPC>=None) ? ");
                char c2 = onek("ABCDEFGHIJKLMNOP ");
                r.ar = c2 == ' ' ? 0 : 1u << (c2 - 'A');
                break;
            }
        }
    } while (!done);
    D.gsecs[n] = r;
}
void Session::gfileedit() {
    if (!checkpw()) return;
    showsec();
    bool done = false;
    do {
        nl();
        prt(2, "G-files: D:elete, I:nsert, M:odify, Q:uit, ? : ");
        char ch = onek("QDIM?");
        std::string s;
        int i;
        switch (ch) {
            case '?': showsec(); break;
            case 'Q': done = true; break;
            case 'M':
                nl();
                prt(2, "Section number? ");
                s = input(2);
                i = atoi(s.c_str());
                if (!s.empty() && i >= 0 && i < (int)D.gsecs.size()) modifySec(i);
                break;
            case 'I':
                if (D.gsecs.size() < 32) {
                    nl();
                    prt(2, "Insert before which section? ");
                    s = input(2);
                    i = atoi(s.c_str());
                    if (!s.empty() && i >= 0 && i <= (int)D.gsecs.size()) {
                        GSection r;
                        r.name = "** NEW SECTION **";
                        r.key = "NONAME";
                        D.gsecs.insert(D.gsecs.begin() + i, r);
                        modifySec(i);
                    }
                }
                break;
            case 'D':
                nl();
                prt(2, "Delete which section? ");
                s = input(2);
                i = atoi(s.c_str());
                if (!s.empty() && i >= 0 && i < (int)D.gsecs.size()) {
                    nl();
                    prt(5, "Delete " + D.gsecs[i].name + "? ");
                    if (yn()) D.gsecs.erase(D.gsecs.begin() + i);
                }
                break;
        }
    } while (!done);
    D.saveGsecs();
}
int Session::fillSec(int sn) {
    const GSection& g = D.gsecs[sn];
    std::vector<GFile> l = D.gfileList(g);
    std::vector<std::string> names;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(fs::u8path(D.gfiles() + g.key), ec)) {
        if (!e.is_regular_file()) continue;
        std::string n = e.path().filename().u8string();
        for (char& c : n) c = (char)toupper((unsigned char)c);
        if (n != "INDEX.DAT") names.push_back(n);
    }
    std::sort(names.begin(), names.end());
    bool ok = true, chd = false;
    for (const std::string& n : names) {
        if ((int)l.size() >= g.maxFiles || !ok) break;
        bool have = false;
        for (const GFile& f : l)
            if (compare(align(n), align(f.name))) have = true;
        if (have) continue;
        prt(2, align(n) + " : ");
        std::string s1 = inputl(60);
        if (!s1.empty()) {
            chd = true;
            size_t i = 0;
            while (i < l.size() && s1 > l[i].desc) ++i;
            l.insert(l.begin() + (long)i, GFile{n, s1, D.now()});
        } else ok = false;
    }
    if (!ok) pl("Aborted.");
    if ((int)l.size() >= g.maxFiles) pl("Section full.");
    if (chd) D.saveGfileList(g, l);
    return !ok;
}

// ================================================================== CHAINEDIT
void Session::showchains() {
    outchr(12);
    bool abort = false;
    pla("NN Description                   Path Name                   SL  ANSI AR DOS S", abort);
    pla("== ----------------------------  =========================== --- ==== -- === -", abort);
    for (int i = 0; i < (int)D.chains.size() && !abort; ++i) {
        const Chain& c = D.chains[i];
        char b[200];
        snprintf(b, sizeof b, "%2d %-28.28s  %-27.27s %-3d    %1c  %1s  %1c  %1c", i, c.desc.c_str(), c.file.c_str(), c.sl, c.ansi ? 'Y' : 'N',
                 c.ar ? arLetter(c.ar).c_str() : " ", c.noDos ? 'N' : 'Y', c.shrink ? 'Y' : 'N');
        pla(b, abort);
    }
}
void Session::modifyChain(int n) {
    Chain c = D.chains[n];
    bool done = false;
    do {
        outchr(12);
        pl("A. Description  : " + c.desc);
        pl("B. Filename     : " + c.file);
        pl("C. SL           : " + S(c.sl));
        pl("D. AR           : " + (c.ar ? arLetter(c.ar) : std::string("None.")));
        pl(c.ansi ? "E. ANSI         : Required" : "E. ANSI         : Optional");
        pl(c.noDos ? "F. DOS Interrupt: Not used" : "F. DOS Interrupt: Used");
        pl(c.no300 ? "G. 300 Baud     : Not allowed" : "G. 300 Baud     : Allowed");
        pl(c.shrink ? "H. Shrink       : Yes" : "H. Shrink       : No");
        nl();
        prt(2, "Which (A-G,Q) ? ");
        char ch = onek("QABCDEFGH");
        std::string s;
        switch (ch) {
            case 'Q': done = true; break;
            case 'A':
                nl();
                prt(2, "New Description? ");
                s = inputl(40);
                if (!s.empty()) c.desc = s;
                break;
            case 'B':
                nl();
                prt(2, "New Filename? ");
                s = input(40);
                if (!s.empty()) c.file = s;
                break;
            case 'C': {
                nl();
                prt(2, "New SL? ");
                s = input(3);
                int i = atoi(s.c_str());
                if (i >= 0 && i < 256 && !s.empty()) c.sl = i;
                break;
            }
            case 'D': {
                nl();
                prt(2, "New AR (<SPC>=None) ? ");
                char c2 = onek("ABCDEFGHIJKLMNOP ");
                c.ar = c2 == ' ' ? 0 : 1u << (c2 - 'A');
                break;
            }
            case 'E':
                nl();
                prt(5, "Require ANSI? ");
                c.ansi = yn();
                break;
            case 'F':
                nl();
                prt(5, "Have BBS intercept DOS calls? ");
                c.noDos = !yn();
                break;
            case 'G':
                nl();
                prt(5, "Allow 300 baud users to run? ");
                c.no300 = !yn();
                break;
            case 'H':
                nl();
                prt(5, "Shrink the BBS to run? ");
                c.shrink = yn();
                break;
        }
    } while (!done);
    D.chains[n] = c;
}
void Session::chainedit() {
    showchains();
    bool done = false;
    do {
        nl();
        prt(2, "Chains: D:elete, I:nsert, M:odify, Q:uit, ? : ");
        char ch = onek("QDIM?");
        std::string s;
        int i;
        switch (ch) {
            case '?': showchains(); break;
            case 'Q': done = true; break;
            case 'M':
                nl();
                prt(2, "Chain number? ");
                s = input(2);
                i = atoi(s.c_str());
                if (!s.empty() && i >= 0 && i < (int)D.chains.size()) modifyChain(i);
                break;
            case 'I':
                if (D.chains.size() < 50) {
                    nl();
                    prt(2, "Insert before which chain? ");
                    s = input(2);
                    i = atoi(s.c_str());
                    if (!s.empty() && i >= 0 && i <= (int)D.chains.size()) {
                        Chain c;
                        c.desc = "** NEW CHAIN **";
                        c.file = "REM";
                        D.chains.insert(D.chains.begin() + i, c);
                        modifyChain(i);
                    }
                }
                break;
            case 'D':
                nl();
                prt(2, "Delete which chain? ");
                s = input(2);
                i = atoi(s.c_str());
                if (!s.empty() && i >= 0 && i < (int)D.chains.size()) {
                    nl();
                    prt(5, "Delete " + D.chains[i].desc + "? ");
                    if (yn()) D.chains.erase(D.chains.begin() + i);
                }
                break;
        }
    } while (!done);
    D.saveChains();
}

// ================================================================== IVOTES
void Session::printQuests() {
    bool abort = false;
    for (int i = 1; i <= 20 && !abort; ++i) {
        std::string s = i < 10 ? " " + S(i) : S(i);
        s += ": ";
        const Vote& v = D.votes[i - 1];
        s += v.answers.empty() ? ">>> NO QUESTION <<<" : v.question;
        pla(s, abort);
    }
    nl();
    if (abort) nl();
}
void Session::setQuestion(int ii) {
    pl("Enter new question, <C/R> for none.");
    outstr(": ");
    std::string s = inputl(75);
    Vote v;
    v.question = s;
    while (v.answers.size() < 19 && !s.empty()) {
        outstr(S((long long)v.answers.size() + 1) + ": ");
        s = inputl(63);
        if (!s.empty()) {
            v.answers.push_back(s);
            v.counts.push_back(0);
        }
    }
    if (v.answers.empty()) v.question.clear();
    D.votes[ii] = v;
    D.saveVotes();
    for (User& u : D.users) u.votes.erase(ii);
    thisuser.votes.erase(ii);
    D.saveUsers();
}
void Session::ivotes() {
    if (D.votes.size() < 20) D.votes.resize(20);
    bool done = false;
    do {
        printQuests();
        nl();
        prt(2, "Which (Q=Quit) ? ");
        std::string s = input(2);
        if (s == "Q") done = true;
        int i = atoi(s.c_str());
        if (i > 0 && i < 21) setQuestion(i - 1);
    } while (!done);
}
void Session::voteprint() {
    std::string o = "Voting results as of " + date() + "\r\n\r\n";
    for (int i = 0; i < 20 && i < (int)D.votes.size(); ++i) {
        const Vote& v = D.votes[i];
        if (v.answers.empty()) continue;
        pl(v.question);
        o += "\r\n" + v.question + "\r\n";
        for (int a = 0; a < (int)v.answers.size(); ++a) {
            o += "     " + v.answers[a] + "\r\n";
            for (int n : namesList()) {
                const User& u = D.users[n - 1];
                auto it = u.votes.find(i);
                if (it != u.votes.end() && it->second == a + 1) o += "          " + u.name + " #" + S(n) + "\r\n";
            }
        }
    }
    D.writeText(D.gfiles() + "VOTING.TXT", o);
}

// ================================================================== UEDIT
void Session::deluser(int un) {
    User u = readUser(un);
    if (u.deleted) return;
    rsm(un);
    u.deleted = true;
    for (size_t i = 0; i < D.mail.size();)
        if (D.mail[i].toNum == un || D.mail[i].fromNum == un) D.mail.erase(D.mail.begin() + (long)i);
        else ++i;
    D.saveMail();
    for (auto& p : u.votes)
        if (p.second && p.first < (int)D.votes.size() && p.second <= (int)D.votes[p.first].counts.size()) --D.votes[p.first].counts[p.second - 1];
    D.saveVotes();
    u.votes.clear();
    writeUser(un, u);
}
void Session::printData(int un, const User& u, bool full) {
    outchr(12);
    if (u.deleted) {
        pl(">>> DELETED <<<");
        nl();
    }
    pl("Name: " + nam(u, un));
    pl("RN  : " + u.realName);
    if (full && !u.callsign.empty()) pl("Call: " + u.callsign);
    pl("PH  : " + u.phone);
    pl("Age : " + S(u.age()) + " " + std::string(1, u.sex ? u.sex : ' '));
    if (full) {
        // the password: on the local screen, and to the caller only if he really is the sysop
        if (lecho) outs("PW  : " + u.pw + "\r\n");
        if (incom && realsl == 255) {
            rbuf += "PW  : " + u.pw + "\r\n";
            flushRemote();
        }
    }
    pl("Comp: " + std::string(kComputers[std::clamp(u.comp, 0, kNumComputers - 1)]));
    if (full) {
        pl("Last: " + u.laston + "   " + u.firston);
        pl("Msgs: P=" + S(u.msgpost) + " E=" + S(u.emailsent) + " F=" + S(u.feedbacksent) + " W=" + S(waiting(un)));
        pl("Log : " + S(u.logons) + "  " + S(u.laston == date() ? u.ontoday : 0) + "  I=" + S(u.illegal));
        pl("UpDn: U=" + S(u.uploaded) + "-" + S(u.uk) + "k   D=" + S(u.downloaded) + "-" + S(u.dk) + "k");
    }
    if (!u.note.empty()) pl("Note: " + u.note);
    if (u.assPts) pl("Ass : " + S(u.assPts));
    nl();
    pl("SL  : " + S(u.sl) + "  DSL=" + S(u.dsl));
    if (u.sysopsub != 255) pl("SySu: " + S(u.sysopsub));
    if (u.exempt) pl("Exem: " + S(u.exempt));
    std::string ar(16, ' '), dar(16, ' '), rst(16, ' ');
    for (int i = 0; i < 16; ++i) {
        if (u.ar & (1u << i)) ar[i] = (char)('A' + i);
        if (u.dar & (1u << i)) dar[i] = (char)('A' + i);
        if (u.restrict & (1u << i)) rst[i] = kRestrictString[i];
    }
    if (u.ar) pl("AR  : " + ar);
    if (u.dar) pl("DAR : " + dar);
    if (u.restrict) pl("Rest: " + rst);
}
bool Session::matchUser(const User& u) {
    // the search pattern: [SL]<n >n [DSL] [AR]x [DAR]x [SEX]M [AGE] [LASTON] [AREACODE], with ( ) ! & |
    bool ok = true, nt = false, less = false, gotfcn = false, an = true;
    int evalit = 0;
    std::string fcn, parm;
    const std::string& sp = searchPattern;
    for (;;) {
        if (spPos >= sp.size()) break;
        char c = sp[spPos];
        bool doneHere = false;
        if (strchr("()|&!<>", c)) {
            ++spPos;
            switch (c) {
                case '(': evalit = 2; break;
                case ')': doneHere = true; break;
                case '|': an = false; break;
                case '&': an = true; break;
                case '!': nt = true; break;
                case '<': less = true; break;
                case '>': less = false; break;
            }
        } else if (c == '[') {
            gotfcn = true;
            ++spPos;
        } else if (c == ']') {
            evalit = 1;
            ++spPos;
        } else if (c != ' ') {
            if (gotfcn) {
                if (parm.size() < 10) parm += c;
            } else if (fcn.size() < 10) fcn += c;
            ++spPos;
        } else ++spPos;
        if (doneHere) break;
        if (evalit) {
            bool tmp = true;
            if (evalit == 1) {
                int tmp1 = atoi(parm.c_str());
                if (fcn == "SL") tmp = less ? tmp1 > u.sl : tmp1 < u.sl;
                else if (fcn == "DSL") tmp = less ? tmp1 > u.dsl : tmp1 < u.dsl;
                else if (fcn == "AR") tmp = !parm.empty() && parm[0] >= 'A' && parm[0] <= 'P' && (u.ar & (1u << (parm[0] - 'A')));
                else if (fcn == "DAR") tmp = !parm.empty() && parm[0] >= 'A' && parm[0] <= 'P' && (u.dar & (1u << (parm[0] - 'A')));
                else if (fcn == "SEX") tmp = !parm.empty() && parm[0] == u.sex;
                else if (fcn == "AGE") tmp = less ? tmp1 > u.age() : tmp1 < u.age();
                else if (fcn == "LASTON") {
                    int d = (int)((D.now() - u.daten) / 24 / 3600);
                    tmp = less ? d < tmp1 : d > tmp1;
                } else if (fcn == "AREACODE") tmp = u.phone.compare(0, parm.size(), parm) == 0;
            } else tmp = matchUser(u);
            if (nt) tmp = !tmp;
            ok = an ? (ok && tmp) : (ok || tmp);
            nt = less = gotfcn = false;
            evalit = 0;
            fcn.clear();
            parm.clear();
            an = true;
        }
    }
    return ok;
}
void Session::changeopt() {
    helpl = 42;
    outchr(12);
    pl("Current search string:");
    pl(searchPattern.empty() ? "-NONE-" : searchPattern);
    nl();
    nl();
    prt(5, "Change it? ");
    if (yn()) {
        pl("Enter new search pattern:");
        prt(2, ":");
        searchPattern = input(75);
    }
    helpl = 0;
}
void Session::uedit(int usern) {
    bool full = !incom;
    int un = usern;
    bool done = false;
    int nu = (int)D.users.size();
    auto match = [&](int n) {
        spPos = 0;
        return matchUser(readUser(n));
    };
    do {
        bool done1 = false, tempFull = false;
        do {
            User u = readUser(un);
            printData(un, u, full || tempFull);
            nl();
            prt(2, "Uedit : ");
            char ch = (realsl == 255 || wfc) ? onek("Q[]{}/,.?UDRNLCPOGMSTEYZAI~:") : onek("Q[]{}/,.?UDRNLCPOGMSTEYZAI");
            std::string s;
            int i;
            switch (ch) {
                case 'Q': done = done1 = true; break;
                case ']':
                    if (++un > nu) un = 1;
                    done1 = true;
                    break;
                case '[':
                    if (--un == 0) un = nu;
                    done1 = true;
                    break;
                case '/': changeopt(); break;
                case '}': {
                    int tempu = un;
                    if (++un > nu) un = 1;
                    while (un != tempu && !match(un))
                        if (++un > nu) un = 1;
                    done1 = true;
                    break;
                }
                case '{': {
                    int tempu = un;
                    if (--un < 1) un = nu;
                    while (un != tempu && !match(un))
                        if (--un < 1) un = nu;
                    done1 = true;
                    break;
                }
                case '.':
                    full = !full;
                    tempFull = full;
                    break;
                case ',': tempFull = !tempFull; break;
                case '?':
                    printmenu(6);
                    getkey();
                    break;
                case 'D':
                    if (!u.deleted && thisuser.sl > u.sl) {
                        prt(5, "Delete? ");
                        if (yn()) deluser(un);
                    }
                    break;
                case 'R':
                    if (u.deleted) {
                        u.deleted = false;
                        writeUser(un, u);
                    }
                    break;
                case 'U':
                    nl();
                    prt(2, "User name/number: ");
                    s = input(30);
                    i = finduser1(s);
                    if (i > 0) {
                        un = i;
                        done1 = true;
                    }
                    break;
                case 'N':
                    nl();
                    prt(2, "New name? ");
                    s = input(30);
                    if (!s.empty() && finduser(s) < 1) {
                        u.name = s;
                        writeUser(un, u);
                    }
                    break;
                case 'L':
                    nl();
                    prt(2, "New real name? ");
                    s = inputl(20);
                    if (!s.empty()) {
                        u.realName = s;
                        writeUser(un, u);
                    }
                    break;
                case 'C':
                    nl();
                    prt(2, "New callsign? ");
                    s = input(6);
                    if (!s.empty()) {
                        u.callsign = s;
                        writeUser(un, u);
                    } else {
                        prt(5, "Delete callsign? ");
                        if (yn()) {
                            u.callsign.clear();
                            writeUser(un, u);
                        }
                    }
                    break;
                case 'P':
                    nl();
                    prt(2, "New phone number? ");
                    s = input(12);
                    if (!s.empty()) {
                        u.phone = s;
                        writeUser(un, u);
                    }
                    break;
                case 'O':
                    nl();
                    prt(2, "New note? ");
                    u.note = inputl(39);
                    writeUser(un, u);
                    break;
                case 'G': {
                    nl();
                    char b[64];
                    snprintf(b, sizeof b, "Current birthdate: %02d/%02d/%02d", u.month, u.day, u.year % 100);
                    pl(b);
                    inputAge(u);
                    writeUser(un, u);
                    break;
                }
                case 'M':
                    nl();
                    pl("Known computer types:");
                    nl();
                    for (int k = 0; k < kNumComputers; ++k) pl(S(k + 1) + ". " + kComputers[k]);
                    nl();
                    prt(2, "Enter new computer type: ");
                    i = atoi(input(2).c_str());
                    if (i > 0 && i <= kNumComputers) {
                        u.comp = i - 1;
                        u.colors[0] = strstr(kComputers[u.comp], "Ami") ? 4 : 7;
                        writeUser(un, u);
                    }
                    break;
                case 'S':
                    if (u.sl == 255 || u.sl >= thisuser.sl) break;
                    nl();
                    prt(2, "New SL? ");
                    s = input(3);
                    i = atoi(s.c_str());
                    if (!wfc && i >= thisuser.sl) i = -1;
                    if (i >= 0 && i < 255 && !s.empty()) {
                        u.sl = i;
                        writeUser(un, u);
                        if (un == usernum) realsl = i;
                    }
                    break;
                case 'T':
                    if (u.dsl == 255 || u.dsl >= thisuser.dsl) break;
                    nl();
                    prt(2, "New DSL? ");
                    s = input(3);
                    i = atoi(s.c_str());
                    if (!wfc && i >= thisuser.dsl) i = -1;
                    if (i >= 0 && i < 255 && !s.empty()) {
                        u.dsl = i;
                        writeUser(un, u);
                    }
                    break;
                case 'E':
                    nl();
                    prt(2, "New Exemption? ");
                    s = input(3);
                    i = atoi(s.c_str());
                    if (i >= 0 && i <= 255 && !s.empty()) {
                        u.exempt = i;
                        writeUser(un, u);
                    }
                    break;
                case 'Y':
                    nl();
                    prt(2, "New sysop sub? ");
                    s = input(3);
                    i = atoi(s.c_str());
                    if (i >= 0 && i <= 255 && !s.empty()) {
                        u.sysopsub = i;
                        writeUser(un, u);
                    }
                    break;
                case 'Z': {
                    nl();
                    pl(std::string("        ") + kRestrictString);
                    char ch1;
                    do {
                        prt(2, "Toggle? ");
                        std::string ks = std::string("\r?") + kRestrictString;
                        ch1 = onek(ks);
                        if (ch1 == ' ') ch1 = 13;
                        if (ch1 == '?') printmenu(10);
                        if (ch1 != 13 && ch1 != '?') {
                            for (int k = 0; k < 16; ++k)
                                if (ch1 == kRestrictString[k] && ch1 != ' ') {
                                    u.restrict ^= 1u << k;
                                    writeUser(un, u);
                                    break;
                                }
                        }
                    } while (ch1 == '?');
                    break;
                }
                case 'A': {
                    nl();
                    prt(2, "Toggle which AR? ");
                    char ch1 = onek("\rABCDEFGHIJKLMNOP");
                    if (ch1 != 13 && (wfc || (thisuser.ar & (1u << (ch1 - 'A'))))) {
                        u.ar ^= 1u << (ch1 - 'A');
                        writeUser(un, u);
                    }
                    break;
                }
                case 'I': {
                    nl();
                    prt(2, "Toggle which DAR? ");
                    char ch1 = onek("\rABCDEFGHIJKLMNOP");
                    if (ch1 != 13 && (wfc || (thisuser.dar & (1u << (ch1 - 'A'))))) {
                        u.dar ^= 1u << (ch1 - 'A');
                        writeUser(un, u);
                    }
                    break;
                }
                case '~':
                    u.assPts = 0;
                    writeUser(un, u);
                    break;
                case ':':
                    u.year = 0;
                    writeUser(un, u);
                    break;
            }
        } while (!done1);
    } while (!done);
    if (!wfc) topscreen();
}
void Session::valuser(int un) {
    User u = readUser(un);
    if (u.deleted) {
        nl();
        pl("No Such User.");
        nl();
        return;
    }
    nl();
    pl("Name: " + nam(u, un));
    pl("RN  : " + u.realName);
    pl("PH  : " + u.phone);
    pl("Age : " + S(u.age()) + " " + std::string(1, u.sex));
    pl(std::string("Comp: ") + kComputers[std::clamp(u.comp, 0, kNumComputers - 1)]);
    if (!u.note.empty()) pl("Note: " + u.note);
    nl();
    pl("SL  : " + S(u.sl));
    if (u.sl != 255 && u.sl < thisuser.sl) {
        outstr("New ? ");
        std::string s = input(3);
        if (!s.empty()) {
            int i = atoi(s.c_str());
            if (!wfc && i >= thisuser.sl) i = -2;
            if (i >= 0 && i < 255) u.sl = i;
            if (i == -1) {
                nl();
                prt(5, "Delete? ");
                if (yn()) {
                    deluser(un);
                    nl();
                    pl("Deleted.");
                    nl();
                } else {
                    nl();
                    pl("NOT deleted.");
                }
                return;
            }
        }
    }
    nl();
    pl("DSL : " + S(u.dsl));
    if (u.dsl != 255 && u.dsl < thisuser.dsl) {
        outstr("New ? ");
        std::string s = input(3);
        if (!s.empty()) {
            int i = atoi(s.c_str());
            if (!wfc && i >= thisuser.dsl) i = -1;
            if (i >= 0 && i < 255) u.dsl = i;
        }
    }
    std::string s(16, ' '), s1(16, ' '), s2(16, ' '), ar1 = "\r", dar1 = "\r";
    for (int i = 0; i < 16; ++i) {
        if (u.ar & (1u << i)) s[i] = (char)('A' + i);
        if (thisuser.ar & (1u << i)) ar1 += (char)('A' + i);
        if (u.dar & (1u << i)) s1[i] = (char)('A' + i);
        if (thisuser.dar & (1u << i)) dar1 += (char)('A' + i);
        if (u.restrict & (1u << i)) s2[i] = kRestrictString[i];
    }
    nl();
    if (ar1.size() > 1) {
        char ch1;
        do {
            pl("AR  : " + s);
            prt(2, "Togl? ");
            ch1 = onek(ar1);
            if (ch1 != 13) {
                int b = ch1 - 'A';
                s[b] = s[b] == ' ' ? ch1 : ' ';
                u.ar ^= 1u << b;
            }
        } while (ch1 != 13);
    }
    nl();
    if (dar1.size() > 1) {
        char ch1;
        do {
            pl("DAR : " + s1);
            prt(2, "Togl? ");
            ch1 = onek(dar1);
            if (ch1 != 13) {
                int b = ch1 - 'A';
                s1[b] = s1[b] == ' ' ? ch1 : ' ';
                u.dar ^= 1u << b;
            }
        } while (ch1 != 13);
    }
    nl();
    std::string ks = std::string("\r?") + kRestrictString;
    char ch1;
    do {
        pl(std::string("      ") + kRestrictString);
        pl("Rstr: " + s2);
        prt(2, "Togl? ");
        ch1 = onek(ks);
        if (ch1 != 13 && ch1 != 32 && ch1 != '?') {
            for (int k = 0; k < 16; ++k)
                if (ch1 == kRestrictString[k]) {
                    u.restrict ^= 1u << k;
                    s2[k] = s2[k] == ' ' ? kRestrictString[k] : ' ';
                    break;
                }
            ch1 = 0;
        }
        if (ch1 == '?') {
            ch1 = 0;
            printmenu(10);
        }
    } while (ch1 == 0);
    writeUser(un, u);
    nl();
}

// ================================================================== STATUS, ZLOG, CHUSER
void Session::prstatus() {
    outchr(12);
    pl("New User Pass   : " + D.cfg.newUserPassword);
    pl(D.cfg.closed ? "Board is        : Closed" : "Board is        : Open");
    pl("Number Users    : " + S(D.activeUsers()));
    pl("Number Calls    : " + S(D.st.callernum));
    pl("Last Date       : " + D.st.date1);
    pl("Time            : " + times());
    pl("Active Today    : " + S(D.st.activeToday));
    pl("Calls Today     : " + S(D.st.callsToday));
    pl("M Posted Today  : " + S(D.st.msgsToday));
    pl("E Sent Today    : " + S(D.st.emailToday));
    pl("F Sent Today    : " + S(D.st.fbToday));
    pl("Uploads Today   : " + S(D.st.ulToday));
    pl("Feedback Waiting: " + S(fwaiting()));
    std::error_code ec;
    auto sp = fs::space(fs::u8path(D.dir), ec);
    if (!ec) {
        std::string root = fs::u8path(D.dir).root_name().u8string();
        if (root.empty()) root = "C:";
        pl(root.substr(0, 1) + ": Free Space   : " + S((long long)(sp.available / 1024)) + "k");
    }
    pl(sysop2() ? "Sysop           : Available" : "Sysop           : NOT Available");
}
void Session::zlog() {
    bool abort = false;
    pla("  Date     Calls  Active   Posts   Email   Fback    U/L    %Act   T/user", abort);
    pla("--------   -----  ------   -----   -----   -----    ---    ----   ------", abort);
    int n = 0;
    for (const std::string& l : D.zlog()) {
        if (abort || n >= 97 || l.empty()) break;
        std::vector<std::string> f;
        size_t i = 0;
        for (;;) {
            size_t e = l.find('|', i);
            f.push_back(l.substr(i, e == std::string::npos ? std::string::npos : e - i));
            if (e == std::string::npos) break;
            i = e + 1;
        }
        if (f.size() < 7) continue;
        int calls = atoi(f[1].c_str()), active = atoi(f[2].c_str());
        char b[160];
        snprintf(b, sizeof b, "%s    %4d    %4d     %3d     %3d     %3d    %3d     %3d      %3d", f[0].c_str(), calls, active, atoi(f[3].c_str()),
                 atoi(f[4].c_str()), atoi(f[5].c_str()), atoi(f[6].c_str()), 10 * active / 144, calls ? active / calls : 0);
        pla(b, abort);
        ++n;
    }
}
void Session::chuser() {
    if (!checkpw()) return;
    if (!so()) return;
    prt(2, "User to change to? ");
    std::string s = input(30);
    int i = finduser1(s);
    if (i > 0) {
        thisuser.sl = realsl;
        User me = thisuser;
        bool on = useron;
        useron = false;
        writeUser(usernum, me);
        useron = on;
        thisuser = readUser(i);
        usernum = i;
        realsl = thisuser.sl;
        thisuser.sl = 255;
        topscreen();
        sysoplog("#*#*#* Changed to " + nam(thisuser, usernum));
    } else pl("Unknown user.");
}
void Session::printPendingList() {
    // this board isn't a WWIVnet node: nothing is pending
}
void Session::printNetListing() {
    bool abort = false;
    nl();
    pla("  Num  Phone         Name                                     Hop  Next", abort);
    pla("-----  ============  ---------------------------------------- === -----", abort);
}

// ================================================================== TEDIT
void Session::tedit(const std::string& fn0) {
    std::string fn = (fn0.find(':') != std::string::npos || (!fn0.empty() && (fn0[0] == '/' || fn0[0] == '\\'))) ? fn0 : D.gfiles() + fn0;
    std::vector<std::string> L;
    bool found = D.exists(fn);
    if (!found) {
        nl();
        pl("File not found.");
        nl();
    } else L = splitLines(D.readText(fn));
    std::string rollover;
    thisuser.screenchars -= 5;
    pl(S(found ? (long long)L.size() : -1) + " lines read in.");
    nl();
    int curline = L.empty() ? 0 : 1;   // 0: [TOP]; L.size()+1: [END]
    auto printl = [&](int n) {
        bool abort = false;
        std::string s;
        if (n < 1) s = "     [TOP]";
        else if (n > (int)L.size()) s = "     [END]";
        else {
            char b[16];
            snprintf(b, sizeof b, "%3d: ", n);
            s = b + L[n - 1];
        }
        pla(s, abort);
        if (abort) nl();
        return abort;
    };
    printl(curline);
    bool done = false, save = false;
    do {
        outstr(":");
        std::string s = input(10);
        if (!s.empty() && s[0] >= '0' && s[0] <= '9') {
            int i = atoi(s.c_str()) - curline;
            if (i == 0) s = "~";
            else if (i > 0) s = "+" + S(i);
            else s = S(i);
        }
        if (s.empty()) s = "+";
        switch (s[0]) {
            case '?': printmenu(11); break;
            case 'Q':
                done = true;
                save = false;
                break;
            case 'S':
                done = save = true;
                break;
            case 'L':
                for (int i = std::max(curline, 1); i <= (int)L.size(); ++i)
                    if (printl(i)) break;
                break;
            case 'T':
                curline = L.empty() ? 0 : 1;
                printl(curline);
                break;
            case 'B':
                curline = (int)L.size() + 1;
                printl(curline);
                break;
            case '-': {
                int i = atoi(s.c_str() + 1);
                if (i == 0) i = 1;
                curline = std::max(0, curline - i);
                printl(curline);
                break;
            }
            case '+': {
                int i = atoi(s.c_str() + 1);
                if (i == 0) i = 1;
                curline = std::min((int)L.size() + 1, curline + i);
                printl(curline);
                break;
            }
            case 'D': {
                int i = atoi(s.c_str() + 1);
                if (i == 0) i = 1;
                for (int k = 0; k < i && curline >= 1 && curline <= (int)L.size(); ++k) L.erase(L.begin() + curline - 1);
                printl(curline);
                break;
            }
            case 'P': printl(curline); break;
            case 'C':
                nl();
                prt(5, "Clear workspace? ");
                if (yn()) {
                    L.clear();
                    curline = 0;
                    pl("File cleared.");
                }
                break;
            case 'I': {
                nl();
                pl("Enter '.' on its own line to exit insert mode.");
                for (;;) {
                    char b[16];
                    snprintf(b, sizeof b, "%3d: ", curline < 1 ? 1 : curline);
                    outstr(b);
                    std::string s1;
                    inli(s1, rollover, 150, true);
                    if (s1 == ".") break;
                    int at = curline < 1 ? 0 : curline - 1;
                    if (at > (int)L.size()) at = (int)L.size();
                    L.insert(L.begin() + at, s1);
                    curline = at + 2;
                }
                break;
            }
        }
    } while (!done);
    thisuser.screenchars += 5;
    if (save) {
        nl();
        pl("Saving...");
        std::string o;
        for (const std::string& l : L) o += l + "\r\n";
        D.writeText(fn, o + "\x1a");
    }
}

// ================================================================== INIT (the WFC's C)
void Session::initConfig() {
    Config& c = D.cfg;
    bool done = false;
    auto ask = [&](const std::string& p, int len, bool lc = true) {
        nl();
        prt(2, p);
        return lc ? inputl(len) : input(len);
    };
    auto num = [&](const std::string& p, int& v, int lo, int hi) {
        std::string s = ask(p, 6, false);
        if (!s.empty()) {
            int i = atoi(s.c_str());
            if (i >= lo && i <= hi) v = i;
        }
    };
    auto bitsText = [](unsigned v, const char* letters) {
        std::string s(16, ' ');
        for (int i = 0; i < 16; ++i)
            if (v & (1u << i)) s[i] = letters[i];
        return s;
    };
    do {
        outchr(12);
        pl(std::string("                       ") + kVersion + " INITIALIZATION");
        nl();
        pl(" 1. System name       : " + c.systemName);
        pl(" 2. Sysop name        : " + c.sysopName);
        pl(" 3. System password   : " + c.sysPassword);
        pl(" 4. New user password : " + (c.newUserPassword.empty() ? std::string("(none)") : c.newUserPassword));
        pl(" 5. New user SL / DSL : " + S(c.newUserSL) + " / " + S(c.newUserDSL));
        pl(" 6. Max users         : " + S(c.maxUsers) + "     Max mail waiting: " + S(c.maxWaiting));
        pl(std::string(" 7. Board is          : ") + (c.closed ? "Closed to new users" : "Open"));
        pl(std::string(" 8. Phone numbers     : ") + (c.freePhone ? "Any format (no PH: at logon)" : "###-###-#### (PH: at logon)"));
        pl(std::string(" 9. Real names        : ") + (c.noAlias ? "Required" : "Aliases allowed"));
        pl(std::string(" A. Two-way chat      : ") + (c.twoWay ? "Yes" : "No") + "     Two-colour chat: " + (c.twoColor ? "Yes" : "No"));
        pl(std::string(" B. Transfer section  : ") + (c.noXfer ? "Closed" : "Open"));
        std::string ans = c.answer == 1   ? "Telnet, port " + S(c.telnetPort)
                          : c.answer == 2 ? "Modem on " + c.comPort + " at " + S(c.baud)
                                          : std::string("No");
        pl(" C. Answer calls      : " + ans);
        pl(" D. Modem commands    : init '" + c.modemInit + "'  answer '" + c.answerCmd + "'");
        pl(" E. Security level data");
        pl(" F. Auto-validation data (Alt-F keys)");
        char sh[64];
        snprintf(sh, sizeof sh, "%02d:%02d - %02d:%02d", c.sysopLow / 60, c.sysopLow % 60, c.sysopHigh / 60, c.sysopHigh % 60);
        pl(std::string(" G. Sysop hours       : ") + (c.sysopLow == c.sysopHigh ? std::string("Any time") : std::string(sh)));
        char rr[64];
        snprintf(rr, sizeof rr, "%.3f   post/call: %.3f", c.reqRatio, c.postCallRatio);
        pl(std::string(" H. Ratios (U/D)      : ") + rr);
        pl(" Q. Quit (saves the configuration)");
        nl();
        prt(2, "Which? ");
        char ch = onek("Q123456789ABCDEFGH");
        std::string s;
        switch (ch) {
            case 'Q': done = true; break;
            case '1':
                s = ask("System name? ", 50);
                if (!s.empty()) c.systemName = s;
                break;
            case '2':
                s = ask("Sysop name? ", 50);
                if (!s.empty()) c.sysopName = s;
                break;
            case '3':
                s = ask("New system password? ", 20, false);
                if (!s.empty()) c.sysPassword = s;
                break;
            case '4':
                s = ask("New user password (<C/R>=none)? ", 20, false);
                c.newUserPassword = s;
                break;
            case '5':
                num("New user SL? ", c.newUserSL, 0, 254);
                num("New user DSL? ", c.newUserDSL, 0, 254);
                break;
            case '6':
                num("Max users? ", c.maxUsers, 1, 32000);
                num("Max mail waiting? ", c.maxWaiting, 1, 255);
                break;
            case '7': c.closed = !c.closed; break;
            case '8': c.freePhone = !c.freePhone; break;
            case '9': c.noAlias = !c.noAlias; break;
            case 'A':
                nl();
                prt(5, "Two-way chat (split screen, ANSI callers)? ");
                c.twoWay = yn();
                prt(5, "Two-colour chat? ");
                c.twoColor = yn();
                break;
            case 'B': c.noXfer = !c.noXfer; break;
            case 'C': {
                nl();
                prt(2, "Answer calls: N)o, T)elnet, M)odem : ");
                char a = onek("NTM");
                c.answer = a == 'T' ? 1 : a == 'M' ? 2 : 0;
                if (c.answer == 1) num("Telnet port? ", c.telnetPort, 1, 65535);
                if (c.answer == 2) {
                    s = ask("COM port (COM1)? ", 8, false);
                    if (!s.empty()) c.comPort = s;
                    num("Baud rate? ", c.baud, 300, 115200);
                }
                break;
            }
            case 'D':
                nl();
                pl("| is Enter, ~ is a half-second pause.");
                s = ask("Modem init? ", 60, false);
                if (!s.empty()) c.modemInit = s;
                s = ask("Answer command? ", 30, false);
                if (!s.empty()) c.answerCmd = s;
                break;
            case 'E': {
                int sl = 10;
                for (;;) {
                    nl();
                    s = ask("Security level (0-255, Q=quit)? ", 3, false);
                    if (s.empty() || s == "Q") break;
                    sl = std::clamp(atoi(s.c_str()), 0, 255);
                    SlRec& r = c.sl[sl];
                    bool d2 = false;
                    do {
                        outchr(12);
                        pl("Security level " + S(sl));
                        nl();
                        pl("A. Time per day   : " + S(r.perDay));
                        pl("B. Time per logon : " + S(r.perLogon));
                        pl("C. Messages read  : " + S(r.msgsRead));
                        pl("D. Emails per day : " + S(r.emails));
                        pl("E. Posts per day  : " + S(r.posts));
                        static const char* ab[6] = {"Post anony", "Email anony", "Read anony posts", "Read anony email", "Limited co-sysop", "Co-sysop"};
                        for (int i = 0; i < 6; ++i) pl(std::string(1, (char)('F' + i)) + ". " + ab[i] + std::string(17 - strlen(ab[i]), ' ') + ": " + ((r.ability & (1u << i)) ? "Yes" : "No"));
                        pl("Q. Done with this level");
                        nl();
                        prt(2, "Which? ");
                        char e = onek("QABCDEFGHIJK");
                        switch (e) {
                            case 'Q': d2 = true; break;
                            case 'A': num("Time per day? ", r.perDay, 0, 1440); break;
                            case 'B': num("Time per logon? ", r.perLogon, 0, 1440); break;
                            case 'C': num("Messages read? ", r.msgsRead, 0, 32000); break;
                            case 'D': num("Emails per day? ", r.emails, 0, 255); break;
                            case 'E': num("Posts per day? ", r.posts, 0, 255); break;
                            default: r.ability ^= 1u << (e - 'F'); break;
                        }
                    } while (!d2);
                }
                break;
            }
            case 'F': {
                for (;;) {
                    nl();
                    s = ask("Which Alt-F key (1-10, Q=quit)? ", 2, false);
                    if (s.empty() || s == "Q") break;
                    int k = atoi(s.c_str());
                    if (k < 1 || k > 10) continue;
                    AutoVal& v = c.autoval[k - 1];
                    nl();
                    pl("Alt-F" + S(k) + ":  SL " + S(v.sl) + "  DSL " + S(v.dsl) + "  AR " + bitsText(v.ar, "ABCDEFGHIJKLMNOP") + "  DAR " +
                       bitsText(v.dar, "ABCDEFGHIJKLMNOP"));
                    pl("        Restrictions " + bitsText(v.restrict, kRestrictString));
                    num("SL? ", v.sl, 0, 255);
                    num("DSL? ", v.dsl, 0, 255);
                    auto letters = [&](const std::string& p, unsigned& bits, const char* set) {
                        std::string t = ask(p, 16, false);
                        if (t.empty()) return;
                        bits = 0;
                        if (t == " ") return;
                        for (char ch2 : t)
                            for (int i = 0; i < 16; ++i)
                                if (set[i] == ch2 && ch2 != ' ') bits |= 1u << i;
                    };
                    letters("AR letters (<C/R>=same, space=none)? ", v.ar, "ABCDEFGHIJKLMNOP");
                    letters("DAR letters (<C/R>=same, space=none)? ", v.dar, "ABCDEFGHIJKLMNOP");
                    letters("Restrictions LCMA*PEVKNU (<C/R>=same, space=none)? ", v.restrict, kRestrictString);
                }
                break;
            }
            case 'G': {
                s = ask("Sysop available from (hh:mm, <C/R>=any time)? ", 5, false);
                if (s.empty()) c.sysopLow = c.sysopHigh = 0;
                else {
                    c.sysopLow = atoi(s.c_str()) * 60 + (s.find(':') != std::string::npos ? atoi(s.c_str() + s.find(':') + 1) : 0);
                    s = ask("Until (hh:mm)? ", 5, false);
                    c.sysopHigh = atoi(s.c_str()) * 60 + (s.find(':') != std::string::npos ? atoi(s.c_str() + s.find(':') + 1) : 0);
                }
                break;
            }
            case 'H': {
                s = ask("Required up/download ratio (0=none)? ", 6, false);
                if (!s.empty()) c.reqRatio = atof(s.c_str());
                s = ask("Required post/call ratio (0=none)? ", 6, false);
                if (!s.empty()) c.postCallRatio = atof(s.c_str());
                break;
            }
        }
    } while (!done);
    D.saveConfig();
    H.lineChanged();
}

}  // namespace wwiv
