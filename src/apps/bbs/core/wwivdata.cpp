// wwivdata.cpp - the board's files, in the BBS folder (%APPDATA%\RetroWrite\WWIV):
//   CONFIG.DAT  what WWIV's INIT.EXE set (system name, passwords, the security-level table ...)
//   STATUS.DAT  today's counters        ZLOG.DAT   one line per day (Z at the WFC)
//   USER.LST    one [n] section per user
//   SUBS.DAT    the message subs; MSGS\<key>.SUB their messages
//   DIRS.DAT    the file areas; <key>.DIR their file lists (the files are in each area's folder)
//   GFILE.DAT   the G-file sections; GFILES\<key>\ their files, INDEX.DAT the descriptions
//   VOTING.DAT  twenty questions      EMAIL.DAT  the mail      SMW.DAT  short messages waiting
//   GFILES\     MENUS.MSG, MENUSANS.MSG, HELP.MSG, WELCOME, LOGON, LOGOFF, SYSTEM, NEWUSER,
//               FEEDBACK, BBSLIST, AUTO.MSG, LASTON.TXT, USER.LOG and the sysop logs (yymmdd.LOG)
// All plain CP437 text, so a sysop can look at them and fix them with any editor.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include "wwiv.h"
#include "xfer.h"

namespace fs = std::filesystem;

