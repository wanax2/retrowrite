// wwivxfer.cpp - WWIV 4.12's transfer section: the (1)-(Miscellaneous) : prompt (dlmainmenu),
// listing, N-scan, search and find, download and upload with the protocol prompt (2 XMODEM,
// 3 XMODEM-CRC, 4 YMODEM, 5 batch, 6 Zmodem as an external protocol), the batch queue, archive
// listings, extracting to the temporary directory and the temporary archive (ZIP, through miniz,
// standing in for PKZIP), and the sysop's //MOVE //REN //SORT //UPLOAD //UPLOADALL. From XFER.C,
// XFEROVL.C, XFERTMP.C, BATCH.C, SR.C, SRSEND.C and SRRCV.C.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include "wwivsess.h"
#include "xfer.h"
#include "third_party/miniz.h"

namespace fs = std::filesystem;

namespace wwiv {

namespace {
std::string S(long long v) { return std::to_string(v); }
std::string upper(std::string s) {
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
const int INDENTION = 24, MAX_LINES = 10;
long long freeK(const std::string& path) {
    std::error_code ec;
    auto sp = fs::space(fs::u8path(path), ec);
    if (ec) return 99999;
    return (long long)(sp.available / 1024);
}
struct ZipEntry {
    std::string name;
    uint64_t size = 0, csize = 0;
    uint32_t crc = 0;
    long long time = 0;
    int method = 0;
};
bool zipList(const std::string& path, std::vector<ZipEntry>& out) {
    mz_zip_archive z;
    memset(&z, 0, sizeof z);
    FILE* f = xferOpen(path, "rb");
    if (!f) return false;
    fclose(f);
    std::string data;
    {
        FILE* g = xferOpen(path, "rb");
        char b[65536];
        size_t n;
        while ((n = fread(b, 1, sizeof b, g)) > 0) data.append(b, n);
        fclose(g);
    }
    if (!mz_zip_reader_init_mem(&z, data.data(), data.size(), 0)) return false;
    int n = (int)mz_zip_reader_get_num_files(&z);
    for (int i = 0; i < n; ++i) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&z, i, &st) || st.m_is_directory) continue;
        ZipEntry e;
        e.name = st.m_filename;
        e.size = st.m_uncomp_size;
        e.csize = st.m_comp_size;
        e.crc = st.m_crc32;
        e.time = (long long)st.m_time;
        e.method = st.m_method;
        out.push_back(e);
    }
    mz_zip_reader_end(&z);
    return true;
}
}  // namespace

// ================================================================== names
bool Session::okfn(const std::string& s) {
    for (unsigned char ch : s)
        if (ch == ' ' || ch == '/' || ch == '\\' || ch == ':' || ch == '>' || ch == '<' || ch == '|' || ch == '+' || ch == ',' || ch == ';' || ch > 126)
            return false;
    return true;
}
std::string Session::align(std::string s) {
    bool bad = !s.empty() && s[0] == '.';
    for (char c : s)
        if (c == '\\' || c == '/' || c == ':' || c == '<' || c == '>' || c == '|') bad = true;
    if (bad) return "        .   ";
    std::string f, e;
    size_t dot = s.find('.');
    if (dot == std::string::npos) f = s;
    else {
        f = s.substr(0, dot);
        e = s.substr(dot + 1, 3);
    }
    f.resize(8, ' ');
    if (f.size() > 8) f.resize(8);
    bool i1 = false, i2 = false;
    for (int i = 0; i < 8; ++i) {
        if (f[i] == '*') i1 = true;
        if (f[i] == ' ') i2 = true;
        if (i2) f[i] = ' ';
        if (i1) f[i] = '?';
    }
    e.resize(3, ' ');
    i1 = false;
    for (int i = 0; i < 3; ++i) {
        if (e[i] == '*') i1 = true;
        if (i1) e[i] = '?';
    }
    return upper(f + "." + e);
}
bool Session::compare(const std::string& a, const std::string& b) {
    for (int i = 0; i < 12; ++i) {
        char x = i < (int)a.size() ? a[i] : ' ', y = i < (int)b.size() ? b[i] : ' ';
        if (x != y && x != '?' && y != '?') return false;
    }
    return true;
}
std::string Session::stripfn(const std::string& fn) {
    size_t i = fn.find_last_of("\\:/");
    std::string s = i == std::string::npos ? fn : fn.substr(i + 1);
    std::string o;
    for (char c : s)
        if (c != ' ') o += (char)tolower((unsigned char)c);
    return o;
}
bool Session::ratioOk() {
    bool ok = true;
    char s[160];
    if (!(thisuser.exempt & EX_RATIO) && D.cfg.reqRatio > 0.0001 && ratio() < D.cfg.reqRatio) {
        ok = false;
        nl();
        nl();
        snprintf(s, sizeof s, "Your up/download ratio is %-5.3f.  You need a ratio of %-5.3f to download.", ratio(), D.cfg.reqRatio);
        pl(s);
        nl();
    }
    if (!(thisuser.exempt & EX_POST) && D.cfg.postCallRatio > 0.0001 && postRatio() < D.cfg.postCallRatio) {
        ok = false;
        nl();
        nl();
        snprintf(s, sizeof s, "Your post/call ratio is %-5.3f.  You need a ratio of %-5.3f to download.", postRatio(), D.cfg.postCallRatio);
        pl(s);
        nl();
    }
    return ok;
}
int Session::recno(int dn, const std::string& s, int from) {
    // the next file (1-based, after from) whose name matches the aligned mask s; -1 if none
    const auto& f = D.dirs[dn].files;
    for (int i = from + 1; i <= (int)f.size(); ++i)
        if (compare(s, align(f[i - 1].name))) return i;
    return -1;
}