namespace wwiv {

struct StartFile {
    const char* name;
    const char* data;
    size_t size;
};
extern const StartFile kStartFiles[];
extern const int kNumStartFiles;

const char* const kComputers[kNumComputers] = {"IBM PC (8088)", "IBM AT (80286)", "IBM 80386", "IBM PS/2", "Apple 2",
                                    "Apple Mac", "Commodore Amiga", "Commodore", "Atari", "Other"};

namespace {

std::vector<std::string> lines(const std::string& s) {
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
    return v;
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> v;
    size_t i = 0;
    for (;;) {
        size_t e = s.find(sep, i);
        if (e == std::string::npos) {
            v.push_back(s.substr(i));
            return v;
        }
        v.push_back(s.substr(i, e - i));
        i = e + 1;
    }
}
std::string clean(std::string s) {
    for (char& c : s)
        if (c == '|' || c == '\r' || c == '\n') c = ' ';
    return s;
}
long long num(const std::string& s, long long def = 0) {
    if (s.empty()) return def;
    char* e = nullptr;
    long long v = strtoll(s.c_str(), &e, 10);
    return e && e != s.c_str() ? v : def;
}
double dnum(const std::string& s) { return s.empty() ? 0.0 : atof(s.c_str()); }
std::string S(long long v) { return std::to_string(v); }
std::string D(double v) {
    char b[32];
    snprintf(b, sizeof b, "%.0f", v);
    return b;
}
std::string upper(std::string s) {
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
std::map<std::string, std::string> kv(const std::string& text) {
    std::map<std::string, std::string> m;
    for (const std::string& l : lines(text)) {
        if (l.empty() || l[0] == ';') continue;
        size_t e = l.find('=');
        if (e != std::string::npos) m[upper(l.substr(0, e))] = l.substr(e + 1);
    }
    return m;
}
void mkdirs(const std::string& p) {
    std::error_code ec;
    fs::create_directories(fs::u8path(p), ec);
}
void putText(std::string& o, const std::vector<std::string>& text) {
    o += "Lines=" + S((long long)text.size()) + "\r\n";
    for (const std::string& l : text) o += l + "\r\n";
}

}  // namespace

// ------------------------------------------------------------------ defaults
Config::Config() {
    for (int i = 0; i < 256; ++i) {
        SlRec& r = sl[i];
        if (i < 10) r = {0, 0, 0, 0, 0};
        else if (i < 20) r = {60, 30, 100, 5, 5};
        else if (i < 50) r = {90, 60, 255, 20, 20};
        else if (i < 100) r = {120, 60, 255, 30, 30};
        else if (i < 200) r = {180, 90, 255, 50, 50};
        else if (i < 255) r = {240, 120, 255, 255, 255};
        else r = {1440, 1440, 255, 255, 255};
        if (i >= 255) r.ability = 0x3F;
        else if (i >= 200) r.ability = AB_READ_POST_ANONY | AB_READ_EMAIL_ANONY | AB_COSYSOP | AB_LIMITED_COSYSOP;
        else if (i >= 100) r.ability = AB_READ_POST_ANONY | AB_LIMITED_COSYSOP;
    }
    // Alt-F1..F10: the sysop validates a caller with one key
    static const int v[10][2] = {{20, 20}, {30, 30}, {40, 40}, {50, 50}, {60, 60}, {80, 80}, {100, 100}, {150, 150}, {200, 200}, {10, 10}};
    for (int i = 0; i < 10; ++i) autoval[i] = {v[i][0], v[i][1], 0, 0, 0};
}

int User::age() const {
    if (!year) return 0;
    std::time_t t = std::time(nullptr);
    std::tm tm = *std::localtime(&t);
    int a = (tm.tm_year) - year;
    if (tm.tm_mon + 1 < month || (tm.tm_mon + 1 == month && tm.tm_mday < day)) --a;
    return std::max(0, a);
}

// ------------------------------------------------------------------ files
std::string Data::readText(const std::string& path) const {
    FILE* f = xferOpen(path, "rb");
    if (!f) return "";
    std::string s;
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
    fclose(f);
    return s;
}
bool Data::writeText(const std::string& path, const std::string& s) const {
    std::string tmp = path + ".$$$";
    FILE* f = xferOpen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(s.data(), 1, s.size(), f) == s.size();
    ok = fclose(f) == 0 && ok;
    if (!ok) return false;
    std::error_code ec;
    fs::rename(fs::u8path(tmp), fs::u8path(path), ec);
    if (ec) {
        fs::remove(fs::u8path(path), ec);
        fs::rename(fs::u8path(tmp), fs::u8path(path), ec);
    }
    return !ec;
}
bool Data::exists(const std::string& path) const { return xferExists(path); }
void Data::removeFile(const std::string& path) const {
    std::error_code ec;
    fs::remove(fs::u8path(path), ec);
}
bool Data::appendText(const std::string& path, const std::string& s) const {
    FILE* f = xferOpen(path, "ab");
    if (!f) return false;
    bool ok = fwrite(s.data(), 1, s.size(), f) == s.size();
    fclose(f);
    return ok;
}

long long Data::now() const { return clock ? clock() : (long long)std::time(nullptr); }
std::string Data::date() const {
    std::time_t t = (std::time_t)now();
    std::tm tm = *std::localtime(&t);
    char b[16];
    snprintf(b, sizeof b, "%02d/%02d/%02d", tm.tm_mon + 1, tm.tm_mday, tm.tm_year % 100);
    return b;
}
std::string Data::times() const {
    std::time_t t = (std::time_t)now();
    std::tm tm = *std::localtime(&t);
    char b[16];
    snprintf(b, sizeof b, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
    return b;
}
double Data::timer() const {
    std::time_t t = (std::time_t)now();
    std::tm tm = *std::localtime(&t);
    return tm.tm_hour * 3600.0 + tm.tm_min * 60.0 + tm.tm_sec;
}

// ------------------------------------------------------------------ a new board
bool Data::open(const std::string& folder, const std::string& sysopName, std::string& err) {
    dir = folder;
    mkdirs(dir);
    mkdirs(dir + "/GFILES");
    mkdirs(dir + "/MSGS");
    mkdirs(dir + "/TEMP");
    bool fresh = !xferExists(dir + "/CONFIG.DAT");
    for (int i = 0; i < kNumStartFiles; ++i)   // the system files, unless the sysop has his own
        if (!xferExists(gfiles() + kStartFiles[i].name)) writeText(gfiles() + kStartFiles[i].name, std::string(kStartFiles[i].data, kStartFiles[i].size));
    if (fresh) {
        cfg = Config();
        if (!sysopName.empty()) cfg.sysopName = sysopName;
        User u;
        u.num = 1;
        u.name = upper(cfg.sysopName);
        u.realName = cfg.sysopName;
        u.phone = "000-000-0000";
        u.pw = "SYSOP";
        u.sl = u.dsl = 255;
        u.sysstatus |= SS_ANSI | SS_COLOR;
        u.comp = 1;
        u.firston = date();
        u.note = "The sysop";
        users = {u};
        st = Status();
        st.date1 = date();
        long long t = now();
        std::string from = "The Sysop #1";
        auto post = [&](Sub& s, const std::string& title, std::vector<std::string> text) {
            Msg m;
            m.id = s.nextId++;
            m.title = title;
            m.from = from;
            m.fromNum = 1;
            m.date = t;
            m.text = std::move(text);
            s.msgs.push_back(m);
        };
        Sub g;
        g.key = "GENERAL";
        g.name = "General";
        post(g, "Welcome to the board!",
             {"Welcome! This is a WWIV v4.12 board, running inside RetroWrite.", "",
              "Type \x03" "1?\x03" "0 at the main prompt for the menu (it shows by itself until you", "turn on expert mode with X).",
              "\x03" "1N\x03" "0 reads the new messages on every sub, \x03" "1P\x03" "0 posts one, \x03" "1E\x03" "0 sends",
              "E-mail and \x03" "1G\x03" "0 has text files to read.", "", "- the sysop"});
        Sub r;
        r.key = "RETRO";
        r.name = "Retro Computing";
        post(r, "What did you run?",
             {"What was your first BBS, and what software did it run?", "",
              "Mine ran WWIV on a 286 with a 2400 baud modem. It went down every", "night at 2 for WWIVnet mail."});
        Sub w;
        w.key = "WRITERS";
        w.name = "Writers' Corner";
        post(w, "Posting from RetroWrite",
             {"The sysop can put the open RetroWrite document on a sub: P at the", "WFC screen, pick the sub, give it a title. O at the WFC edits the",
              "document in the full-screen editor, and //LOAD with no file name", "loads it into the workspace for the next post or E-mail."});
        Sub sy;
        sy.key = "SYSOP";
        sy.name = "Sysop";
        sy.readSL = sy.postSL = 200;
        subs = {g, r, w, sy};
        Dir d0;
        d0.key = "SYSOP";
        d0.name = "Sysop";
        d0.path = dir + "/DLOADS/SYSOP";
        d0.dsl = 255;
        Dir d1;
        d1.key = "MISC";
        d1.name = "Miscellaneous";
        d1.path = dir + "/DLOADS/MISC";
        mkdirs(d0.path);
        mkdirs(d1.path);
        writeText(d1.path + "/README.TXT", "Files in this area are in the BBS folder under DLOADS\\MISC.\r\n"
                                           "Put more there and they show up here.\r\n");
        writeText(d1.path + "/RULES.TXT", "1. Be civil.\r\n2. One account per person.\r\n3. No pirated software.\r\n");
        dirs = {d0, d1};
        {
            FileRec a;
            a.name = "README.TXT";
            a.desc = "Read me first: about the transfer section";
            a.by = "The Sysop #1";
            a.date = date();
            a.daten = t;
            a.owner = 1;
            uint64_t sz = 0;
            xferExists(d1.path + "/README.TXT", &sz);
            a.size = sz;
            FileRec b = a;
            b.name = "RULES.TXT";
            b.desc = "The rules of this board";
            xferExists(d1.path + "/RULES.TXT", &sz);
            b.size = sz;
            dirs[1].files = {a, b};
        }
        GSection gs;
        gs.key = "GENERAL";
        gs.name = "General Information";
        gsecs = {gs};
        mkdirs(gfiles() + gs.key);
        writeText(gfiles() + "GENERAL/WWIV.TXT",
                  "                         ABOUT WWIV\r\n\r\n"
                  "WWIV was written by Wayne Bell, starting in 1984, and sold as shareware\r\n"
                  "from 1988. Registered sysops got the source code in C, so hundreds of\r\n"
                  "'mods' were written and traded, and WWIVnet tied the boards together\r\n"
                  "to pass mail and posts across the country at night.\r\n\x1a");
        writeText(gfiles() + "GENERAL/RULES.TXT",
                  "                     RULES OF THIS BOARD\r\n\r\n"
                  "  1. Be civil. Disagree with the post, not the poster.\r\n"
                  "  2. Use a real name or a handle - one account per person.\r\n"
                  "  3. No pirated software in the transfer section.\r\n"
                  "  4. Keep posts on the subject of the sub.\r\n\x1a");
        saveGfileList(gs, {{"RULES.TXT", "The rules of this board", t}, {"WWIV.TXT", "About WWIV", t}});
        votes.assign(20, Vote());
        votes[0].question = "What was your first computer?";
        votes[0].answers = {"Apple II", "Commodore 64", "IBM PC or a clone", "Atari 8-bit", "TRS-80", "Something else"};
        votes[0].counts.assign(6, 0);
        writeText(gfiles() + "AUTO.MSG", "The Sysop #1\r\nWelcome to the board!\r\nLeave something clever here.\r\n\r\n");
        st.amsgUser = 1;
        saveConfig();
        saveStatus();
        saveUsers();
        saveSubs();
        for (int i = 0; i < (int)subs.size(); ++i) saveSub(i);
        saveDirs();
        for (int i = 0; i < (int)dirs.size(); ++i) saveDir(i);
        saveGsecs();
        saveVotes();
        saveMail();
        saveSmw();
        return true;
    }
    // ---- config
    auto c = kv(readText(dir + "/CONFIG.DAT"));
    auto gs = [&](const char* k, const std::string& d) { return c.count(k) ? c[k] : d; };
    auto gi = [&](const char* k, int d) { return c.count(k) ? (int)num(c[k], d) : d; };
    Config d0;
    cfg.systemName = gs("SYSTEMNAME", d0.systemName);
    cfg.sysopName = gs("SYSOPNAME", d0.sysopName);
    cfg.sysPassword = gs("SYSPASSWORD", d0.sysPassword);
    cfg.newUserPassword = gs("NEWUSERPASSWORD", "");
    cfg.closed = gi("CLOSED", 0) != 0;
    cfg.freePhone = gi("FREEPHONE", 0) != 0;
    cfg.noAlias = gi("NOALIAS", 0) != 0;
    cfg.twoWay = gi("TWOWAY", 1) != 0;
    cfg.twoColor = gi("TWOCOLOR", 0) != 0;
    cfg.noXfer = gi("NOXFER", 0) != 0;
    cfg.newUserRestrict = (unsigned)gi("NEWUSERRESTRICT", 0);
    cfg.newUploads = gi("NEWUPLOADS", 0);
    cfg.reqRatio = c.count("REQRATIO") ? atof(c["REQRATIO"].c_str()) : 0;
    cfg.postCallRatio = c.count("POSTCALLRATIO") ? atof(c["POSTCALLRATIO"].c_str()) : 0;
    cfg.sysopLow = gi("SYSOPLOW", 0);
    cfg.sysopHigh = gi("SYSOPHIGH", 0);
    cfg.maxUsers = gi("MAXUSERS", d0.maxUsers);
    cfg.maxWaiting = gi("MAXWAITING", d0.maxWaiting);
    cfg.newUserSL = gi("NEWUSERSL", d0.newUserSL);
    cfg.newUserDSL = gi("NEWUSERDSL", d0.newUserDSL);
    cfg.answer = gi("ANSWER", 0);
    cfg.telnetPort = gi("TELNETPORT", d0.telnetPort);
    cfg.comPort = gs("COMPORT", d0.comPort);
    cfg.baud = gi("BAUD", d0.baud);
    cfg.modemInit = gs("MODEMINIT", d0.modemInit);
    cfg.answerCmd = gs("ANSWERCMD", d0.answerCmd);
    for (auto& p : c)
        if (p.first.rfind("SL", 0) == 0 && p.first.size() > 2 && isdigit((unsigned char)p.first[2])) {
            int n = (int)num(p.first.substr(2), -1);
            auto f = split(p.second, ',');
            if (n >= 0 && n < 256 && f.size() >= 5)
                cfg.sl[n] = {(int)num(f[0]), (int)num(f[1]), (int)num(f[2]), (int)num(f[3]), (int)num(f[4]),
                             f.size() > 5 ? (unsigned)num(f[5]) : cfg.sl[n].ability};
        } else if (p.first.rfind("AUTOVAL", 0) == 0 && p.first.size() > 7) {
            int n = (int)num(p.first.substr(7), -1);
            auto f = split(p.second, ',');
            if (n >= 1 && n <= 10 && f.size() >= 5)
                cfg.autoval[n - 1] = {(int)num(f[0]), (int)num(f[1]), (unsigned)num(f[2]), (unsigned)num(f[3]), (unsigned)num(f[4])};
        }
    // ---- status
    auto s = kv(readText(dir + "/STATUS.DAT"));
    auto si = [&](const char* k) { return s.count(k) ? num(s[k]) : 0; };
    st.date1 = s.count("DATE1") ? s["DATE1"] : date();
    st.date2 = s.count("DATE2") ? s["DATE2"] : "";
    st.date3 = s.count("DATE3") ? s["DATE3"] : "";
    st.callsToday = (int)si("CALLSTODAY");
    st.msgsToday = (int)si("MSGSTODAY");
    st.emailToday = (int)si("EMAILTODAY");
    st.fbToday = (int)si("FBTODAY");
    st.ulToday = (int)si("ULTODAY");
    st.activeToday = (int)si("ACTIVETODAY");
    st.callernum = si("CALLERNUM");
    st.amsgUser = (int)si("AMSGUSER");
    st.amsgAnony = (int)si("AMSGANONY");
    // ---- users
    users.clear();
    {
        User* u = nullptr;
        for (const std::string& l : lines(readText(dir + "/USER.LST"))) {
            if (l.empty() || l[0] == ';') continue;
            if (l[0] == '[') {
                users.emplace_back();
                u = &users.back();
                u->num = (int)users.size();
                continue;
            }
            if (!u) continue;
            size_t e = l.find('=');
            if (e == std::string::npos) continue;
            std::string k = upper(l.substr(0, e)), v = l.substr(e + 1);
            long long n = num(v);
            auto colorsOf = [&](uint8_t* a) {
                auto f = split(v, ',');
                for (int i = 0; i < 8 && i < (int)f.size(); ++i) a[i] = (uint8_t)num(f[i]);
            };
            if (k == "NAME") u->name = v;
            else if (k == "REALNAME") u->realName = v;
            else if (k == "PHONE") u->phone = v;
            else if (k == "CALLSIGN") u->callsign = v;
            else if (k == "NOTE") u->note = v;
            else if (k == "PW") u->pw = v;
            else if (k == "LASTON") u->laston = v;
            else if (k == "FIRSTON") u->firston = v;
            else if (k == "SEX") u->sex = v.empty() ? 'M' : v[0];
            else if (k == "BIRTH") {
                auto f = split(v, '/');
                if (f.size() == 3) u->month = (int)num(f[0]), u->day = (int)num(f[1]), u->year = (int)num(f[2]);
            } else if (k == "COMP") u->comp = std::clamp((int)n, 0, 9);
            else if (k == "SL") u->sl = (int)n;
            else if (k == "DSL") u->dsl = (int)n;
            else if (k == "EXEMPT") u->exempt = (int)n;
            else if (k == "SYSOPSUB") u->sysopsub = (int)n;
            else if (k == "OPTIONAL") u->optional = (int)n;
            else if (k == "NUMEXTENDED") u->numExtended = (int)n;
            else if (k == "ASSPTS") u->assPts = (int)n;
            else if (k == "RESTRICT") u->restrict = (unsigned)n;
            else if (k == "AR") u->ar = (unsigned)n;
            else if (k == "DAR") u->dar = (unsigned)n;
            else if (k == "SYSSTATUS") u->sysstatus = (unsigned)n;
            else if (k == "DELETED") u->deleted = n != 0;
            else if (k == "SCREEN") {
                auto f = split(v, 'x');
                if (f.size() == 2) u->screenchars = (int)num(f[0], 80), u->screenlines = (int)num(f[1], 25);
            } else if (k == "DEFED") u->defed = (int)n;
            else if (k == "DEFPROT") u->defprot = (int)n;
            else if (k == "COLORS") colorsOf(u->colors);
            else if (k == "BWCOLORS") colorsOf(u->bwcolors);
            else if (k == "MACRO0") u->macros[0] = v;
            else if (k == "MACRO1") u->macros[1] = v;
            else if (k == "MACRO2") u->macros[2] = v;
            else if (k == "LOGONS") u->logons = (int)n;
            else if (k == "ONTODAY") u->ontoday = (int)n;
            else if (k == "ILLEGAL") u->illegal = (int)n;
            else if (k == "MSGPOST") u->msgpost = (int)n;
            else if (k == "EMAILSENT") u->emailsent = (int)n;
            else if (k == "FEEDBACKSENT") u->feedbacksent = (int)n;
            else if (k == "POSTTODAY") u->posttoday = (int)n;
            else if (k == "ETODAY") u->etoday = (int)n;
            else if (k == "FSENTTODAY") u->fsenttoday = (int)n;
            else if (k == "MSGREAD") u->msgread = (int)n;
            else if (k == "UPLOADED") u->uploaded = (int)n;
            else if (k == "DOWNLOADED") u->downloaded = (int)n;
            else if (k == "UK") u->uk = n;
            else if (k == "DK") u->dk = n;
            else if (k == "TIMEON") u->timeon = dnum(v);
            else if (k == "TIMEONTODAY") u->timeontoday = dnum(v);
            else if (k == "EXTRATIME") u->extratime = dnum(v);
            else if (k == "FORWARD") u->forwardusr = (int)n;
            else if (k == "DATEN") u->daten = n;
            else if (k == "QSCAN") {
                for (const std::string& p : split(v, ',')) {
                    size_t c2 = p.find(':');
                    if (c2 != std::string::npos) u->qscnptr[p.substr(0, c2)] = (int)num(p.substr(c2 + 1));
                }
            } else if (k == "NOQSCAN") {
                for (const std::string& p : split(v, ','))
                    if (!p.empty()) u->noqscan[p] = true;
            } else if (k == "NONSCAN") {
                for (const std::string& p : split(v, ','))
                    if (!p.empty()) u->nonscan[p] = true;
            } else if (k == "VOTES") {
                for (const std::string& p : split(v, ',')) {
                    size_t c2 = p.find(':');
                    if (c2 != std::string::npos) u->votes[(int)num(p.substr(0, c2))] = (int)num(p.substr(c2 + 1));
                }
            }
        }
    }
    if (users.empty()) {
        err = "USER.LST is empty or missing";
        return false;
    }
    // ---- subs
    subs.clear();
    for (const std::string& l : lines(readText(dir + "/SUBS.DAT"))) {
        if (l.empty() || l[0] == ';') continue;
        auto f = split(l, '|');
        if (f.size() < 2) continue;
        Sub sb;
        sb.key = upper(f[0]);
        sb.name = f[1];
        if (f.size() > 2) sb.readSL = (int)num(f[2], 10);
        if (f.size() > 3) sb.postSL = (int)num(f[3], 20);
        if (f.size() > 4) sb.age = (int)num(f[4], 0);
        if (f.size() > 5) sb.maxMsgs = (int)num(f[5], 50);
        if (f.size() > 6 && !f[6].empty()) sb.anony = f[6][0];
        if (f.size() > 7 && !f[7].empty() && f[7] != " ") sb.keych = f[7][0];
        if (f.size() > 8) sb.ar = (unsigned)num(f[8]);
        if (f.size() > 9) sb.type = (int)num(f[9]);
        if (f.size() > 10) sb.storage = (int)num(f[10], 2);
        if (f.size() > 11) sb.valNet = num(f[11]) != 0;
        if (f.size() > 12) sb.ansiOnly = num(f[12]) != 0;
        Msg* m = nullptr;
        int want = 0;
        for (const std::string& ml : lines(readText(dir + "/MSGS/" + sb.key + ".SUB"))) {
            if (want > 0) {
                m->text.push_back(ml);
                --want;
                continue;
            }
            if (ml.rfind("Next=", 0) == 0 && !m) {
                sb.nextId = std::max(sb.nextId, (int)num(ml.substr(5)));
                continue;
            }
            if (ml.rfind("@MSG ", 0) == 0) {
                sb.msgs.emplace_back();
                m = &sb.msgs.back();
                m->id = (int)num(ml.substr(5));
                sb.nextId = std::max(sb.nextId, m->id + 1);
                continue;
            }
            if (!m) continue;
            size_t e = ml.find('=');
            if (e == std::string::npos) continue;
            std::string k = upper(ml.substr(0, e)), v = ml.substr(e + 1);
            if (k == "TITLE") m->title = v;
            else if (k == "FROM") m->from = v;
            else if (k == "FROMNUM") m->fromNum = (int)num(v);
            else if (k == "DATE") m->date = num(v);
            else if (k == "ANONY") m->anony = (int)num(v);
            else if (k == "STATUS") m->status = (int)num(v);
            else if (k == "LINES") want = (int)num(v);
        }
        subs.push_back(std::move(sb));
    }
    // ---- directories
    dirs.clear();
    for (const std::string& l : lines(readText(dir + "/DIRS.DAT"))) {
        if (l.empty() || l[0] == ';') continue;
        auto f = split(l, '|');
        if (f.size() < 3) continue;
        Dir d;
        d.key = upper(f[0]);
        d.name = f[1];
        d.path = f[2];
        if (f.size() > 3) d.dsl = (int)num(f[3], 10);
        if (f.size() > 4) d.age = (int)num(f[4], 0);
        if (f.size() > 5) d.maxFiles = (int)num(f[5], 200);
        if (f.size() > 6 && num(f[6])) d.mask |= MASK_NO_UPLOADS;
        if (f.size() > 7) d.mask = (int)num(f[7]);
        if (f.size() > 8) d.dar = (unsigned)num(f[8]);
        if (f.size() > 9) d.type = (int)num(f[9]);
        for (const std::string& fl : lines(readText(dir + "/" + d.key + ".DIR"))) {
            auto g = split(fl, '|');
            if (g.size() < 7) continue;
            FileRec r;
            r.name = g[0];
            r.size = (unsigned long long)num(g[1]);
            r.daten = num(g[2]);
            r.dls = (int)num(g[3]);
            r.by = g[4];
            r.date = g[5];
            r.desc = g[6];
            if (g.size() > 7) r.owner = (int)num(g[7]);
            if (g.size() > 8) r.mask = (int)num(g[8]);
            if (g.size() > 9) {   // the extended description: lines joined with \x14
                for (char c : g[9]) {
                    if (c == 0x14) r.ext += "\r\n";
                    else r.ext += c;
                }
            }
            d.files.push_back(r);
        }
        dirs.push_back(std::move(d));
    }
    // ---- G-file sections
    gsecs.clear();
    for (const std::string& l : lines(readText(dir + "/GFILE.DAT"))) {
        if (l.empty() || l[0] == ';') continue;
        auto f = split(l, '|');
        if (f.size() < 2) continue;
        GSection g;
        g.key = upper(f[0]);
        g.name = f[1];
        if (f.size() > 2) g.sl = (int)num(f[2], 10);
        if (f.size() > 3) g.age = (int)num(f[3], 0);
        if (f.size() > 4) g.maxFiles = (int)num(f[4], 99);
        if (f.size() > 5) g.ar = (unsigned)num(f[5]);
        gsecs.push_back(g);
    }
    // ---- voting: twenty slots
    votes.assign(20, Vote());
    {
        int q = -1;
        for (const std::string& l : lines(readText(dir + "/VOTING.DAT"))) {
            if (l.rfind("Q", 0) == 0 && l.find('=') != std::string::npos) {
                q = (int)num(l.substr(1, l.find('=') - 1), -1);
                if (q >= 0 && q < 20) votes[q].question = l.substr(l.find('=') + 1);
                else q = -1;
            } else if (l.rfind("A=", 0) == 0 && q >= 0) {
                auto f = split(l.substr(2), '|');
                votes[q].answers.push_back(f[0]);
                votes[q].counts.push_back(f.size() > 1 ? (int)num(f[1]) : 0);
            }
        }
    }
    // ---- E-mail
    mail.clear();
    {
        Mail* m = nullptr;
        int want = 0;
        for (const std::string& ml : lines(readText(dir + "/EMAIL.DAT"))) {
            if (want > 0) {
                m->text.push_back(ml);
                --want;
                continue;
            }
            if (ml.rfind("@MAIL ", 0) == 0) {
                mail.emplace_back();
                m = &mail.back();
                m->id = (int)num(ml.substr(6));
                nextMail = std::max(nextMail, m->id + 1);
                continue;
            }
            if (!m) continue;
            size_t e = ml.find('=');
            if (e == std::string::npos) continue;
            std::string k = upper(ml.substr(0, e)), v = ml.substr(e + 1);
            if (k == "TITLE") m->title = v;
            else if (k == "FROM") m->from = v;
            else if (k == "FROMNUM") m->fromNum = (int)num(v);
            else if (k == "TONUM") m->toNum = (int)num(v);
            else if (k == "DATE") m->date = num(v);
            else if (k == "ANONY") m->anony = (int)num(v);
            else if (k == "LINES") want = (int)num(v);
        }
    }
    smw.clear();
    for (const std::string& l : lines(readText(dir + "/SMW.DAT"))) {
        auto f = split(l, '|');
        if (f.size() >= 2) smw.push_back({(int)num(f[0]), f[1]});
    }
    chains.clear();
    for (const std::string& l : lines(readText(dir + "/CHAINS.DAT"))) {
        if (l.empty() || l[0] == ';') continue;
        auto f = split(l, '|');
        if (f.size() < 2) continue;
        Chain c;
        c.desc = f[0];
        c.file = f[1];
        if (f.size() > 2) c.sl = (int)num(f[2], 10);
        if (f.size() > 3) c.ar = (unsigned)num(f[3]);
        if (f.size() > 4) {
            int fl = (int)num(f[4]);
            c.ansi = fl & 1;
            c.noDos = fl & 2;
            c.no300 = fl & 4;
            c.shrink = fl & 8;
        }
        chains.push_back(c);
    }
    return true;
}

// ------------------------------------------------------------------ saving
void Data::saveConfig() {
    std::string o = "; WWIV configuration (what INIT.EXE set). C at the WFC screen changes it.\r\n";
    o += "SystemName=" + clean(cfg.systemName) + "\r\nSysopName=" + clean(cfg.sysopName) + "\r\n";
    o += "SysPassword=" + clean(cfg.sysPassword) + "\r\nNewUserPassword=" + clean(cfg.newUserPassword) + "\r\n";
    o += "Closed=" + S(cfg.closed) + "\r\nFreePhone=" + S(cfg.freePhone) + "\r\nNoAlias=" + S(cfg.noAlias) + "\r\nTwoWay=" + S(cfg.twoWay) +
         "\r\nTwoColor=" + S(cfg.twoColor) + "\r\nNoXfer=" + S(cfg.noXfer) + "\r\n";
    o += "NewUserRestrict=" + S(cfg.newUserRestrict) + "\r\nNewUploads=" + S(cfg.newUploads) + "\r\nSysopLow=" + S(cfg.sysopLow) +
         "\r\nSysopHigh=" + S(cfg.sysopHigh) + "\r\n";
    {
        char b[64];
        snprintf(b, sizeof b, "ReqRatio=%.3f\r\nPostCallRatio=%.3f\r\n", cfg.reqRatio, cfg.postCallRatio);
        o += b;
    }
    o += "MaxUsers=" + S(cfg.maxUsers) + "\r\nMaxWaiting=" + S(cfg.maxWaiting) + "\r\nNewUserSL=" + S(cfg.newUserSL) +
         "\r\nNewUserDSL=" + S(cfg.newUserDSL) + "\r\n";
    o += "Answer=" + S(cfg.answer) + "\r\nTelnetPort=" + S(cfg.telnetPort) + "\r\nComPort=" + clean(cfg.comPort) + "\r\nBaud=" + S(cfg.baud) +
         "\r\nModemInit=" + clean(cfg.modemInit) + "\r\nAnswerCmd=" + clean(cfg.answerCmd) + "\r\n";
    o += "; security levels: SLn=time per day,time per logon,messages read,emails per day,posts per day,abilities\r\n";
    Config d0;
    for (int i = 0; i < 256; ++i) {
        const SlRec& a = cfg.sl[i];
        const SlRec& b = d0.sl[i];
        if (a.perDay != b.perDay || a.perLogon != b.perLogon || a.msgsRead != b.msgsRead || a.emails != b.emails || a.posts != b.posts ||
            a.ability != b.ability)
            o += "SL" + S(i) + "=" + S(a.perDay) + "," + S(a.perLogon) + "," + S(a.msgsRead) + "," + S(a.emails) + "," + S(a.posts) + "," +
                 S(a.ability) + "\r\n";
    }
    o += "; Alt-F keys: AutoValn=SL,DSL,AR,DAR,restrictions\r\n";
    for (int i = 0; i < 10; ++i) {
        const AutoVal& v = cfg.autoval[i];
        o += "AutoVal" + S(i + 1) + "=" + S(v.sl) + "," + S(v.dsl) + "," + S(v.ar) + "," + S(v.dar) + "," + S(v.restrict) + "\r\n";
    }
    writeText(dir + "/CONFIG.DAT", o);
}
void Data::saveStatus() {
    std::string o = "Date1=" + st.date1 + "\r\nDate2=" + st.date2 + "\r\nDate3=" + st.date3 + "\r\nCallsToday=" + S(st.callsToday) +
                    "\r\nMsgsToday=" + S(st.msgsToday) + "\r\nEmailToday=" + S(st.emailToday) + "\r\nFbToday=" + S(st.fbToday) +
                    "\r\nUlToday=" + S(st.ulToday) + "\r\nActiveToday=" + S(st.activeToday) + "\r\nCallerNum=" + S(st.callernum) +
                    "\r\nAmsgUser=" + S(st.amsgUser) + "\r\nAmsgAnony=" + S(st.amsgAnony) + "\r\n";
    writeText(dir + "/STATUS.DAT", o);
}
void Data::saveUsers() {
    std::string o = "; WWIV user list - one section per user, in number order\r\n";
    auto cols = [](const uint8_t* a) {
        std::string s;
        for (int i = 0; i < 8; ++i) s += (i ? "," : "") + S(a[i]);
        return s;
    };
    for (const User& u : users) {
        o += "[" + S(u.num) + "]\r\n";
        o += "Name=" + clean(u.name) + "\r\nRealName=" + clean(u.realName) + "\r\nPhone=" + clean(u.phone) + "\r\nCallsign=" + clean(u.callsign) +
             "\r\nNote=" + clean(u.note) + "\r\nPW=" + clean(u.pw) + "\r\nLastOn=" + clean(u.laston) + "\r\nFirstOn=" + clean(u.firston) + "\r\n";
        char b[32];
        snprintf(b, sizeof b, "%02d/%02d/%02d", u.month, u.day, u.year);
        o += "Sex=" + std::string(1, u.sex ? u.sex : 'M') + "\r\nBirth=" + b + "\r\nComp=" + S(u.comp) + "\r\n";
        o += "SL=" + S(u.sl) + "\r\nDSL=" + S(u.dsl) + "\r\nExempt=" + S(u.exempt) + "\r\nSysopSub=" + S(u.sysopsub) + "\r\nOptional=" +
             S(u.optional) + "\r\nNumExtended=" + S(u.numExtended) + "\r\nAssPts=" + S(u.assPts) + "\r\nRestrict=" + S(u.restrict) + "\r\nAR=" + S(u.ar) +
             "\r\nDAR=" + S(u.dar) + "\r\nSysStatus=" + S(u.sysstatus) + "\r\nDeleted=" + S(u.deleted) + "\r\n";
        o += "Screen=" + S(u.screenchars) + "x" + S(u.screenlines) + "\r\nDefEd=" + S(u.defed) + "\r\nDefProt=" + S(u.defprot) +
             "\r\nColors=" + cols(u.colors) + "\r\nBWColors=" + cols(u.bwcolors) + "\r\n";
        for (int i = 0; i < 3; ++i) o += "Macro" + S(i) + "=" + clean(u.macros[i]) + "\r\n";
        o += "Logons=" + S(u.logons) + "\r\nOnToday=" + S(u.ontoday) + "\r\nIllegal=" + S(u.illegal) + "\r\nMsgPost=" + S(u.msgpost) +
             "\r\nEmailSent=" + S(u.emailsent) + "\r\nFeedbackSent=" + S(u.feedbacksent) + "\r\nPostToday=" + S(u.posttoday) +
             "\r\nEToday=" + S(u.etoday) + "\r\nFSentToday=" + S(u.fsenttoday) + "\r\nMsgRead=" + S(u.msgread) + "\r\n";
        o += "Uploaded=" + S(u.uploaded) + "\r\nDownloaded=" + S(u.downloaded) + "\r\nUK=" + S(u.uk) + "\r\nDK=" + S(u.dk) + "\r\n";
        o += "TimeOn=" + D(u.timeon) + "\r\nTimeOnToday=" + D(u.timeontoday) + "\r\nExtraTime=" + D(u.extratime) + "\r\nForward=" + S(u.forwardusr) +
             "\r\nDateN=" + S(u.daten) + "\r\n";
        std::string q;
        for (auto& p : u.qscnptr) q += (q.empty() ? "" : ",") + p.first + ":" + S(p.second);
        o += "QScan=" + q + "\r\n";
        std::string nq;
        for (auto& p : u.noqscan)
            if (p.second) nq += (nq.empty() ? "" : ",") + p.first;
        o += "NoQScan=" + nq + "\r\n";
        std::string nn;
        for (auto& p : u.nonscan)
            if (p.second) nn += (nn.empty() ? "" : ",") + p.first;
        o += "NonScan=" + nn + "\r\n";
        std::string v;
        for (auto& p : u.votes)
            if (p.second) v += (v.empty() ? "" : ",") + S(p.first) + ":" + S(p.second);
        o += "Votes=" + v + "\r\n\r\n";
    }
    writeText(dir + "/USER.LST", o);
}
void Data::saveSubs() {
    std::string o = "; key|name|read SL|post SL|min age|max msgs|anony (N Y D F R)|key|AR|type|storage|val net|ANSI only\r\n";
    for (const Sub& s : subs)
        o += clean(s.key) + "|" + clean(s.name) + "|" + S(s.readSL) + "|" + S(s.postSL) + "|" + S(s.age) + "|" + S(s.maxMsgs) + "|" +
             std::string(1, s.anony) + "|" + std::string(1, s.keych && s.keych != '|' ? s.keych : ' ') + "|" + S(s.ar) + "|" + S(s.type) + "|" +
             S(s.storage) + "|" + S(s.valNet) + "|" + S(s.ansiOnly) + "\r\n";
    writeText(dir + "/SUBS.DAT", o);
}
void Data::saveSub(int i) {
    if (i < 0 || i >= (int)subs.size()) return;
    Sub& s = subs[i];
    std::string o = "Next=" + S(s.nextId) + "\r\n";
    for (const Msg& m : s.msgs) {
        o += "@MSG " + S(m.id) + "\r\nTitle=" + clean(m.title) + "\r\nFrom=" + clean(m.from) + "\r\nFromNum=" + S(m.fromNum) +
             "\r\nDate=" + S(m.date) + "\r\nAnony=" + S(m.anony) + "\r\nStatus=" + S(m.status) + "\r\n";
        putText(o, m.text);
    }
    writeText(dir + "/MSGS/" + s.key + ".SUB", o);
}
void Data::saveDirs() {
    std::string o = "; key|name|folder|DSL|min age|max files|no uploads|mask|DAR|type\r\n";
    for (const Dir& d : dirs)
        o += clean(d.key) + "|" + clean(d.name) + "|" + clean(d.path) + "|" + S(d.dsl) + "|" + S(d.age) + "|" + S(d.maxFiles) + "|" +
             S((d.mask & MASK_NO_UPLOADS) != 0) + "|" + S(d.mask) + "|" + S(d.dar) + "|" + S(d.type) + "\r\n";
    writeText(dir + "/DIRS.DAT", o);
}
void Data::saveDir(int i) {
    if (i < 0 || i >= (int)dirs.size()) return;
    std::string o;
    for (const FileRec& f : dirs[i].files) {
        std::string ext;
        for (size_t k = 0; k < f.ext.size(); ++k) {
            if (f.ext[k] == '\r' && k + 1 < f.ext.size() && f.ext[k + 1] == '\n') {
                ext += (char)0x14;
                ++k;
            } else if (f.ext[k] != '|' && f.ext[k] != '\n' && f.ext[k] != '\r') ext += f.ext[k];
        }
        o += clean(f.name) + "|" + S((long long)f.size) + "|" + S(f.daten) + "|" + S(f.dls) + "|" + clean(f.by) + "|" + clean(f.date) + "|" +
             clean(f.desc) + "|" + S(f.owner) + "|" + S(f.mask) + "|" + ext + "\r\n";
    }
    writeText(dir + "/" + dirs[i].key + ".DIR", o);
}
void Data::saveGsecs() {
    std::string o = "; key (folder under GFILES)|name|SL|min age|max files|AR\r\n";
    for (const GSection& g : gsecs)
        o += clean(g.key) + "|" + clean(g.name) + "|" + S(g.sl) + "|" + S(g.age) + "|" + S(g.maxFiles) + "|" + S(g.ar) + "\r\n";
    writeText(dir + "/GFILE.DAT", o);
}
void Data::saveVotes() {
    std::string o;
    for (int q = 0; q < (int)votes.size(); ++q) {
        const Vote& v = votes[q];
        if (v.question.empty() || v.answers.empty()) continue;
        o += "Q" + S(q) + "=" + clean(v.question) + "\r\n";
        for (size_t i = 0; i < v.answers.size(); ++i) o += "A=" + clean(v.answers[i]) + "|" + S(i < v.counts.size() ? v.counts[i] : 0) + "\r\n";
    }
    writeText(dir + "/VOTING.DAT", o);
}
void Data::saveMail() {
    std::string o;
    for (const Mail& m : mail) {
        o += "@MAIL " + S(m.id) + "\r\nTitle=" + clean(m.title) + "\r\nFrom=" + clean(m.from) + "\r\nFromNum=" + S(m.fromNum) +
             "\r\nToNum=" + S(m.toNum) + "\r\nDate=" + S(m.date) + "\r\nAnony=" + S(m.anony) + "\r\n";
        putText(o, m.text);
    }
    writeText(dir + "/EMAIL.DAT", o);
}
void Data::saveSmw() {
    std::string o;
    for (const ShortMsg& m : smw) o += S(m.to) + "|" + clean(m.text) + "\r\n";
    writeText(dir + "/SMW.DAT", o);
}
void Data::saveChains() {
    std::string o = "; description|command|SL|AR|flags (1 ANSI, 2 no DOS, 4 no 300, 8 shrink)\r\n";
    for (const Chain& c : chains)
        o += clean(c.desc) + "|" + clean(c.file) + "|" + S(c.sl) + "|" + S(c.ar) + "|" +
             S((c.ansi ? 1 : 0) | (c.noDos ? 2 : 0) | (c.no300 ? 4 : 0) | (c.shrink ? 8 : 0)) + "\r\n";
    writeText(dir + "/CHAINS.DAT", o);
}
void Data::addShortMsg(int to, const std::string& text) {
    if (to < 1) return;
    smw.push_back({to, text});
    saveSmw();
}

// ------------------------------------------------------------------ the day, the logs
void Data::beginDay() {
    // yesterday's numbers go to ZLOG.DAT (newest first), the counters start over
    std::string z = st.date1 + "|" + S(st.callsToday) + "|" + S(st.activeToday) + "|" + S(st.msgsToday) + "|" + S(st.emailToday) + "|" +
                    S(st.fbToday) + "|" + S(st.ulToday) + "\r\n";
    std::string old = readText(dir + "/ZLOG.DAT");
    auto l = lines(old);
    std::string o = z;
    for (size_t i = 0; i < l.size() && i < 96; ++i)
        if (!l[i].empty()) o += l[i] + "\r\n";
    writeText(dir + "/ZLOG.DAT", o);
    st.callsToday = st.msgsToday = st.emailToday = st.fbToday = st.ulToday = st.activeToday = 0;
    st.date3 = st.date2;
    st.date2 = st.date1;
    st.date1 = date();
    saveStatus();
    // the sysop's logs older than yesterday's go, and so does USER.LOG
    std::error_code ec;
    std::string keep1 = logName(0), keep2;
    if (st.date2.size() == 8) keep2 = gfiles() + st.date2.substr(6, 2) + st.date2.substr(0, 2) + st.date2.substr(3, 2) + ".LOG";
    for (auto& e : fs::directory_iterator(fs::u8path(gfiles()), ec)) {
        std::string n = upper(e.path().filename().u8string());
        if (n.size() == 10 && n.substr(6) == ".LOG" && std::all_of(n.begin(), n.begin() + 6, [](char c) { return isdigit((unsigned char)c); })) {
            std::string full = gfiles() + n;
            if (upper(full) != upper(keep1) && upper(full) != upper(keep2)) fs::remove(e.path(), ec);
        }
    }
    fs::remove(fs::u8path(gfiles() + "USER.LOG"), ec);
}
std::vector<std::string> Data::zlog() const { return lines(readText(dir + "/ZLOG.DAT")); }

std::string Data::logName(int daysAgo) const {
    std::time_t t = (std::time_t)(now() - (long long)daysAgo * 86400);
    std::tm tm = *std::localtime(&t);
    char b[32];
    snprintf(b, sizeof b, "%02d%02d%02d.LOG", tm.tm_year % 100, tm.tm_mon + 1, tm.tm_mday);
    return gfiles() + b;
}
void Data::sl1(const std::string& line) {
    std::string l = (logMid ? "\r\n" : "") + line + "\r\n";
    logMid = 0;
    appendText(logName(0), l);
}
void Data::sysoplog(const std::string& line) {
    std::string l = (logMid ? "\r\n" : "") + std::string("   ") + line + "\r\n";
    logMid = 0;
    appendText(logName(0), l);
}
void Data::sysopchar(const std::string& cmd) {
    if (cmd.empty()) return;
    std::string l;
    if (!logMid || logMid + 2 + (int)cmd.size() > 78) {
        l = (logMid ? "\r\n   " : "   ") + cmd;
        logMid = 3 + (int)cmd.size();
    } else {
        l = ", " + cmd;
        logMid += 2 + (int)cmd.size();
    }
    appendText(logName(0), l);
}

// ------------------------------------------------------------------ lookups
int Data::findUser(const std::string& s0) const {
    std::string s = s0;
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s[0] == ' ') s.erase(0, 1);
    if (s.empty()) return 0;
    size_t h = s.rfind(" #");
    if (h != std::string::npos && h + 2 < s.size() && isdigit((unsigned char)s[h + 2])) s = s.substr(h + 2);
    if (std::all_of(s.begin(), s.end(), [](char c) { return isdigit((unsigned char)c); })) {
        int n = (int)num(s);
        return n >= 1 && n <= (int)users.size() && !users[n - 1].deleted ? n : 0;
    }
    std::string u = upper(s);
    for (const User& x : users)
        if (!x.deleted && upper(x.name) == u) return x.num;
    return 0;
}
int Data::activeUsers() const {
    int n = 0;
    for (const User& u : users)
        if (!u.deleted) ++n;
    return n;
}
int Data::waiting(int user) const {
    int n = 0;
    for (const Mail& m : mail)
        if (m.toNum == user) ++n;
    return n;
}

std::vector<GFile> Data::gfileList(const GSection& g) const {
    // GFILES\<section>\INDEX.DAT: one line per file, "NAME.EXT|description|date"; like WWIV, only
    // the files listed there show (A in the section adds the others)
    std::vector<GFile> out;
    for (const std::string& l : lines(readText(gfiles() + g.key + "/INDEX.DAT"))) {
        auto f = split(l, '|');
        if (f.size() >= 2 && !f[0].empty()) out.push_back({upper(f[0]), f[1], f.size() > 2 ? num(f[2]) : 0});
    }
    return out;
}
void Data::saveGfileList(const GSection& g, const std::vector<GFile>& l) {
    std::string o;
    for (const GFile& f : l) o += upper(clean(f.name)) + "|" + clean(f.desc) + "|" + S(f.daten) + "\r\n";
    mkdirs(gfiles() + g.key);
    writeText(gfiles() + g.key + "/INDEX.DAT", o);
}

}  // namespace wwiv