// ================================================================== listing
void Session::printExtended(const std::string& ss, bool& abort, int numlist, bool indent) {
    bool next = false;
    int numl = 0;
    size_t cpos = 0;
    unsigned char ch = 10;
    while (cpos < ss.size() && !abort && numl < numlist) {
        if (ch == 10 && indent) {
            std::string s = okansi() ? "\x1b[" + S(INDENTION) + "C" : std::string(INDENTION, ' ');
            osan(s, abort, next);
            if ((thisuser.sysstatus & SS_FUNKY) && !abort) ansic(5);
        }
        ch = (unsigned char)ss[cpos++];
        outchr(ch);
        checka(abort, next);
        if (ch == 10) ++numl;
        else if (ch != 13 && wherex() >= 78) {
            osan("\r\n", abort, next);
            ch = 10;
        }
    }
    if (wherex()) nl();
}
void Session::printinfo(int dn, const FileRec& u, bool& abort) {
    bool next = false;
    bool fc = (thisuser.sysstatus & SS_FUNKY) != 0;
    std::string a = align(u.name);
    if (fc) ansic(1);
    osan(a.substr(0, 8), abort, next);
    if (fc) ansic(2);
    osan(a.substr(8, 4), abort, next);
    if (fc) ansic(0);
    osan(": ", abort, next);
    std::string s1 = S((long long)((u.size + 1023) / 1024)) + "k";
    if (!D.exists(D.dirs[dn].path + "/" + u.name)) s1 = "N/A";
    std::string s(s1.size() < 5 ? 5 - s1.size() : 0, ' ');
    s += s1;
    if (fc) ansic(3);
    osan(s, abort, next);
    if (fc) ansic(0);
    osan(" :", abort, next);
    if (fc) ansic(5);
    pla(u.desc, abort);
    if (!abort && thisuser.numExtended && !u.ext.empty()) printExtended(u.ext, abort, thisuser.numExtended, true);
    if (!abort) ++numListed;
}
void Session::printtitle(int ud, bool& abort) {
    pla("", abort);
    pla("", abort);
    const Dir& d = D.dirs[udir[ud].subnum];
    std::string s = d.name + " - #" + udir[ud].keys + ", " + S((long long)d.files.size()) + " files.";
    if (thisuser.sysstatus & SS_FUNKY) ansic(2);
    pla(s, abort);
    if (thisuser.sysstatus & SS_FUNKY) ansic(2);
    pla(std::string(s.size(), '='), abort);
    pla("", abort);
}
std::string Session::fileMask() {
    nl();
    helpl = 9;
    prt(2, "File mask: ");
    std::string s = input(12);
    if (s.empty()) s = "*.*";
    if (s.find('.') == std::string::npos) s += ".*";
    s = align(s);
    nl();
    return s;
}
void Session::listfiles() {
    std::string s = fileMask();
    bool abort = false;
    numListed = 0;
    int dn = dirOf(curdir);
    printtitle(curdir, abort);
    const auto files = D.dirs[dn].files;
    for (size_t i = 0; i < files.size() && !abort; ++i)
        if (compare(s, align(files[i].name))) printinfo(dn, files[i], abort);
    if (!abort) {
        nl();
        nl();
        pl("Files listed: " + S(numListed));
        nl();
    }
}
void Session::nscandir(int ud, bool& abort, bool title) {
    int od = curdir;
    curdir = ud;
    int dn = dirOf(ud);
    bool dt = title;
    const auto files = D.dirs[dn].files;
    for (size_t i = 0; i < files.size() && !abort; ++i)
        if (files[i].daten >= nscandate) {
            if (dt) {
                printtitle(ud, abort);
                dt = false;
            }
            printinfo(dn, files[i], abort);
        }
    curdir = od;
}
void Session::nscanall() {
    bool abort = false;
    numListed = 0;
    for (int i = 0; i < (int)udir.size() && !abort; ++i) {
        const std::string& k = D.dirs[udir[i].subnum].key;
        if (!(thisuser.nonscan.count(k) && thisuser.nonscan[k])) nscandir(i, abort, true);
    }
    if (numListed && !abort) {
        nl();
        nl();
        pl("Files listed: " + S(numListed));
        nl();
    }
}
void Session::searchall() {
    bool abort = false;
    int ocd = curdir;
    nl();
    nl();
    pl("Search all directories.");
    std::string s = fileMask();
    numListed = 0;
    for (int i = 0; i < (int)udir.size() && !abort; ++i) {
        curdir = i;
        int dn = udir[i].subnum;
        bool pty = true;
        const auto files = D.dirs[dn].files;
        for (size_t k = 0; k < files.size() && !abort; ++k)
            if (compare(s, align(files[k].name))) {
                if (pty) {
                    printtitle(i, abort);
                    pty = false;
                }
                printinfo(dn, files[k], abort);
            }
    }
    curdir = ocd;
    if (numListed && !abort) {
        nl();
        nl();
        pl("Files listed: " + S(numListed));
        nl();
    }
}
void Session::finddescription() {
    nl();
    nl();
    pl("Find description -");
    nl();
    pl("Enter string to search for in file description:");
    outstr(":");
    std::string s1 = input(58);
    if (s1.empty()) return;
    int ocd = curdir;
    bool abort = false;
    numListed = 0;
    for (int i = 0; i < (int)udir.size() && !abort; ++i) {
        curdir = i;
        int dn = udir[i].subnum;
        bool pty = true;
        const auto files = D.dirs[dn].files;
        for (size_t k = 0; k < files.size() && !abort; ++k)
            if (upper(files[k].desc).find(s1) != std::string::npos) {
                if (pty) {
                    printtitle(i, abort);
                    pty = false;
                }
                printinfo(dn, files[k], abort);
            }
    }
    curdir = ocd;
    if (numListed && !abort) {
        nl();
        nl();
        pl("Files listed: " + S(numListed));
        nl();
    }
}
bool Session::printfileinfo(const FileRec& u, int dn) {
    double ms = modemSpeed > 0 ? modemSpeed : 2400;
    double d = (double)((u.size + 127) / 128) * 1620.0 / ms;
    pl("Filename   : " + stripfn(u.name));
    pl("Description: " + u.desc);
    pl("File size  : " + S((long long)((u.size + 1023) / 1024)) + "k");
    pl("Apprx. time: " + ctim(d));
    pl("Uploaded on: " + u.date);
    pl("Uploaded by: " + u.by);
    pl("Times D/L'd: " + S(u.dls));
    nl();
    bool abort = false;
    if (!u.ext.empty()) {
        pl("Extended Description: ");
        printExtended(u.ext, abort, 255, false);
    }
    if (!D.exists(D.dirs[dn].path + "/" + u.name)) {
        nl();
        pl("->FILE NOT THERE<-");
        nl();
    }
    return nsl() >= d;
}

// ================================================================== extended descriptions
void Session::modifyExtendedDescription(std::string& ext) {
    bool again;
    do {
        nl();
        prt(5, ext.empty() ? "Enter an extended description? " : "Enter a new extended description? ");
        if (!yn()) return;
        ext.clear();
        nl();
        pl("Enter up to " + S(MAX_LINES) + " lines, " + S(78 - INDENTION) + " chars each.");
        nl();
        std::string ro;
        int sc = thisuser.screenchars;
        if (thisuser.screenchars > 76 - INDENTION) thisuser.screenchars = 76 - INDENTION;
        int i = 1;
        std::string s1;
        do {
            prt(2, S(i) + ": ");
            inli(s1, ro, 90, true);
            if (!s1.empty() && s1.back() == 1) s1.pop_back();
            if (!s1.empty()) ext += s1 + "\r\n";
        } while (i++ < 10 && !s1.empty());
        thisuser.screenchars = sc;
        prt(5, "Is this what you want? ");
        again = !yn();
        if (again) ext.clear();
    } while (again);
}

// ================================================================== upload, download
void Session::upload(int dn) {
    Dir& d = D.dirs[dn];
    if ((int)d.files.size() >= d.maxFiles) {
        nl();
        nl();
        pl("This directory is currently full.");
        nl();
        return;
    }
    if (d.mask & MASK_NO_UPLOADS) {
        nl();
        nl();
        pl("Uploads are not allowed to this directory.");
        nl();
        return;
    }
    nl();
    fs::create_directories(fs::u8path(d.path));
    long long l = freeK(d.path);
    pl("Upload - " + S(l) + "k free.");
    nl();
    if (l < 100) {
        pl("Not enough disk space to upload here.");
        nl();
        return;
    }
    prt(2, "Filename: ");
    std::string s = input(12);
    if (!okfn(s)) s.clear();
    s = align(s);
    if (s.find('?') != std::string::npos) return;
    if (d.mask & MASK_ARCHIVE) {
        if (s.substr(9) != "ZIP") {
            nl();
            pl("Sorry, all uploads to this dir must");
            pl("be archived.  Supported types are:");
            pl("ZIP");
            nl();
            return;
        }
    }
    FileRec u;
    u.name = upper(stripfn(s));
    u.owner = usernum;
    u.by = nam(thisuser, usernum);
    u.date = date();
    nl();
    bool ok = true, xfer = true;
    if (s != "        .   ") prt(5, "Upload '" + s + "' to " + d.name + "? ");
    else ok = false;
    if (ok && yn()) {
        std::string s1 = d.path + "/" + u.name;
        if (D.exists(s1)) {
            if (dcs()) {
                xfer = false;
                nl();
                nl();
                pl("File already exists.");
                prt(5, "Add to database anyway? ");
                if (!yn()) ok = false;
            } else {
                nl();
                nl();
                pl("That file is already here.");
                nl();
                ok = false;
            }
        } else if (!incom) {
            nl();
            pl("File isn't already there.");
            pl("Can't upload locally.");
            nl();
            ok = false;
        }
        if ((d.mask & MASK_PD) && ok) {
            nl();
            prt(5, "Is this program PD/Shareware? ");
            if (!yn()) {
                nl();
                pl("This directory is for Public Domain/");
                pl("Shareware programs ONLY.  Please do not");
                pl("upload other programs.  If you have");
                pl("trouble with this policy, please contact");
                pl("the sysop.");
                nl();
                sysoplog("*** ");
                sysoplog("*** Wanted to upload '" + u.name + "'");
                sysoplog("*** ASS-PTS: 5");
                thisuser.assPts += 5;
                ok = false;
            } else u.mask = MASK_PD;
        }
        if (ok) {
            nl();
            pl("Please enter a one line description.");
            outstr(": ");
            u.desc = inputl(58);
            nl();
            modifyExtendedDescription(u.ext);
            nl();
            if (xfer) {
                double ti = timer();
                bool got = false;
                receiveFile(s1, got);
                ok = got;
                ti = timer() - ti;
                if (ti < 0) ti += 86400.0;
                thisuser.extratime += ti;
            }
            if (ok) {
                uint64_t sz = 0;
                if (!xferExists(s1, &sz)) {
                    nl();
                    nl();
                    pl("DOS error - File not found.");
                    nl();
                } else {
                    u.size = sz;
                    ++thisuser.uploaded;
                    thisuser.uk += (long long)((sz + 1023) / 1024);
                    u.daten = D.now();
                    d.files.insert(d.files.begin(), u);
                    D.saveDir(dn);
                    ++D.st.ulToday;
                    D.saveStatus();
                    sysoplog("+" + u.name + " uploaded on " + d.name);
                    nl();
                    nl();
                    pl("File uploaded.");
                    nl();
                    char r[32];
                    snprintf(r, sizeof r, "%-6.3f", ratio());
                    pl(std::string("Your ratio is now: ") + r);
                    nl();
                    nl();
                    if (useron) topscreen();
                }
            } else {
                nl();
                nl();
                pl("File transmission aborted.");
                nl();
            }
        }
    }
}
int Session::tryToDownload(const std::string& s, int dn, bool title) {
    int i = recno(dn, s);
    if (i <= 0) return 0;
    bool abort = false;
    while (i > 0 && !abort) {
        if (!ratioOk()) return -1;
        tleft(true);
        checkHang();
        FileRec u = D.dirs[dn].files[i - 1];
        nl();
        if (title) pl("Directory  : " + D.dirs[dn].name);
        if (printfileinfo(u, dn)) {
            std::string s1 = D.dirs[dn].path + "/" + u.name;
            bool sent = false;
            sendFile(s1, sent, abort, u.name, dn, (long long)u.size);
            if (sent) {
                ++thisuser.downloaded;
                thisuser.dk += (long long)((u.size + 1023) / 1024);
                for (FileRec& f : D.dirs[dn].files)
                    if (f.name == u.name) ++f.dls;
                D.saveDir(dn);
                sysoplog("Downloaded '" + u.name + "'");
                nl();
                nl();
                char r[64];
                snprintf(r, sizeof r, "Your ratio is now: %-6.3f", ratio());
                pl(r);
                ssm(u.owner, nam(thisuser, usernum) + " downloaded '" + u.name + "' on " + date());
                if (useron) topscreen();
            }
        } else {
            nl();
            nl();
            pl("Not enough time left to D/L.");
            nl();
        }
        if (!abort) i = recno(dn, s, i);
    }
    return abort ? -1 : 1;
}
void Session::download() {
    nl();
    pl("Download -");
    nl();
    prt(2, "Filename: ");
    std::string s = input(12);
    if (s.empty()) return;
    if (s.find('.') == std::string::npos) s += ".*";
    s = align(s);
    if (!tryToDownload(s, dirOf(curdir), false)) {
        nl();
        pl("Searching all directories.");
        nl();
        for (int dn = 0; dn < (int)udir.size(); ++dn)
            if (tryToDownload(s, udir[dn].subnum, true) < 0) break;
    }
}
void Session::setldate() {
    nl();
    nl();
    std::time_t t = (std::time_t)nscandate;
    std::tm tm = *std::localtime(&t);
    char s[80];
    nl();
    snprintf(s, sizeof s, "Current limiting date = %02d/%02d/%02d", tm.tm_mon + 1, tm.tm_mday, tm.tm_year % 100);
    pl(s);
    nl();
    pl("Enter new limiting date in the format:");
    pl(" MM/DD/YY");
    outstr(":");
    std::string in = input(8);
    if (in.size() == 8) {
        int m = atoi(in.c_str()), dd = atoi(in.c_str() + 3), y = atoi(in.c_str() + 6) + 1900;
        if (y < 1980) y += 100;
        if (m > 0 && m <= 12 && dd > 0 && dd < 32) {
            std::tm n = {};
            n.tm_year = y - 1900;
            n.tm_mon = m - 1;
            n.tm_mday = dd;
            n.tm_isdst = -1;
            snprintf(s, sizeof s, "Current limiting date = %02d/%02d/%02d", m, dd, y % 100);
            nl();
            pl(s);
            nl();
            nscandate = (long long)std::mktime(&n);
        }
    }
}

// ================================================================== archives
bool Session::listArcOut(const std::string& fn, const std::string& dir) {
    std::string path = dir + "/" + fn;
    std::vector<ZipEntry> z;
    bool isZip = upper(fn).size() > 4 && upper(fn).substr(upper(fn).size() - 4) == ".ZIP";
    if (okfn(fn) && D.exists(path) && isZip && zipList(path, z)) {
        nl();
        nl();
        pl("Archive listing for " + fn + ":");
        nl();
        bool abort = false;
        pla(" Length  Method   Size  Ratio   Date    Time    CRC-32  Name", abort);
        pla(" ------  ------  -----  -----   ----    ----    ------  ----", abort);
        uint64_t tl = 0, tc = 0;
        for (const ZipEntry& e : z) {
            if (abort) break;
            std::time_t t = (std::time_t)e.time;
            std::tm tm = *std::localtime(&t);
            int ratio = e.size ? (int)(100 - (e.csize * 100 / e.size)) : 0;
            char b[160];
            snprintf(b, sizeof b, "%7llu  %-6s %6llu  %3d%%  %02d-%02d-%02d  %02d:%02d  %08x  %s", (unsigned long long)e.size,
                     e.method == 8 ? "DeflatN" : e.method == 0 ? "Stored" : "Other", (unsigned long long)e.csize, ratio, tm.tm_mon + 1, tm.tm_mday,
                     tm.tm_year % 100, tm.tm_hour, tm.tm_min, e.crc, e.name.c_str());
            pla(b, abort);
            tl += e.size;
            tc += e.csize;
        }
        if (!abort) {
            pla(" ------         ------  -----                           ----", abort);
            char b[120];
            snprintf(b, sizeof b, "%7llu         %6llu  %3d%%                           %4d", (unsigned long long)tl, (unsigned long long)tc,
                     tl ? (int)(100 - tc * 100 / tl) : 0, (int)z.size());
            pla(b, abort);
        }
        nl();
        return abort;
    }
    nl();
    outs("Unknown archive: ");
    pl(fn);
    nl();
    return false;
}
void Session::arcL() {
    nl();
    prt(2, "File for listing: ");
    std::string s = input(12);
    if (s.find('.') == std::string::npos) s += ".*";
    if (!okfn(s)) s.clear();
    s = align(s);
    int dn = dirOf(curdir);
    bool abort = false, next = false;
    int i = recno(dn, s);
    while (i > 0 && !abort) {
        if (listArcOut(D.dirs[dn].files[i - 1].name, D.dirs[dn].path)) abort = true;
        checka(abort, next);
        i = recno(dn, s, i);
    }
}
void Session::downloadTempArc() {
    if (!ratioOk()) return;
    std::string s1 = D.temp() + "TEMP.ZIP";
    uint64_t numbytes = 0;
    if (!xferExists(s1, &numbytes) || numbytes == 0) {
        nl();
        nl();
        pl("There is no temporary archive file.");
        nl();
        return;
    }
    double ms = modemSpeed > 0 ? modemSpeed : 2400;
    double d = (double)((numbytes + 127) / 128) * 1620.0 / ms;
    if (d <= nsl()) {
        pl("Approx. time: " + ctim(d));
        bool sent = false, abort = false;
        sendFile(s1, sent, abort, "TEMP.ZIP", -1, (long long)numbytes);
        if (sent) {
            ++thisuser.downloaded;
            thisuser.dk += (long long)((numbytes + 1023) / 1024);
            sysoplog("Downloaded " + S((long long)((numbytes + 1023) / 1024)) + "k of temporary file");
            nl();
            nl();
            char r[32];
            snprintf(r, sizeof r, "%-6.3f", ratio());
            pl(std::string("Your ratio is now: ") + r);
            if (useron) topscreen();
        }
    } else {
        nl();
        nl();
        pl("Not enough time left to D/L.");
        nl();
    }
}
void Session::addTempArc() {
    nl();
    pl("Enter filename to add to temporary");
    pl("archive file.  May contain wildcards.");
    prt(2, ": ");
    std::string s = input(12);
    if (!okfn(s) || s.empty()) return;
    if (s.find('.') == std::string::npos) s += ".*";
    std::string mask = align(s);
    // the archive as it is, plus the files that match
    std::string zpath = D.temp() + "TEMP.ZIP";
    std::vector<std::pair<std::string, std::string>> entries;
    {
        std::string data = D.readText(zpath);
        mz_zip_archive z;
        memset(&z, 0, sizeof z);
        if (!data.empty() && mz_zip_reader_init_mem(&z, data.data(), data.size(), 0)) {
            int n = (int)mz_zip_reader_get_num_files(&z);
            for (int i = 0; i < n; ++i) {
                mz_zip_archive_file_stat st;
                if (!mz_zip_reader_file_stat(&z, i, &st) || st.m_is_directory) continue;
                size_t sz = 0;
                void* p = mz_zip_reader_extract_to_heap(&z, i, &sz, 0);
                if (p) {
                    entries.push_back({st.m_filename, std::string((const char*)p, sz)});
                    mz_free(p);
                }
            }
            mz_zip_reader_end(&z);
        }
    }
    int added = 0;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(fs::u8path(D.temp()), ec)) {
        if (!e.is_regular_file()) continue;
        std::string n = upper(e.path().filename().u8string());
        if (n == "TEMP.ZIP" || !compare(mask, align(n))) continue;
        std::string data = D.readText(D.temp() + n);
        bool replaced = false;
        for (auto& x : entries)
            if (upper(x.first) == n) {
                x.second = data;
                replaced = true;
            }
        if (!replaced) entries.push_back({n, data});
        ++added;
    }
    if (!added) {
        pl("Sorry, can't add to temp archive.");
        return;
    }
    mz_zip_archive w;
    memset(&w, 0, sizeof w);
    if (!mz_zip_writer_init_heap(&w, 0, 65536)) return;
    for (auto& e : entries) mz_zip_writer_add_mem(&w, e.first.c_str(), e.second.data(), e.second.size(), MZ_DEFAULT_COMPRESSION);
    void* buf = nullptr;
    size_t sz = 0;
    if (mz_zip_writer_finalize_heap_archive(&w, &buf, &sz)) D.writeText(zpath, std::string((const char*)buf, sz));
    mz_zip_writer_end(&w);
    sysoplog("Added '" + stripfn(s) + "' to temporary archive");
    // what PKZIP printed
    for (auto& e : entries) pl("  Adding: " + e.first);
}
void Session::delTemp() {
    nl();
    prt(2, "Filename to delete: ");
    std::string s1 = input(12);
    if (!okfn(s1) || s1.empty()) return;
    if (s1.find('.') == std::string::npos) s1 += ".*";
    std::string mask = align(s1);
    nl();
    std::error_code ec;
    std::vector<fs::path> gone;
    for (auto& e : fs::directory_iterator(fs::u8path(D.temp()), ec))
        if (e.is_regular_file() && compare(mask, align(upper(e.path().filename().u8string())))) gone.push_back(e.path());
    for (auto& p : gone) {
        pl("Deleting " + upper(p.filename().u8string()));
        fs::remove(p, ec);
    }
}
void Session::listTempDir() {
    nl();
    pl("Files in temporary directory:");
    nl();
    bool any = false;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(fs::u8path(D.temp()), ec)) {
        if (!e.is_regular_file()) continue;
        char b[80];
        snprintf(b, sizeof b, "%12s  %-8lld", align(upper(e.path().filename().u8string())).c_str(), (long long)e.file_size(ec));
        pl(b);
        any = true;
    }
    if (!any) pl("None.");
    nl();
    pl("Free space: " + S(freeK(D.temp())) + "k.");
    nl();
}
void Session::tempExtract() {
    int dn = dirOf(curdir);
    nl();
    pl("Extract to temporary directory:");
    nl();
    prt(2, "Filename: ");
    std::string s = input(12);
    if (!okfn(s) || s.empty()) return;
    if (s.find('.') == std::string::npos) s += ".*";
    s = align(s);
    int i = recno(dn, s);
    bool ok = true;
    while (i > 0 && ok) {
        FileRec u = D.dirs[dn].files[i - 1];
        std::string s2 = D.dirs[dn].path + "/" + u.name;
        bool isZip = upper(u.name).size() > 4 && upper(u.name).substr(upper(u.name).size() - 4) == ".ZIP";
        if (isZip && D.exists(s2)) {
            nl();
            nl();
            bool abort = false;
            printinfo(dn, u, abort);
            nl();
            bool ok1;
            do {
                prt(2, "Extract what (?=list,Q=abort) ? ");
                std::string s1 = input(12);
                ok1 = !s1.empty() && okfn(s1);
                if (s1 == "?") {
                    listArcOut(u.name, D.dirs[dn].path);
                    s1.clear();
                }
                if (s1 == "Q") {
                    ok = false;
                    s1.clear();
                }
                if (!s1.empty()) {
                    if (s1.find('.') == std::string::npos) s1 += ".*";
                    std::string mask = align(s1);
                    std::string data = D.readText(s2);
                    mz_zip_archive z;
                    memset(&z, 0, sizeof z);
                    int got = 0;
                    if (mz_zip_reader_init_mem(&z, data.data(), data.size(), 0)) {
                        int n = (int)mz_zip_reader_get_num_files(&z);
                        for (int k = 0; k < n; ++k) {
                            mz_zip_archive_file_stat st;
                            if (!mz_zip_reader_file_stat(&z, k, &st) || st.m_is_directory) continue;
                            std::string en = upper(stripfn(st.m_filename));
                            if (!compare(mask, align(en))) continue;
                            size_t sz = 0;
                            void* p = mz_zip_reader_extract_to_heap(&z, k, &sz, 0);
                            if (p) {
                                D.writeText(D.temp() + en, std::string((const char*)p, sz));
                                mz_free(p);
                                pl(" Exploding: " + en);
                                ++got;
                            }
                        }
                        mz_zip_reader_end(&z);
                    }
                    if (got) sysoplog("Extracted out " + s1 + " from " + u.name);
                }
            } while (ok && ok1);
        } else {
            nl();
            pl("That file currently isn't there.");
            nl();
        }
        if (ok) i = recno(dn, s, i);
    }
}
void Session::listTempText() {
    nl();
    prt(2, "List what file(s) ? ");
    std::string s = input(12);
    if (!okfn(s) || s.empty()) return;
    if (s.find('.') == std::string::npos) s += ".*";
    std::string mask = align(s);
    nl();
    std::error_code ec;
    for (auto& e : fs::directory_iterator(fs::u8path(D.temp()), ec)) {
        if (!e.is_regular_file()) continue;
        std::string n = upper(e.path().filename().u8string());
        if (!compare(mask, align(n))) continue;
        nl();
        pl("Listing " + n);
        nl();
        double percent = 0;
        bool sent = asciiSend(D.temp() + n, percent);
        if (sent) sysoplog("Temp text D/L '" + n + "'");
        else {
            char b[120];
            snprintf(b, sizeof b, "Temp Tried text D/L '%s' %3.2f%%", n.c_str(), percent * 100.0);
            sysoplog(b);
            break;
        }
    }
}
void Session::temporaryStuff() {
    bool done = false;
    do {
        nl();
        prt(2, "Archive: Q,D,R,A,V,L,T: ");
        char ch = onek("Q?DRAVLT");
        switch (ch) {
            case 'Q': done = true; break;
            case 'D': downloadTempArc(); break;
            case 'V':
                listArcOut("TEMP.ZIP", D.temp().substr(0, D.temp().size() - 1));
                nl();
                break;
            case 'A': addTempArc(); break;
            case 'R': delTemp(); break;
            case 'L': listTempDir(); break;
            case 'T': listTempText(); break;
            case '?': printmenu(14); break;
        }
    } while (!done);
}

// ================================================================== your stats, N-scan, options
void Session::yourinfodl() {
    nl();
    nl();
    pl("Uploads  : " + S(thisuser.uk) + "k in " + S(thisuser.uploaded) + " files");
    pl("Downloads: " + S(thisuser.dk) + "k in " + S(thisuser.downloaded) + " files");
    char r[32];
    snprintf(r, sizeof r, "%-6.3f", ratio());
    pl(std::string("Ratio    : ") + r);
    pl("Your DSL : " + S(thisuser.dsl));
    nl();
}
void Session::lConfigNscan() {
    bool abort = false;
    nl();
    pl("Dirs to n-scan marked with '*'");
    nl();
    for (int i = 0; i < (int)udir.size() && !abort; ++i) {
        const Dir& d = D.dirs[udir[i].subnum];
        std::string s = thisuser.nonscan.count(d.key) && thisuser.nonscan[d.key] ? "  " : "* ";
        pla(s + udir[i].keys + ". " + d.name, abort);
    }
    nl();
    nl();
}
void Session::configNscan() {
    lConfigNscan();
    bool done = false;
    do {
        nl();
        pl("Enter directory identifier, ? to list, or Q to Quit");
        prt(2, "Config: ");
        std::string s = mmkey(1);
        if (!s.empty())
            for (int i = 0; i < (int)udir.size(); ++i)
                if (udir[i].keys == s) {
                    std::string k = D.dirs[udir[i].subnum].key;
                    thisuser.nonscan[k] = !(thisuser.nonscan.count(k) && thisuser.nonscan[k]);
                }
        if (s == "Q") done = true;
        if (s == "?") lConfigNscan();
    } while (!done);
}
void Session::xferDefaults() {
    bool done = false;
    do {
        outchr(12);
        pl("1. Set N-Scan Directories.");
        pl("2. Set Default Protocol.");
        pl(std::string("3. N-Scan Transfer after Message Base (") + ((thisuser.sysstatus & SS_NSCAN_FILES) ? "Yes" : "No") + ").");
        pl("4. Number of lines of extended description to print (" + S(thisuser.numExtended) + " line" + (thisuser.numExtended == 1 ? "" : "s") +
           ").");
        pl("Q. Quit.");
        nl();
        prt(2, "Which? ");
        helpl = 32;
        char ch = onek("Q1234");
        switch (ch) {
            case 'Q': done = true; break;
            case '1':
                helpl = 24;
                configNscan();
                break;
            case '2': {
                nl();
                nl();
                pl("Enter your default protocol, 0 for none.");
                nl();
                helpl = 40;
                int i = getProtocol(1);
                if (i >= 0) thisuser.defprot = i;
                break;
            }
            case '3':
                nl();
                nl();
                pl("Do you want to perform a newscan of all selected transfer");
                outstr("directories after an N-scan of the message base? ");
                thisuser.sysstatus &= ~SS_NSCAN_FILES;
                if (yn()) thisuser.sysstatus |= SS_NSCAN_FILES;
                break;
            case '4': {
                nl();
                nl();
                pl("How many lines of an extended description");
                pl("do you want to see when listing files (0-10)");
                pl("(Currently set to " + S(thisuser.numExtended) + " lines)");
                prt(5, "? ");
                helpl = 41;
                std::string s = input(3);
                if (!s.empty()) {
                    int i = atoi(s.c_str());
                    if (i >= 0 && i <= 10) thisuser.numExtended = i;
                }
                break;
            }
        }
    } while (!done);
}
void Session::removefile() {
    int dn = dirOf(curdir);
    nl();
    pl("Enter filename to remove.");
    outstr(":");
    mpl(12);
    std::string s = input(12);
    if (s.empty()) return;
    if (s.find('.') == std::string::npos) s += ".*";
    s = align(s);
    int i = recno(dn, s);
    bool abort = false;
    while (i > 0 && !abort) {
        FileRec u = D.dirs[dn].files[i - 1];
        if (dcs() || u.owner == usernum) {
            nl();
            printfileinfo(u, dn);
            prt(2, "Remove (Y/N/Q) : ");
            char ch = onek("QNY");
            if (ch == 'Q') abort = true;
            if (ch == 'Y') {
                bool rdlp = true, rm;
                if (dcs()) {
                    prt(5, "Delete file too? ");
                    rm = yn();
                    if (rm) {
                        prt(5, "Remove DL points? ");
                        rdlp = yn();
                    }
                } else rm = true;
                if (rm) {
                    std::error_code ec;
                    fs::remove(fs::u8path(D.dirs[dn].path + "/" + u.name), ec);
                    if (rdlp && u.owner > 0) {
                        User uu = readUser(u.owner);
                        if (!uu.deleted) {
                            --uu.uploaded;
                            uu.uk -= (long long)((u.size + 1023) / 1024);
                            writeUser(u.owner, uu);
                        }
                    }
                }
                sysoplog("-" + u.name + " Removed off of " + D.dirs[dn].name);
                D.dirs[dn].files.erase(D.dirs[dn].files.begin() + i - 1);
                D.saveDir(dn);
                --i;
            }
        }
        i = recno(dn, s, i);
    }
}
void Session::moveFile() {
    nl();
    nl();
    prt(2, "Filename to move: ");
    std::string sx = input(12);
    if (sx.find('.') == std::string::npos) sx += ".*";
    sx = align(sx);
    int dn = dirOf(curdir);
    int i = recno(dn, sx);
    if (i < 0) {
        nl();
        pl("File not found.");
        return;
    }
    bool done = false;
    while (i > 0 && !done) {
        int cp = i;
        FileRec u = D.dirs[dn].files[i - 1];
        nl();
        printfileinfo(u, dn);
        nl();
        prt(5, "Move this (Y/N/Q)? ");
        char ch = onek("QNY");
        if (ch == 'Q') done = true;
        bool ok = false;
        int d1 = -1;
        if (ch == 'Y') {
            std::string ss;
            do {
                nl();
                nl();
                prt(2, "To which directory? ");
                ss = mmkey(1);
                if (!ss.empty() && ss[0] == '?') dirlist();
            } while (!ss.empty() && ss[0] == '?');
            for (int k = 0; k < (int)udir.size(); ++k)
                if (udir[k].keys == ss) d1 = udir[k].subnum;
            if (d1 != -1) {
                ok = true;
                if (recno(d1, align(u.name)) > 0) {
                    ok = false;
                    nl();
                    pl("Filename already in use in that directory.");
                }
                if ((int)D.dirs[d1].files.size() >= D.dirs[d1].maxFiles) {
                    ok = false;
                    nl();
                    pl("Too many files in that directory.");
                }
                if (freeK(D.dirs[d1].path) < (long long)(u.size / 1024) + 3) {
                    ok = false;
                    nl();
                    pl("Not enough disk space to move it.");
                }
            }
        }
        if (ok) {
            --cp;
            D.dirs[dn].files.erase(D.dirs[dn].files.begin() + i - 1);
            D.dirs[d1].files.insert(D.dirs[d1].files.begin(), u);
            D.saveDir(dn);
            D.saveDir(d1);
            std::string s1 = D.dirs[dn].path + "/" + u.name, s2 = D.dirs[d1].path + "/" + u.name;
            if (s1 != s2 && D.exists(s1)) {
                std::error_code ec;
                fs::create_directories(fs::u8path(D.dirs[d1].path), ec);
                fs::rename(fs::u8path(s1), fs::u8path(s2), ec);
                if (ec) {
                    fs::copy_file(fs::u8path(s1), fs::u8path(s2), ec);
                    fs::remove(fs::u8path(s1), ec);
                }
            }
            nl();
            pl("File moved.");
        }
        i = recno(dn, sx, cp);
    }
}
void Session::sortdir(int dn, int type) {
    auto& f = D.dirs[dn].files;
    std::stable_sort(f.begin(), f.end(), [&](const FileRec& x, const FileRec& y) {
        switch (type) {
            case 0: return align(x.name) < align(y.name);
            case 1: return x.daten < y.daten;
            default: return x.daten > y.daten;
        }
    });
    D.saveDir(dn);
}
void Session::sortAll(int type) {
    for (int i = 0; i < (int)udir.size() && !localWaiting(); ++i) {
        nl();
        ansic(1);
        pl("Sorting " + D.dirs[udir[i].subnum].name + ".");
        sortdir(udir[i].subnum, type);
    }
}
void Session::renameFile() {
    nl();
    nl();
    prt(2, "File to rename: ");
    std::string s = input(12);
    if (s.empty()) return;
    if (s.find('.') == std::string::npos) s += ".*";
    s = align(s);
    int dn = dirOf(curdir);
    nl();
    std::string s3 = s;
    int i = recno(dn, s);
    while (i > 0) {
        int cp = i;
        FileRec u = D.dirs[dn].files[i - 1];
        nl();
        printfileinfo(u, dn);
        nl();
        prt(5, "Change info for this file (Y/N/Q)? ");
        char ch = onek("QNY");
        if (ch == 'Q') break;
        if (ch == 'N') {
            i = recno(dn, s3, cp);
            continue;
        }
        nl();
        prt(2, "New filename? ");
        std::string ns = input(12);
        if (!okfn(ns)) ns.clear();
        if (!ns.empty()) {
            std::string a = align(ns);
            if (a != "        .   ") {
                std::string nn = upper(stripfn(a));
                std::string s1 = D.dirs[dn].path + "/" + nn;
                if (D.exists(s1)) pl("Filename already in use; not changed.");
                else {
                    std::error_code ec;
                    fs::rename(fs::u8path(D.dirs[dn].path + "/" + u.name), fs::u8path(s1), ec);
                    if (D.exists(s1)) u.name = nn;
                    else pl("Bad filename.");
                }
            }
        }
        nl();
        pl("New description:");
        prt(2, ": ");
        std::string d = inputl(58);
        if (!d.empty()) u.desc = d;
        nl();
        nl();
        prt(5, "Modify extended description? ");
        if (yn()) {
            nl();
            if (!u.ext.empty()) {
                prt(5, "Delete it? ");
                if (yn()) u.ext.clear();
                else modifyExtendedDescription(u.ext);
            } else modifyExtendedDescription(u.ext);
        }
        D.dirs[dn].files[i - 1] = u;
        D.saveDir(dn);
        i = recno(dn, s3, cp);
    }
}
bool Session::uploadFile(const std::string& fn, int dn) {
    Dir& d = D.dirs[dn];
    FileRec u;
    u.name = upper(fn);
    u.owner = usernum;
    uint64_t sz = 0;
    xferExists(d.path + "/" + u.name, &sz);
    u.size = sz;
    u.by = nam(thisuser, usernum);
    u.date = date();
    std::string s1 = S((long long)((u.size + 1023) / 1024)) + "k";
    std::string s = align(u.name) + ": " + std::string(s1.size() < 5 ? 5 - s1.size() : 0, ' ') + s1 + " :";
    outstr(s);
    u.desc = inputl(58);
    if (u.desc.empty()) return false;
    ++thisuser.uploaded;
    thisuser.uk += (long long)((sz + 1023) / 1024);
    u.daten = D.now();
    d.files.insert(d.files.begin(), u);
    D.saveDir(dn);
    ++D.st.ulToday;
    D.saveStatus();
    sysoplog("+" + u.name + " uploaded on " + d.name);
    return true;
}
bool Session::uploadall(int dn) {
    int ocd = curdir;
    nl();
    nl();
    bool ok = true, i1 = false;
    std::vector<std::string> names;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(fs::u8path(D.dirs[dn].path), ec))
        if (e.is_regular_file()) names.push_back(upper(e.path().filename().u8string()));
    std::sort(names.begin(), names.end());
    for (const std::string& n : names) {
        if ((int)D.dirs[dn].files.size() >= D.dirs[dn].maxFiles || !ok || i1) break;
        int i = recno(dn, align(n));
        if (i == -1) {
            if (!uploadFile(n, dn)) ok = false;
        } else printinfo(dn, D.dirs[dn].files[i - 1], i1);
    }
    curdir = ocd;
    if (!ok) pl("Aborted.");
    if ((int)D.dirs[dn].files.size() >= D.dirs[dn].maxFiles) pl("directory full.");
    return i1;
}

// ================================================================== the batch queue
void Session::listbatch() {
    bool abort = false;
    nl();
    pl("Files - " + S((long long)batch.size()) + "  Time - " + ctim(batchtime));
    nl();
    for (size_t i = 0; i < batch.size() && !abort; ++i)
        pla(S((long long)i + 1) + ". (" + (batch[i].sending ? "D" : "U") + ") " + align(batch[i].filename) + "   " + ctim(batch[i].time), abort);
}
void Session::delbatch(int i) {
    if (i < 0 || i >= (int)batch.size()) return;
    batchtime -= batch[i].time;
    if (batch[i].sending) --numbatchdl;
    batch.erase(batch.begin() + i);
}
void Session::downloaded(const std::string& fn) {
    for (int i1 = 0; i1 < (int)batch.size(); ++i1) {
        if (batch[i1].filename == fn && batch[i1].sending) {
            int dn = batch[i1].dir;
            int i = recno(dn, align(fn));
            if (i > 0) {
                FileRec& u = D.dirs[dn].files[i - 1];
                ++thisuser.downloaded;
                thisuser.dk += (long long)((u.size + 1023) / 1024);
                ++u.dls;
                D.saveDir(dn);
                sysoplog("Downloaded '" + u.name + "'");
                ssm(u.owner, nam(thisuser, usernum) + " downloaded '" + u.name + "' on " + date());
            }
            delbatch(i1);
            return;
        }
    }
    sysoplog("!!! Couldn't find '" + fn + "' in DL batch queue.");
}
void Session::ymbatchdl(bool had) {
    if (!incom) return;
    std::string s = "YMBATCH, " + S(numbatchdl) + " files, time=" + ctim(batchtime);
    if (had) s += ", HAD";
    sysoplog(s);
    std::vector<std::string> files, names;
    double t = 0;
    for (const BatchRec& b : batch)
        if (b.sending) {
            if (nsl() < t + b.time) break;
            files.push_back(D.dirs[b.dir].path + "/" + b.filename);
            names.push_back(b.filename);
            t += b.time;
        }
    outs(S(numbatchdl) + " files left, Time left = " + ctim(batchtime) + "\r\n");
    std::vector<std::string> rx;
    double pct = 0;
    runTransfer(XP_YMODEM, true, files, "", "", rx, &pct);
    // the files the protocol finished
    int done = (int)std::min<size_t>(names.size(), (size_t)lastFilesDone);
    for (int i = 0; i < done; ++i) downloaded(names[i]);
}
void Session::zbatchdl(bool had) {
    std::string dl = "DSZBATCH, " + S(numbatchdl) + " files, time=" + ctim(batchtime);
    if (had) dl += ", HAD";
    sysoplog(dl);
    std::vector<std::string> files, names;
    double at = 0;
    long long addk = 0;
    for (const BatchRec& b : batch) {
        if (!b.sending) continue;
        bool ok = nsl() >= b.time + at;
        long long thisk = (b.len + 1023) / 1024;
        if (D.cfg.reqRatio > 0.0001 && !(thisuser.exempt & EX_RATIO)) {
            double r = (thisuser.dk + addk + thisk) == 0 ? 99.999 : (double)thisuser.uk / (double)(thisuser.dk + addk + thisk);
            if (r < D.cfg.reqRatio) ok = false;
        }
        if (ok) {
            files.push_back(D.dirs[b.dir].path + "/" + b.filename);
            names.push_back(b.filename);
            at += b.time;
            addk += thisk;
        }
    }
    clrscrb();
    outs(dl + "\r\n");
    if (incom) {
        std::vector<std::string> rx;
        runTransfer(XP_ZMODEM, true, files, "", "", rx);
        int done = (int)std::min<size_t>(names.size(), (size_t)lastFilesDone);
        for (int i = 0; i < done; ++i) downloaded(names[i]);
        topscreen();
    }
}
void Session::batchdl() {
    if (batch.empty()) {
        nl();
        pl("No files in queue.");
        nl();
        return;
    }
    bool done = false;
    do {
        nl();
        prt(2, "Batch: L,D,R,Q,C,? : ");
        char ch = onek("Q?CLRD");
        switch (ch) {
            case '?': printmenu(9); break;
            case 'Q': done = true; break;
            case 'L': listbatch(); break;
            case 'R': {
                nl();
                prt(2, "Remove which? ");
                int i = atoi(input(2).c_str());
                if (i > 0 && i <= (int)batch.size()) delbatch(i - 1);
                if (batch.empty()) {
                    nl();
                    pl("Batch queue empty.");
                    nl();
                    done = true;
                }
                break;
            }
            case 'C':
                prt(5, "Clear queue? ");
                if (yn()) {
                    batch.clear();
                    numbatchdl = 0;
                    batchtime = 0.0;
                    done = true;
                    pl("Queue cleared.");
                }
                break;
            case 'D': {
                nl();
                if (!ratioOk()) {
                    nl();
                    pl("Sorry, your ratio is too low.");
                    nl();
                    break;
                }
                nl();
                pl("Please select protocol:");
                nl();
                prt(2, "Y)modem, Z)modem, Q)uit? ");
                char c2 = onek("QYZ");
                if (c2 == 'Q') break;
                bool dsz = c2 == 'Z';
                nl();
                prt(5, "Hang up after transfer? ");
                bool had = yn();
                nl();
                pl("Transmitting:  Files - " + S((long long)batch.size()) + "  Time - " + ctim(batchtime));
                nl();
                if (dsz) zbatchdl(had);
                else ymbatchdl(had);
                if (had) hangup = true;
                done = true;
                break;
            }
        }
    } while (!done);
}

// ================================================================== protocols
int Session::getProtocol(int dl) {
    std::string oks = dl > 0 ? "Q?012345" : "Q?0234";
    int prot = thisuser.defprot;
    if (dl != 1 && (prot == 5 || prot == 1)) prot = 0;
    oks += "6";   // the external protocol: Zmodem
    const int maxprot = 6;
    if (prot > maxprot) prot = 0;
    std::string s, s1;
    if (prot) {
        static const char* names[] = {"", "ASCII", "XMODEM", "XMODEM-CRC", "YMODEM", "Batch", "Zmodem"};
        s = std::string("Protocol (?=list, <C/R>=") + names[prot] + ") : ";
        s1 = oks + "\r";
    } else {
        s = "Protocol (?=list) : ";
        s1 = oks;
    }
    char ch;
    for (;;) {
        nl();
        prt(2, s);
        ch = onek(s1);
        if (ch != '?') break;
        nl();
        pl("Q: Abort Transfer(s)");
        pl("0: Don't Transfer");
        if (dl == 1) pl("1: ASCII");
        pl("2: XMODEM");
        pl("3: XMODEM-CRC");
        pl("4: YMODEM");
        if (dl == 1) pl("5: Batch");
        pl("6: Zmodem");
        nl();
    }
    if (ch == 13) return prot;
    if (ch >= '0' && ch <= '9') return ch - '0';
    return -1;
}
bool Session::asciiSend(const std::string& fn, double& percent) {
    std::string b = D.readText(fn);
    if (!D.exists(fn)) {
        nl();
        pl("File not found.");
        nl();
        percent = 0;
        return false;
    }
    size_t max = std::max<size_t>(1, b.size());
    bool abort = false, next = false;
    size_t pos = 0;
    for (; pos < b.size() && !abort; ++pos) {
        checkhangup();
        checkHang();
        outchr((unsigned char)b[pos]);
        checka(abort, next);
    }
    if (abort) thisuser.dk += (long long)((pos + 1023) / 1024);
    percent = (double)pos / (double)max;
    return !abort;
}
void Session::sendFile(const std::string& fn, bool& sent, bool& abort, const std::string& sfn, int dn, long long fs) {
    int i = getProtocol(dn == -1 ? -1 : 1);
    bool ok = false;
    double percent = 0.0;
    sent = false;
    switch (i) {
        case -1:
            abort = true;
            ok = true;
            break;
        case 0:
            abort = false;
            ok = true;
            break;
        case 1: sent = asciiSend(fn, percent); break;
        case 2:
        case 3:
        case 4:
            if (incom) {
                std::vector<std::string> rx;
                int p = i == 2 ? XP_XMODEM : i == 3 ? XP_XMODEM_CRC : XP_YMODEM;
                nl();
                pl("> Beginning file transmission, ^X to abort.");
                sent = runTransfer(p, true, {fn}, "", "", rx, &percent);
                if (sent) {
                    pl("> File transmission complete.");
                    nl();
                }
            }
            break;
        case 5: {
            ok = true;
            if ((int)batch.size() >= 50) {
                nl();
                pl("No room left in batch queue.");
                nl();
            } else {
                double ms = modemSpeed > 0 ? modemSpeed : 2400;
                double t = 12.656 / ms * (double)fs;
                if (nsl() <= batchtime + t) {
                    nl();
                    pl("Not enough time left in queue.");
                    nl();
                } else if (dn == -1) {
                    nl();
                    pl("Can't add temporary file to batch queue.");
                    nl();
                } else {
                    batchtime += t;
                    BatchRec b;
                    b.filename = sfn;
                    b.dir = dn;
                    b.time = t;
                    b.sending = true;
                    b.len = fs;
                    batch.push_back(b);
                    ++numbatchdl;
                    nl();
                    pl("File added to batch queue.");
                    nl();
                    pl("Batch: Files - " + S((long long)batch.size()) + "  Time - " + ctim(batchtime));
                    nl();
                }
            }
            break;
        }
        default:
            if (incom) {
                nl();
                pl("> Beginning file transmission, ^X to abort");
                outs("\r\n*> Current user: " + nam(thisuser, usernum) + "\r\n\r\n");
                std::vector<std::string> rx;
                sent = runTransfer(XP_ZMODEM, true, {fn}, "", "", rx, &percent);
                topscreen();
            }
            abort = false;
            break;
    }
    if (!sent && !ok) {
        if (percent == 1.0) {
            sent = true;
            sysoplog("*** ");
            sysoplog("*** Aborted on last block");
            sysoplog("*** ASS-PTS: 10");
            thisuser.assPts += 10;
        } else {
            char b[160];
            snprintf(b, sizeof b, "Tried D/L '%s' %3.2f%%", stripfn(fn).c_str(), percent * 100.0);
            sysoplog(b);
        }
    }
}
void Session::receiveFile(const std::string& fn, bool& received) {
    int i = getProtocol(0);
    received = false;
    if (i <= 0 || !incom) return;
    int p = i == 2 ? XP_XMODEM : i == 3 ? XP_XMODEM_CRC : i == 4 ? XP_YMODEM : XP_ZMODEM;
    std::string rxDir = D.temp() + "RECEIVE";
    std::error_code ec;
    fs::remove_all(fs::u8path(rxDir), ec);
    fs::create_directories(fs::u8path(rxDir), ec);
    nl();
    if (p == XP_ZMODEM) {
        pl("> Ready to receive, ^X to abort.");
        outs("\r\n*> Current user: " + nam(thisuser, usernum) + "\r\n\r\n");
    } else pl("> Ready to receive, ^X to abort.");
    std::vector<std::string> rx;
    bool ok = runTransfer(p, false, {}, rxDir, stripfn(fn), rx);
    if (ok && !rx.empty()) {
        fs::remove(fs::u8path(fn), ec);
        fs::rename(fs::u8path(rx[0]), fs::u8path(fn), ec);
        if (ec) {
            fs::copy_file(fs::u8path(rx[0]), fs::u8path(fn), ec);
        }
        received = D.exists(fn);
    }
    fs::remove_all(fs::u8path(rxDir), ec);
    if (p == XP_ZMODEM) topscreen();
}
bool Session::runTransfer(int proto, bool sending, const std::vector<std::string>& files, const std::string& rxDir, const std::string& rxName,
                          std::vector<std::string>& received, double* percent) {
    auto t = makeTransfer(proto, sending);
    if (!t) return false;
    flushRemote();
    t->send = [this](const std::string& b) { H.out(b); };
    t->dir = rxDir;
    t->files = files;
    t->rxName = rxName;
    t->overwrite = true;
    // the local status box (what SRSEND.C / SRRCV.C drew at the top right)
    int ox = wherex(), oy = wherey();
    auto at = [&](int x, int y, const std::string& s) {
        movecsr(x, y);
        outs(s);
    };
    std::string bar(1, (char)179);
    at(52, 0, bar + " Filename :               ");
    at(52, 1, bar + " Xfer Time:               ");
    at(52, 2, bar + " File Size:               ");
    at(52, 3, bar + " Cur Block: 1 - 1k        ");
    at(52, 4, bar + " Consec Errors: 0         ");
    at(52, 5, bar + " Total Errors : 0         ");
    at(52, 6, std::string(1, (char)192) + std::string(26, (char)196));
    movecsr(ox, oy);
    double tpb = 12.656 / (modemSpeed > 0 ? modemSpeed : 2400);
    auto status = [&]() {
        int x = wherex(), y = wherey();
        std::string f = t->st.file.empty() ? (files.empty() ? rxName : stripfn(files[0])) : stripfn(t->st.file);
        f.resize(13, ' ');
        at(65, 0, f);
        uint64_t len = t->st.total, pos = t->st.bytes;
        std::string s = len ? S((long long)(len + 127) / 128) + " - " + S((long long)(len + 1023) / 1024) + "k" : "";
        s.resize(13, ' ');
        at(65, 2, s);
        s = S((long long)pos / 128 + 1) + " - " + S((long long)pos / 1024 + 1) + "k";
        s.resize(13, ' ');
        at(65, 3, s);
        at(65, 1, len >= pos ? ctim((double)(len - pos) * tpb) : ctim(0));
        s = S(t->st.errors) + "  ";
        at(69, 5, s);
        movecsr(x, y);
    };
    inXfer = true;
    H.transferMode(true);
    t->start();
    long long last = B.ms, lastStatus = 0;
    bool userAbort = false;
    while (!t->done) {
        std::string in;
        while (!B.inq.empty()) {
            In i = B.inq.front();
            B.inq.pop_front();
            if (i.local) {
                if (i.c == 27) {
                    t->cancel();
                    userAbort = true;
                }
                continue;
            }
            in += (char)i.c;
        }
        if (!in.empty()) t->feed(in.data(), in.size());
        if (!H.carrier()) {
            t->cancel();
            H.transferMode(false);
            inXfer = false;
            hangup = true;
            throw Hangup{};
        }
        long long d = B.ms - last;
        last = B.ms;
        if (d > 0) t->tick((int)d);
        for (int i = 0; i < 64 && !t->done && t->wantsPump() && H.pending() < 262144; ++i) t->pump();
        if (B.ms - lastStatus >= 500) {
            lastStatus = B.ms;
            status();
        }
        if (!t->done) B.yield();
    }
    status();
    H.transferMode(false);
    inXfer = false;
    lastFilesDone = t->st.filesDone;
    received = t->received;
    if (percent) *percent = t->ok ? 1.0 : (t->st.total ? (double)t->st.bytes / (double)t->st.total : 0.0);
    // let the caller's terminal settle, then drop what the protocol left behind
    sleepMs(1000);
    B.inq.clear();
    movecsr(ox, oy);
    (void)userAbort;
    return t->ok;
}

// ================================================================== the transfer section's prompt
void Session::dlmainmenu() {
    if (!(thisuser.sysstatus & SS_EXPERT)) printmenu(3);
    nl();
    nl();
    tleft(true);
    pl("T - " + ctim(nsl()));
    if (dirOf(curdir) == -1) {
        curdir = 0;
        if (dirOf(curdir) == -1) {
            curdloads = false;
            return;
        }
    }
    prt(2, "(" + udir[curdir].keys + ")-(" + D.dirs[udir[curdir].subnum].name + ") :");
    helpl = 2;
    std::string s = mmkey(1);
    helpl = 0;
    if (!s.empty())
        for (int i = 0; i < (int)udir.size(); ++i)
            if (udir[i].keys == s) curdir = i;
    sysopchar(s);
    if (s == "/O") hangup = true;
    if (s == "/?" && dcs()) printmenu(8);
    if (s == "UPLOADALL" && dcs()) {
        bool i1 = false;
        for (int i = 0; i < (int)udir.size() && !i1; ++i) {
            nl();
            nl();
            outstr("Now uploading files for: ");
            pl(D.dirs[udir[i].subnum].name);
            nl();
            i1 = uploadall(udir[i].subnum);
        }
    }
    if (s == "UPLOAD" && dcs()) uploadall(udir[curdir].subnum);
    if (s == "REN" && dcs()) {
        helpl = 39;
        renameFile();
    }
    if (s == "MOVE" && dcs()) moveFile();
    if (s == "SORT" && dcs()) {
        nl();
        prt(2, "Sort all dirs? ");
        bool all = yn();
        nl();
        prt(2, "Sort by date? ");
        int type = yn() ? 2 : 0;
        if (all) sortAll(type);
        else sortdir(udir[curdir].subnum, type);
    }
    if (s.size() == 1) {
        switch (s[0]) {
            case '>':
            case '+':
                if (curdir < 62 && dirOf(curdir + 1) >= 0) ++curdir;
                else curdir = 0;
                break;
            case '<':
            case '-':
                if (curdir > 0) --curdir;
                else
                    while (dirOf(curdir + 1) >= 0 && curdir < 63) ++curdir;
                break;
            case '*': dirlist(); break;
            case 'Q': curdloads = false; break;
            case '?':
                if (thisuser.sysstatus & SS_EXPERT) printmenu(3);
                break;
            case 'A':
            case 'V':
                helpl = 23;
                arcL();
                break;
            case 'B':
            case 'X':
                helpl = 22;
                batchdl();
                break;
            case 'C':
                helpl = 3;
                reqchat();
                break;
            case 'D':
                helpl = 20;
                download();
                break;
            case 'E':
                helpl = 29;
                tempExtract();
                break;
            case 'F':
                helpl = 21;
                finddescription();
                break;
            case 'G':
                helpl = 30;
                temporaryStuff();
                break;
            case 'L': listfiles(); break;
            case 'M':
                helpl = 31;
                if (dcs()) moveFile();
                break;
            case 'N': {
                bool abort = false;
                nl();
                prt(5, "Search all directories? ");
                if (yn()) nscanall();
                else {
                    nl();
                    nl();
                    nl();
                    nscandir(curdir, abort, false);
                }
                break;
            }
            case 'O':
                helpl = 12;
                nl();
                nl();
                prt(5, "Log Off? ");
                if (yn()) {
                    outchr(12);
                    pl("Time on   = " + ctim(timer() - timeon));
                    printfile("LOGOFF");
                    hangup = true;
                }
                break;
            case 'P':
                helpl = 13;
                setldate();
                break;
            case 'R':
                helpl = 38;
                removefile();
                break;
            case 'S': searchall(); break;
            case 'T':
                helpl = 32;
                xferDefaults();
                break;
            case 'U':
                helpl = 17;
                if ((thisuser.restrict & (R_VALIDATE | R_UPLOAD))) upload(D.cfg.newUploads < (int)D.dirs.size() ? D.cfg.newUploads : 0);
                else upload(udir[curdir].subnum);
                break;
            case 'Y': yourinfodl(); break;
            case 'Z':
                nl();
                nl();
                pl("Sending file to sysop :-");
                nl();
                helpl = 17;
                upload(0);
                break;
        }
    }
    helpl = 0;
}

}  // namespace wwiv
