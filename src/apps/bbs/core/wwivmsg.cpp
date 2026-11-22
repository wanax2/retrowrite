// wwivmsg.cpp - WWIV 4.12's message base and E-mail: the workspace, inmsg (the line editor with
// its ruler and /ES /ESY /ESN /ABT /CLR /RL /TI /LI /C: /SU commands, or the full-screen
// editor), post, the Read:(1-n,^n),? : prompt (scan) with its sysop commands, Q-scan / N-scan,
// E-mail (email, readmail with the Mail {?} : prompt, multi-mail), R:emove, and //MAILR. From
// MSGBASE.C, MSGBASE1.C, MULTMAIL.C and SYSOPF.C. The full-screen editor stands in for the
// external FSED a 1990 sysop would have installed (defaults 9 turns it on).
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include "wwivsess.h"

namespace wwiv {

namespace {
std::string S(long long v) { return std::to_string(v); }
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
    while (!v.empty() && (v.back().empty() || v.back() == "\x1a")) v.pop_back();
    if (!v.empty() && !v.back().empty() && v.back().back() == 26) v.back().pop_back();
    return v;
}
std::string ctimeOf(long long t) {
    std::time_t tt = (std::time_t)t;
    std::string s = std::ctime(&tt);
    if (!s.empty() && s.back() == '\n') s.pop_back();
    return s;
}
// visible length (heart codes take no room)
int vis(const std::string& s) {
    int n = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == 3 && i + 1 < s.size() && isdigit((unsigned char)s[i + 1])) {
            ++i;
            continue;
        }
        ++n;
    }
    return n;
}
size_t byteAt(const std::string& s, int col) {
    int n = 0;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == 3 && i + 1 < s.size() && isdigit((unsigned char)s[i + 1])) {
            i += 2;
            continue;
        }
        if (n == col) return i;
        ++n;
        ++i;
    }
    return s.size();
}
std::vector<std::string> wrapText(const std::string& para, int width) {
    std::vector<std::string> out;
    std::string s = para;
    while (vis(s) > width) {
        size_t lim = byteAt(s, width);
        size_t cut = s.rfind(' ', lim);
        if (cut == std::string::npos || cut == 0) {
            out.push_back(s.substr(0, lim));
            s = s.substr(lim);
        } else {
            out.push_back(s.substr(0, cut));
            s = s.substr(cut + 1);
        }
    }
    out.push_back(s);
    return out;
}
int anonyOf(char c) { return c == 'Y' ? 1 : c == 'D' ? 2 : c == 'F' ? 4 : c == 'R' ? 8 : 0; }
}  // namespace

// ================================================================== the workspace
void Session::loadWorkspace(const std::string& fnx, bool noEdit) {
    std::string b;
    if (fnx.empty()) {
        std::string title;
        auto paras = H.documentLines(title);
        if (title.empty()) {
            nl();
            pl("File not found.");
            nl();
            return;
        }
        for (const std::string& p : paras) b += p + "\r\n";
    } else {
        std::string path = (fnx.find(':') != std::string::npos || fnx[0] == '\\' || fnx[0] == '/') ? fnx : D.dir + "/" + fnx;
        if (!D.exists(path)) {
            nl();
            pl("File not found.");
            nl();
            return;
        }
        b = D.readText(path);
    }
    if (b.empty() || b.back() != 26) b += (char)26;
    D.writeText(workspacePath(), b);
    useWorkspace = noEdit || !okfsed();
    nl();
    pl("File loaded into workspace.");
    nl();
    if (!useWorkspace) pl("Editing will be allowed.");
}

// ================================================================== inmsg
std::string Session::nameLine() { return realNameLine ? thisuser.realName : nam(thisuser, usernum); }

bool Session::inmsg(std::vector<std::string>& out, std::string& title, int& anony, bool needtitle, bool fsedOk) {
    int fsed = fsedOk && okfsed() ? 1 : 0;
    std::string fnx = workspacePath();
    if (useWorkspace) {
        if (!D.exists(fnx)) useWorkspace = false;
        else fsed = 2;
    }
    bool done = false, save = false;
    int setanon = 0;
    realNameLine = false;
    int maxli = thisuser.sl < 45 ? 30 : thisuser.sl < 60 ? 50 : thisuser.sl < 80 ? 60 : 80;
    std::vector<std::string> lin;
    std::string ro;
    nl();
    helpl = 6;
    auto askTitle = [&]() {
        if (okansi()) {
            prt(2, "Title: ");
            mpl(60);
            title = inputl(60);
        } else {
            pl("       (---=----=----=----=----=----=----=----=----=----=----=----)");
            outstr("Title: ");
            title = inputl(60);
        }
    };
    askTitle();
    if (title.empty() && needtitle) {
        pl("Aborted.");
        return false;
    }
    std::vector<std::string> body;
    if (!fsed) {
        pl("Enter message now, max " + S(maxli) + " lines.");
        pl("Enter '/HELP' for help.");
        std::string ruler = "[---=----=----=----=----=----=----=----]----=----=----=----=----=----=----=----]";
        ruler.resize(std::min<size_t>(ruler.size(), thisuser.screenchars));
        pl(ruler);
        while (!done) {
            helpl = 27;
            std::string s;
            inli(s, ro, 160, true);
            bool savel = true;
            auto up = [](std::string x) {
                for (char& c : x) c = (char)toupper((unsigned char)c);
                return x;
            };
            std::string u = up(s);
            if (!s.empty() && s[0] == '/') {
                if (u == "/HELP") {
                    savel = false;
                    printmenu(2);
                }
                if (u == "/LI") {
                    savel = false;
                    prt(5, "With line numbers? ");
                    bool i1 = yn();
                    bool i2 = false;
                    bool nx = false;
                    for (int i = 0; i < (int)lin.size() && !i2; ++i) {
                        if (i1) pl(S(i + 1) + ":");
                        std::string s1 = lin[i];
                        if (!s1.empty() && s1.back() == 1) s1.pop_back();
                        if (!s1.empty() && s1[0] == 2) {
                            s1.erase(0, 1);
                            int i5 = 0;
                            for (char c : s1) i5 += (c == 8 || c == 3) ? -1 : 1;
                            for (int i4 = 0; i4 < (thisuser.screenchars - i5) / 2 && !i2; ++i4) osan(" ", i2, nx);
                        }
                        pla(s1, i2);
                    }
                    nl();
                    pl("Continue...");
                }
                if (u == "/ES" || u == "/S") {
                    save = done = true;
                    savel = false;
                }
                if (u == "/ESY" || u == "/SY") {
                    save = done = true;
                    savel = false;
                    setanon = 1;
                }
                if (u == "/ESN" || u == "/SN") {
                    save = done = true;
                    savel = false;
                    setanon = -1;
                }
                if (u == "/ABT") {
                    done = true;
                    savel = false;
                }
                if (u == "/CLR") {
                    savel = false;
                    lin.clear();
                    pl("Message cleared... Start over...");
                    nl();
                }
                if (u == "/RL") {
                    savel = false;
                    if (!lin.empty()) {
                        lin.pop_back();
                        pl("Replace:");
                    } else pl("Nothing to replace.");
                }
                if (u == "/TI") {
                    savel = false;
                    helpl = 26;
                    askTitle();
                    pl("Continue...");
                    nl();
                }
                std::string s1 = u.substr(0, 3);
                if (s1 == "/C:") s = "\x02" + s.substr(3);
                if (s1 == "/SU" && s.size() > 3 && s[3] == '/' && !lin.empty()) {
                    std::string rest = s.substr(4);
                    size_t sl = rest.find('/');
                    if (sl != std::string::npos) {
                        std::string old = rest.substr(0, sl), nw = rest.substr(sl + 1);
                        std::string& last = lin.back();
                        size_t at = last.find(old);
                        if (!old.empty() && at != std::string::npos && last.size() - old.size() + nw.size() < 161) last.replace(at, old.size(), nw);
                    }
                    pl("Last line:");
                    pl(lin.back());
                    pl("Continue...");
                    savel = false;
                }
            }
            if (savel) {
                lin.push_back(s);
                if ((int)lin.size() == maxli) {
                    nl();
                    pl("-= No more lines =-");
                    pl("/ES to save");
                    nl();
                    lin.pop_back();
                }
            }
        }
        if (lin.empty()) save = false;
        body = lin;
    } else if (fsed == 1) {
        std::vector<ELine> L;
        if (D.exists(fnx)) {
            for (std::string l : splitLines(D.readText(fnx))) {
                bool soft = !l.empty() && l.back() == 1;
                if (soft) l.pop_back();
                for (auto& e : toELines({l}, 79)) L.push_back(e);
                if (soft && !L.empty()) L.back().soft = true;
            }
        }
        save = fullScreen(L, title, maxli, title);
        if (!wfc) topscreen();
        for (const ELine& e : L) body.push_back(e.t + (e.soft ? "\x01" : ""));
        while (!body.empty() && body.back().empty()) body.pop_back();
        if (body.empty()) save = false;
    } else {
        save = D.exists(fnx);
        if (save) {
            pl("Reading in file...");
            body = splitLines(D.readText(fnx));
        }
        useWorkspace = false;
    }
    if (save) {
        switch (anony) {
            case 0: anony = 0; break;
            case 1:   // anony_enable_anony
                if (setanon) anony = setanon == 1 ? AN_SENDER : 0;
                else {
                    prt(5, "Anonymous? ");
                    anony = yn() ? AN_SENDER : 0;
                }
                break;
            case 2: {   // anony_enable_dear_abby
                nl();
                pl("1. " + nam(thisuser, usernum));
                pl("2. Abby");
                pl("3. Problemed Person");
                nl();
                prt(5, "Which? ");
                char chx = onek("\r123");
                anony = chx == '2' ? AN_SENDER_DA : chx == '3' ? AN_SENDER_PP : 0;
                break;
            }
            case 4: anony = AN_SENDER; break;   // anony_force_anony
            case 8:                             // anony_real_name
                realNameLine = true;
                anony = 0;
                break;
            default: anony = 0;
        }
        outstr("Saving...");
        out.clear();
        if (!irt.empty()) {
            out.push_back("RE: " + irt);
            out.push_back("");
            irt.clear();
        }
        for (const std::string& l : body) out.push_back(l);
    } else pl("Aborted.");
    if (fsed) D.removeFile(fnx.c_str());
    charbufferpointer = 0;
    charbuffer.clear();
    return save;
}

// ================================================================== E-mail
int Session::forwardm(int un) {
    // the user the mail ends up with (0: forwarded in a circle - not sent), un if not forwarded
    User ur = readUser(un);
    if (ur.deleted || !ur.forwardusr) return un;
    std::vector<bool> seen(D.users.size() + 2, false);
    seen[std::clamp(un, 0, (int)seen.size() - 1)] = true;
    int cu = ur.forwardusr;
    for (;;) {
        if (cu < 1 || cu > (int)D.users.size()) return 0;
        ur = readUser(cu);
        if (!ur.forwardusr) return cu;
        if (seen[cu]) return 0;
        seen[cu] = true;
        cu = ur.forwardusr;
    }
}
void Session::email(int un, bool forceit, int anony) {
    nl();
    const SlRec& ss = slr();
    int f = forwardm(un);
    if (f != un) {
        nl();
        pl("Mail Forwarded.");
        nl();
        if (f == 0) {
            pl("Forwarded to unknown user.");
            return;
        }
        un = f;
    }
    User ur = readUser(un);
    int w = waiting(un);
    if ((ur.sl == 255 && w > D.cfg.maxWaiting * 5) || (ur.sl != 255 && w > D.cfg.maxWaiting) || w > 200) {
        nl();
        pl("Mailbox full.");
        nl();
        return;
    }
    if (ur.deleted) {
        nl();
        pl("Deleted user.");
        nl();
        return;
    }
    if (!forceit) {
        if (((un == 1 && (fsenttoday >= 5 || thisuser.fsenttoday >= 10)) || (un != 1 && thisuser.etoday >= ss.emails)) && !cs()) {
            nl();
            pl("Too much mail sent today.");
            nl();
            return;
        }
        if ((thisuser.restrict & R_EMAIL) && un != 1) {
            nl();
            pl("You can't send mail.");
            nl();
            return;
        }
    }
    bool an = (ss.ability & AB_READ_EMAIL_ANONY) ? true : !(anony & 0x0f);
    std::string s2 = an ? nam(ur, un) : ">UNKNOWN<";
    pl("E-mailing " + s2);
    int i = (ss.ability & AB_EMAIL_ANONY) ? 1 : 0;
    if (anony & (AN_RECEIVER_PP | AN_RECEIVER_DA)) i = 2;
    if (anony & AN_RECEIVER) i = 1;
    if (i == 1 && (thisuser.restrict & R_ANONY)) i = 0;
    std::vector<std::string> text;
    std::string t;
    if (!inmsg(text, t, i, !forceit, true)) return;
    int a = i;
    if ((anony & 0x0f) == AN_SENDER) a |= AN_RECEIVER;
    if ((anony & 0x0f) == AN_SENDER_DA) a |= AN_RECEIVER_DA;
    if ((anony & 0x0f) == AN_SENDER_PP) a |= AN_RECEIVER_PP;
    Mail m;
    m.id = D.nextMail++;
    m.fromNum = usernum;
    m.toNum = un;
    m.from = nameLine();
    m.title = t;
    m.date = D.now();
    m.anony = a;
    m.text = text;
    D.mail.push_back(m);
    D.saveMail();
    std::string s = "Mail sent to ";
    if (an) {
        s += nam(ur, un);
        sysoplog(s);
    } else {
        sysoplog(s + nam(ur, un));
        s += ">UNKNOWN<";
    }
    if (un == 1) {
        ++D.st.fbToday;
        ++thisuser.feedbacksent;
        ++thisuser.fsenttoday;
        ++fsenttoday;
    } else {
        ++D.st.emailToday;
        ++thisuser.etoday;
        ++thisuser.emailsent;
    }
    D.saveStatus();
    if (!wfc) topscreen();
    pl(s);
}
void Session::imail(int u) {
    int f = forwardm(u);
    if (f != u) {
        pl("Mail forwarded.");
        if (f) u = f;
    }
    bool i = true;
    helpl = 0;
    User ur = readUser(u);
    if (!ur.deleted) {
        prt(5, "E-mail " + nam(ur, u) + "? ");
        if (!yn()) i = false;
    } else i = false;
    if (i) email(u, false, 0);
}

// ================================================================== posts
void Session::deletePost(int sn, int mn) {
    if (sn < 0) return;
    Sub& s = D.subs[sn];
    if (mn > 0 && mn <= (int)s.msgs.size()) {
        s.msgs.erase(s.msgs.begin() + mn - 1);
        D.saveSub(sn);
    }
}
void Session::post() {
    int sn = curlsub();
    if (sn < 0) {
        nl();
        pl("No subs available.");
        nl();
        return;
    }
    Sub& sb = D.subs[sn];
    const SlRec& ss = slr();
    if ((thisuser.restrict & R_POST) || thisuser.posttoday >= ss.posts) {
        nl();
        pl("Too many messages posted today.");
        nl();
        return;
    }
    if (thisuser.sl < sb.postSL) {
        nl();
        pl("You can't post here.");
        nl();
        return;
    }
    int a = anonyOf(sb.anony);
    if (a == 0 && (ss.ability & AB_POST_ANONY)) a = 1;
    if (a == 1 && (thisuser.restrict & R_ANONY)) a = 0;
    if (sb.type) {
        a &= 8;
        if (thisuser.restrict & (R_NET | R_VALIDATE | R_AUTODEL)) {
            nl();
            pl("You can't post on networked sub-boards.");
            nl();
            return;
        }
    }
    std::vector<std::string> text;
    std::string title;
    if (!inmsg(text, title, a, true, true)) return;
    Msg p;
    p.anony = a;
    p.title = title;
    p.from = nameLine();
    p.fromNum = usernum;
    p.id = sb.nextId++;
    p.date = D.now();
    p.text = text;
    if (thisuser.restrict & R_AUTODEL) p.status = ST_DELETE;
    else if (thisuser.restrict & R_VALIDATE) p.status = ST_UNVALIDATED;
    if ((int)sb.msgs.size() >= sb.maxMsgs) {
        int dm = 0;
        for (int i = 1; i <= (int)sb.msgs.size() && !dm; ++i)
            if (!(sb.msgs[i - 1].status & ST_NO_DELETE)) dm = i;
        if (!dm) dm = 1;
        sb.msgs.erase(sb.msgs.begin() + dm - 1);
        deletedFlag = dm;
    }
    sb.msgs.push_back(p);
    D.saveSub(sn);
    ++thisuser.msgpost;
    ++thisuser.posttoday;
    ++D.st.msgsToday;
    D.saveStatus();
    topscreen();
    sysoplog("+" + p.title + " posted on " + sb.name);
    pl("Posted on " + sb.name);
}
void Session::extractOut(const std::vector<std::string>& text, const std::string& head) {
    std::string s1, s2;
    do {
        prt(2, "Save under what filename? ");
        s1 = input(12);
        if (!s1.empty()) {
            s2 = D.gfiles() + s1;
            if (D.exists(s2)) {
                nl();
                pl("Filename already in use.");
                nl();
                prt(2, "O)verwrite, A)ppend, N)ew name, Q)uit? ");
                char ch1 = onek("QOAN");
                switch (ch1) {
                    case 'Q':
                        s2.clear();
                        s1.clear();
                        break;
                    case 'N': s1.clear(); break;
                    case 'A': break;
                    case 'O': D.removeFile(s2.c_str()); break;
                }
                nl();
            }
        } else s2.clear();
    } while (!s2.empty() && s1.empty());
    if (!s1.empty()) {
        std::string o = D.readText(s2);
        if (!o.empty() && o.back() == 26) o.pop_back();
        o += head;
        for (const std::string& l : text) o += l + "\r\n";
        D.writeText(s2, o + "\x1a");
        pl("Message written to: " + s2 + ".");
        if (!incom) {
            // at the keyboard: the message can be a RetroWrite document as well
            prt(5, "Open it as a RetroWrite document too? ");
            if (yn()) {
                std::vector<std::string> paras;
                std::string cur;
                bool cont = false;
                for (std::string l : text) {
                    bool soft = !l.empty() && l.back() == 1;
                    if (soft) l.pop_back();
                    std::string clean;
                    for (size_t i = 0; i < l.size(); ++i) {
                        if (l[i] == 3 && i + 1 < l.size()) {
                            ++i;
                            continue;
                        }
                        if (l[i] == 2 && i == 0) continue;
                        clean += l[i];
                    }
                    cur += (cont && !cur.empty() && cur.back() != ' ' ? " " : "") + clean;
                    cont = soft;
                    if (!soft) {
                        paras.push_back(cur);
                        cur.clear();
                    }
                }
                if (cont) paras.push_back(cur);
                H.newDocument(s1, paras);
            }
        }
    }
}
void Session::readMessage(int sn, int n, bool& next, int& val) {
    Sub& sb = D.subs[sn];
    nl();
    bool abort = false;
    next = false;
    std::string s = S(n) + "/" + S((long long)sb.msgs.size()) + ": ";
    osan(s, abort, next);
    ansic(0);
    Msg p = sb.msgs[n - 1];
    if (p.status & (ST_UNVALIDATED | ST_DELETE)) {
        plan("<<< NOT VALIDATED YET >>>", abort, next);
        if (!lcs()) return;
        val |= 1;
        osan(s, abort, next);
        ansic(0);
    }
    irt = p.title;
    plan(p.title, abort, next);
    if ((p.status & ST_NO_DELETE) && lcs()) plan("||||> Permanent Message", abort, next);
    if (p.status & ST_PENDING_NET) {
        plan("----> Not Network Validated", abort, next);
        val |= 2;
    }
    if (!abort) {
        bool a = lcs() || (slr().ability & AB_READ_POST_ANONY);
        originStr.clear();
        readMessage1(p.from, ctimeOf(p.date), p.text, p.anony & 0x0f, a, next);
        ++thisuser.msgread;
        ++msgreadlogon;
    } else if (express && !next) expressabort = true;
    int& ptr = thisuser.qscnptr[sb.key];
    if (p.id > ptr) ptr = p.id;
}
void Session::scan(int msgnum, int optype, int& nextsub) {
    irt.clear();
    bool done = false, quit = false;
    int val = 0;
    bool realexpress = express;
    int sn = curlsub();
    if (sn < 0) {
        nl();
        pl("No subs available.");
        nl();
        return;
    }
    auto msgs = [&]() -> std::vector<Msg>& { return D.subs[sn].msgs; };
    auto nummsgs = [&]() { return (int)msgs().size(); };
    do {
        tleft(true);
        checkHang();
        switch (optype) {
            case 0: {   // the Read prompt
                std::string s;
                nl();
                if (express) {
                    nl();
                    nl();
                } else {
                    prt(2, "Read:(1-" + S(nummsgs()) + ",^" + S(msgnum) + "),? :");
                    helpl = 16;
                    s = input(3);
                    while (!s.empty() && s[0] == ' ') s.erase(0, 1);
                }
                optype = 0;
                int i = atoi(s.c_str());
                if (s.empty()) {
                    i = msgnum + 1;
                    if (i >= nummsgs() + 1) done = true;
                }
                if (i != 0 && i <= nummsgs() && i >= 1) {
                    optype = 2;
                    msgnum = i;
                } else if (s.size() == 1) {
                    switch (s[0]) {
                        case 'Q':
                            quit = done = true;
                            nextsub = 0;
                            break;
                        case 'B':
                            if (nextsub) {
                                nextsub = 1;
                                done = quit = true;
                            }
                            break;
                        case 'T': optype = 1; break;
                        case 'R': optype = 2; break;
                        case 'A':
                            if (msgnum > 0 && msgnum <= nummsgs()) {
                                const Msg& m = msgs()[msgnum - 1];
                                if (lcs() || (slr().ability & AB_READ_POST_ANONY) || m.anony == 0) email(m.fromNum, false, 0);
                                else email(m.fromNum, false, m.anony);
                            }
                            break;
                        case 'P': irt.clear(); [[fallthrough]];
                        case 'W':
                            deletedFlag = 0;
                            post();
                            if (deletedFlag && deletedFlag <= msgnum) --msgnum;
                            break;
                        case '?': printmenu(lcs() ? 13 : 1); break;
                        case '-':
                            if (msgnum > 1 && msgnum - 1 < nummsgs()) {
                                --msgnum;
                                optype = 2;
                            }
                            break;
                        case 'C': express = true; break;
                        case 'V':
                            if (cs() && msgnum > 0 && msgnum <= nummsgs()) valuser(msgs()[msgnum - 1].fromNum);
                            break;
                        case 'N':
                            if (lcs() && msgnum > 0 && msgnum <= nummsgs()) {
                                msgs()[msgnum - 1].status ^= ST_NO_DELETE;
                                D.saveSub(sn);
                                nl();
                                pl((msgs()[msgnum - 1].status & ST_NO_DELETE) ? "Message will NOT be auto-purged." : "Message CAN now be auto-purged.");
                                nl();
                            }
                            break;
                        case 'X':
                            if (lcs() && msgnum > 0 && msgnum <= nummsgs()) {
                                msgs()[msgnum - 1].status ^= ST_PENDING_NET;
                                D.saveSub(sn);
                                nl();
                                if (msgs()[msgnum - 1].status & ST_PENDING_NET) {
                                    val |= 2;
                                    pl("Will be sent out on net now.");
                                } else pl("Not set for net pending now.");
                                nl();
                            }
                            break;
                        case 'U':
                            if (lcs() && msgnum > 0 && msgnum <= nummsgs()) {
                                msgs()[msgnum - 1].anony = 0;
                                D.saveSub(sn);
                                nl();
                                pl("Message is not anonymous now.");
                            }
                            break;
                        case 'D':
                            if (lcs() && msgnum) {
                                deletePost(sn, msgnum);
                                if (msgnum > 1) --msgnum;
                            }
                            break;
                        case 'E':
                            if (so() && msgnum > 0 && msgnum <= nummsgs()) {
                                const Msg& m = msgs()[msgnum - 1];
                                extractOut(m.text, m.from + "\r\n" + ctimeOf(m.date) + "\r\n");
                            }
                            break;
                        case 'M':
                            if (cs() && msgnum > 0 && msgnum <= nummsgs()) {
                                nl();
                                std::string ss1;
                                do {
                                    prt(2, "Move to which sub? ");
                                    ss1 = mmkey(0);
                                    if (!ss1.empty() && ss1[0] == '?') sublist();
                                } while (!ss1.empty() && ss1[0] == '?');
                                if (ss1.empty()) break;
                                int to = -1;
                                for (int i1 = 0; i1 < (int)usub.size(); ++i1)
                                    if (usub[i1].keys == ss1) to = i1;
                                if (to != -1) {
                                    Msg p = msgs()[msgnum - 1];
                                    deletePost(sn, msgnum);
                                    Sub& ts = D.subs[usub[to].subnum];
                                    p.id = ts.nextId++;
                                    if ((int)ts.msgs.size() >= ts.maxMsgs) {
                                        int i2 = 0;
                                        for (int i1 = 1; i1 <= (int)ts.msgs.size() && !i2; ++i1)
                                            if (!(ts.msgs[i1 - 1].status & ST_NO_DELETE)) i2 = i1;
                                        if (!i2) i2 = 1;
                                        ts.msgs.erase(ts.msgs.begin() + i2 - 1);
                                    }
                                    ts.msgs.push_back(p);
                                    D.saveSub(usub[to].subnum);
                                    nl();
                                    pl("Message moved.");
                                    nl();
                                }
                            }
                            break;
                    }
                } else if (s == "CLS") outchr('\x0c');
                break;
            }
            case 1: {   // titles
                int i = 0;
                bool abort = false;
                if (msgnum >= nummsgs()) abort = true;
                while (!abort && ++i <= 10) {
                    ++msgnum;
                    const Msg& m = msgs()[msgnum - 1];
                    std::string n = S(msgnum);
                    std::string s1 = m.fromNum == usernum ? "[" + n + "]" : "(" + n + ")";
                    std::string s(7, ' ');
                    if (m.id > thisuser.qscnptr[D.subs[sn].key]) s[0] = '*';
                    s = s.substr(0, 7 - s1.size()) + s1 + " " + m.title;
                    pla(s, abort);
                    if (msgnum >= nummsgs()) abort = true;
                }
                optype = 0;
                break;
            }
            case 2: {   // read a message
                bool next = false;
                if (msgnum > 0 && msgnum <= nummsgs()) readMessage(sn, msgnum, next, val);
                ansic(0);
                nl();
                if (next) {
                    ++msgnum;
                    if (msgnum > nummsgs()) done = true;
                    optype = 2;
                } else optype = 0;
                if (expressabort) {
                    if (realexpress) {
                        done = quit = true;
                        nextsub = 0;
                    } else {
                        expressabort = express = false;
                        optype = 0;
                    }
                }
                break;
            }
        }
    } while (!done);
    if (!realexpress) express = expressabort = false;
    if ((val & 1) && lcs() && !express) {
        nl();
        prt(5, "Validate messages here? ");
        if (yn()) {
            for (Msg& m : msgs()) m.status &= ~(ST_UNVALIDATED | ST_DELETE);
            D.saveSub(sn);
        }
    }
    if ((val & 2) && lcs() && !express) {
        nl();
        prt(5, "Network validate here? ");
        if (yn()) {
            int i1 = 0;
            for (Msg& m : msgs())
                if (m.status & ST_PENDING_NET) {
                    ++i1;
                    m.status &= ~ST_PENDING_NET;
                }
            D.saveSub(sn);
            nl();
            pl(S(i1) + " messages sent.");
            nl();
        }
    }
    if (!quit && !express) {
        nl();
        const SlRec& ss = slr();
        if (!(thisuser.restrict & R_POST) && thisuser.posttoday < ss.posts && thisuser.sl >= D.subs[sn].postSL) {
            prt(5, "Post on " + D.subs[sn].name + "? ");
            irt.clear();
            if (yn()) post();
        }
    }
    nl();
}
void Session::qscan(int bn, int& ns) {
    if (hangup) return;
    int nextsub = ns, os = cursub;
    cursub = bn;
    int sn = curlsub();
    if (sn < 0) {
        nl();
        pl("No subs available.");
        nl();
        return;
    }
    Sub& sb = D.subs[sn];
    int& ptr = thisuser.qscnptr[sb.key];
    int n = (int)sb.msgs.size();
    int i = 1;
    while (i <= n && sb.msgs[i - 1].id <= ptr) ++i;
    nl();
    prt(1, "< Q-scan " + sb.name + " " + usub[bn].keys + " - " + S(n) + " msgs >");
    nl();
    if (n > 0 && sb.msgs[n - 1].id <= ptr) ptr = sb.nextId - 1;
    if (n > 0 && i <= n && sb.msgs[i - 1].id > ptr) scan(i, 2, nextsub);
    prt(1, "< " + D.subs[sn].name + " Q-Scan Done >");
    nl();
    cursub = os;
    ns = nextsub;
}
void Session::nscan(int ss) {
    nl();
    int nextsub = 1;
    prt(3, "<< Q-Scan All >>");
    nl();
    for (int i = ss; i < (int)usub.size() && nextsub && !hangup; ++i) {
        const std::string& k = D.subs[usub[i].subnum].key;
        if (!(thisuser.noqscan.count(k) && thisuser.noqscan[k])) qscan(i, nextsub);
        bool abort = false, next = false;
        checka(abort, next);
        if (abort) nextsub = 0;
    }
    nl();
    prt(3, "<< Global Q-Scan Done >>");
    nl();
    nl();
    if (nextsub && (thisuser.sysstatus & SS_NSCAN_FILES) && !D.cfg.noXfer) nscanall();
}
void Session::scan2() {
    int sn = curlsub();
    nl();
    if (sn < 0) {
        pl("No subs available.");
        nl();
        return;
    }
    int n = (int)D.subs[sn].msgs.size();
    pl(S(n) + " msgs on " + D.subs[sn].name);
    if (n == 0) return;
    helpl = 11;
    prt(2, "Start listing at? ");
    std::string s = input(4);
    int i = atoi(s.c_str());
    if (i < 1) i = 0;
    else if (i > n) i = n;
    else --i;
    int i1 = 0;
    if (s == "S") scan(0, 0, i1);
    else if (s != "Q" && s != "N") scan(i, 1, i1);
}

// ================================================================== reading mail
void Session::delmail(int id) {
    for (size_t i = 0; i < D.mail.size(); ++i)
        if (D.mail[i].id == id) {
            D.mail.erase(D.mail.begin() + (long)i);
            D.saveMail();
            mailcheck = true;
            return;
        }
}
void Session::readmail() {
    const SlRec& ss = slr();
    std::vector<int> mloc;
    for (const Mail& m : D.mail)
        if (m.toNum == usernum && mloc.size() < 200) mloc.push_back(m.id);
    int mw = (int)mloc.size();
    if (mw == 0) {
        nl();
        nl();
        pl("You have no mail.");
        nl();
        return;
    }
    auto find = [&](int id) -> Mail* {
        for (Mail& m : D.mail)
            if (m.id == id) return &m;
        return nullptr;
    };
    int curmail = 0;
    if (mw > 1) {
        nl();
        nl();
        pl("You have mail from:");
        nl();
        for (int i = 0; i < mw; ++i) {
            Mail* m = find(mloc[i]);
            std::string s = S(i + 1) + ". ";
            if ((m->anony & 0x0f) == AN_SENDER && !(ss.ability & AB_READ_EMAIL_ANONY)) s += ">UNKNOWN<";
            else s += m->fromNum ? nam(readUser(m->fromNum), m->fromNum) : m->from;
            pl(s);
        }
        nl();
        helpl = 10;
        pl("Hit return, or enter number");
        outstr(":");
        std::string s = input(3);
        if (s == "Q") return;
        int i = atoi(s.c_str());
        curmail = (i && i <= mw) ? i - 1 : 0;
    }
    bool done = false;
    do {
        bool abort = false, next = false, okmail;
        nl();
        nl();
        osan("(" + S(curmail + 1) + "/" + S(mw) + "): ", abort, next);
        next = false;
        ansic(0);
        Mail m;
        Mail* mp = mloc[curmail] < 0 ? nullptr : find(mloc[curmail]);
        if (!mp || mp->toNum != usernum) {
            mloc[curmail] = -1;
            okmail = false;
            pl(">>> MAIL DELETED <<<");
            nl();
            nl();
        } else {
            m = *mp;
            irt = m.title;
            abort = false;
            okmail = true;
            pla(m.title, abort);
            originStr.clear();
            if (!abort) readMessage1(m.from, ctimeOf(m.date), m.text, m.anony & 0x0f, (ss.ability & AB_READ_EMAIL_ANONY) != 0, next);
        }
        bool i2;
        do {
            i2 = true;
            prt(2, "Mail {?} : ");
            helpl = 34;
            char ch;
            if (!okmail) ch = onek("QI?-+G");
            else if (so()) ch = onek("QSRIDAF?-+GZVUEO");
            else if (cs()) ch = onek("QSRIDAF?-+GZVUO");
            else ch = onek("QSRIDAF?+-G");
            auto readNotice = [&]() {
                std::string s = (m.anony & AN_RECEIVER) ? ">UNKNOWN<" : nam(thisuser, usernum);
                return s + " read your mail on " + date();
            };
            auto gone = [&]() {
                delmail(m.id);
                mloc[curmail] = -1;
                if (++curmail >= mw) done = true;
                if (!wfc) topscreen();
            };
            switch (ch) {
                case 'E':
                    if (so() && okmail) extractOut(m.text, m.from + "\r\n" + ctimeOf(m.date) + "\r\n");
                    i2 = false;
                    break;
                case 'Q': done = true; break;
                case 'O':
                    if (cs() && okmail) {
                        nl();
                        prt(2, "Which form letter? ");
                        std::string s = input(4);
                        std::string s1 = "FORM" + s + ".MSG";
                        if (D.exists(D.gfiles() + s1)) {
                            ssm(m.fromNum, readNotice());
                            gone();
                            loadWorkspace(D.gfiles() + s1, true);
                            email(m.fromNum, false, m.anony);
                        } else {
                            nl();
                            pl("File not found.");
                            nl();
                            i2 = false;
                        }
                    }
                    break;
                case 'G': {
                    prt(2, "Go to which (1-" + S(mw) + ") ? ");
                    int n = atoi(input(3).c_str());
                    if (n > 0 && n <= mw) curmail = n - 1;
                    else i2 = false;
                    break;
                }
                case 'I':
                case '+':
                    if (++curmail >= mw) done = true;
                    break;
                case '-':
                    if (curmail) --curmail;
                    break;
                case 'R': break;
                case '?':
                    printmenu(4);
                    i2 = false;
                    break;
                case 'D':
                    if (!okmail) break;
                    if (m.fromNum) ssm(m.fromNum, readNotice());
                    gone();
                    break;
                case 'Z':
                    if (!okmail) break;
                    gone();
                    break;
                case 'F': {
                    if (!okmail) break;
                    nl();
                    nl();
                    prt(2, "Forward to: ");
                    std::string s = input(30);
                    int x = finduser(s);
                    if (x == usernum && !cs()) {
                        x = 0;
                        nl();
                        pl("Can't forward to yourself.");
                        nl();
                    }
                    if (x > 0) {
                        int f = forwardm(x);
                        if (f != x) {
                            nl();
                            pl(f ? "Forwarded from there." : "Can't forward to him.");
                            x = f;
                        }
                    }
                    if (x > 0) {
                        User u = readUser(x);
                        prt(5, "Forward to " + nam(u, x) + "? ");
                        if (!yn()) x = 0;
                    }
                    if (x > 0) {
                        User u = readUser(x);
                        if (Mail* q = find(m.id)) {
                            q->toNum = x;
                            q->text.push_back("");
                            q->text.push_back("Forwarded from: " + nam(thisuser, usernum));
                            D.saveMail();
                        }
                        ssm(m.fromNum, nam(thisuser, usernum) + " forwarded your mail to " + nam(u, x));
                        mloc[curmail] = -1;
                        if (++curmail >= mw) done = true;
                        if (!wfc) topscreen();
                        pl("Forwarded to " + nam(u, x));
                    } else {
                        nl();
                        pl("Unknown user.");
                        nl();
                    }
                    break;
                }
                case 'A':
                case 'S': {
                    if (!okmail) break;
                    long num1 = thisuser.feedbacksent + thisuser.emailsent;
                    email(m.fromNum, false, m.anony);
                    long num2 = thisuser.feedbacksent + thisuser.emailsent;
                    if (ch == 'A') {
                        if (num1 != num2) {
                            ssm(m.fromNum, readNotice());
                            gone();
                        } else {
                            nl();
                            pl("No mail sent.");
                            nl();
                            i2 = false;
                        }
                    } else {
                        if (++curmail >= mw) done = true;
                        if (!wfc) topscreen();
                    }
                    break;
                }
                case 'U':
                case 'V':
                    if (!okmail) break;
                    if (cs() && m.fromNum) {
                        if (ch == 'V') valuser(m.fromNum);
                        else uedit(m.fromNum);
                    }
                    i2 = false;
                    break;
            }
        } while (!i2);
    } while (!done);
}
void Session::removePost() {
    int sn = curlsub();
    if (sn < 0) {
        nl();
        pl("No subs available.");
        nl();
        return;
    }
    Sub& sb = D.subs[sn];
    bool any = false, abort = false;
    nl();
    nl();
    pl("Posts by you on " + sb.name);
    nl();
    for (int i = 1; i <= (int)sb.msgs.size() && !abort; ++i)
        if (sb.msgs[i - 1].fromNum == usernum) {
            any = true;
            pla(S(i) + ": " + sb.msgs[i - 1].title, abort);
        }
    if (!any) {
        pl("None.");
        if (!cs()) return;
    }
    nl();
    prt(2, "Remove which? ");
    int i = atoi(input(3).c_str());
    if (i > 0 && i <= (int)sb.msgs.size()) {
        if (sb.msgs[i - 1].fromNum == usernum || lcs()) {
            sysoplog("-" + sb.msgs[i - 1].title + " removed from " + sb.name);
            deletePost(sn, i);
            nl();
            pl("Message removed.");
            nl();
        }
    }
}

// ================================================================== multi-mail
void Session::multimail(const std::vector<int>& un) {
    nl();
    int i = (slr().ability & AB_EMAIL_ANONY) ? 1 : 0;
    irt = "Multi-Mail";
    std::vector<std::string> text;
    std::string t;
    if (!inmsg(text, t, i, true, true)) return;
    pl("Mail sent to:");
    sysoplog("Multi-Mail to:");
    for (int u : un) {
        User ur = readUser(u);
        int w = waiting(u);
        bool ok = true;
        if ((ur.sl == 255 && w > D.cfg.maxWaiting * 5) || (ur.sl != 255 && w > D.cfg.maxWaiting) || w > 200) {
            pl(nam(ur, u) + "  mailbox full, not sent.");
            ok = false;
        }
        if (ur.deleted) {
            pl("User #" + S(u) + " deleted, not sent.");
            ok = false;
        }
        if (!ok) continue;
        Mail m;
        m.id = D.nextMail++;
        m.fromNum = usernum;
        m.toNum = u;
        m.from = nameLine();
        m.title = t;
        m.date = D.now();
        m.anony = i;
        m.text = text;
        D.mail.push_back(m);
        if (u == 1) {
            ++D.st.fbToday;
            ++thisuser.feedbacksent;
            ++thisuser.fsenttoday;
            ++fsenttoday;
        } else {
            ++D.st.emailToday;
            ++thisuser.etoday;
            ++thisuser.emailsent;
        }
        sysoplog("   " + nam(ur, u));
        pl("   " + nam(ur, u));
    }
    D.saveMail();
    D.saveStatus();
    if (!wfc) topscreen();
}
int Session::oneuser(std::vector<std::string>& mml) {
    std::string s;
    if (!mml.empty()) {
        s = mml.front();
        mml.erase(mml.begin());
        for (char& c : s) c = (char)toupper((unsigned char)c);
    } else {
        prt(2, ">");
        s = input(40);
    }
    if (s.empty()) return -1;
    int un = finduser(s);
    if (un == 0) {
        nl();
        pl("Unknown user.");
        nl();
        return 0;
    }
    if (un < 0) return -1;
    int f = forwardm(un);
    if (f != un) {
        nl();
        pl("Forwarded.");
        nl();
        un = f;
    }
    if (un == 0) {
        nl();
        pl("Unknown user.");
        nl();
        return 0;
    }
    User u = readUser(un);
    int w = waiting(un);
    if ((u.sl == 255 && w > D.cfg.maxWaiting * 5) || (u.sl != 255 && w > D.cfg.maxWaiting) || w > 200) {
        nl();
        pl("Mailbox full.");
        nl();
        return 0;
    }
    if (u.deleted) {
        nl();
        pl("Deleted user.");
        nl();
        return 0;
    }
    pl("     -> " + nam(u, un));
    return un;
}
void Session::addList(std::vector<int>& un, int maxu, bool allowdup, std::vector<std::string>* mml) {
    bool done = false;
    std::vector<std::string> none;
    std::vector<std::string>& list = mml ? *mml : none;
    bool isList = mml != nullptr;
    while (!done && (int)un.size() < maxu) {
        if (isList && list.empty()) break;
        int i = oneuser(list);
        if (i == -1) done = true;
        else if (i) {
            if (!allowdup && std::find(un.begin(), un.end(), i) != un.end()) {
                nl();
                pl("Already in list, not added.");
                nl();
                i = 0;
            }
            if (i) un.push_back(i);
        }
    }
    if ((int)un.size() == maxu) {
        nl();
        pl("List full.");
        nl();
    }
}
void Session::slashE() {
    const SlRec& ss = slr();
    if ((fsenttoday >= 5 || thisuser.fsenttoday >= 10 || thisuser.etoday >= ss.emails) && !cs()) {
        pl("Too much mail sent today.");
        return;
    }
    if (thisuser.restrict & R_EMAIL) {
        pl("You can't send mail.");
        return;
    }
    bool done = false;
    std::vector<int> un;
    const int MAX_LIST = 40;
    do {
        nl();
        nl();
        prt(2, "Multi-Mail: A,M,D,L,E,Q,? : ");
        char ch = onek("QAMDEL?");
        switch (ch) {
            case '?': printmenu(12); break;
            case 'Q': done = true; break;
            case 'A':
                nl();
                pl("Enter names/numbers for users, one per line, max 20.");
                nl();
                helpl = 5;
                addList(un, MAX_LIST, so(), nullptr);
                break;
            case 'M': {
                // the mailing lists: files NAME.MML in the BBS folder, one user per line
                std::vector<std::string> names;
                std::error_code ec;
                for (auto& e : std::filesystem::directory_iterator(std::filesystem::u8path(D.dir), ec)) {
                    std::string n = e.path().filename().u8string();
                    if (n.size() > 4) {
                        std::string ext = n.substr(n.size() - 4);
                        for (char& ch2 : ext) ch2 = (char)toupper((unsigned char)ch2);
                        if (ext == ".MML") names.push_back(n.substr(0, n.size() - 4));
                    }
                }
                if (names.empty()) {
                    nl();
                    pl("No mailing lists available.");
                    nl();
                    break;
                }
                nl();
                pl("Available mailing lists:");
                nl();
                for (const std::string& n : names) pl(n);
                nl();
                prt(2, "Which? ");
                std::string s = input(8);
                std::string path = D.dir + "/" + s + ".MML";
                if (!D.exists(path)) {
                    nl();
                    pl("Unknown mailing list.");
                    nl();
                } else {
                    std::vector<std::string> mml;
                    for (const std::string& l : splitLines(D.readText(path)))
                        if (!l.empty()) mml.push_back(l);
                    addList(un, MAX_LIST, so(), &mml);
                }
                break;
            }
            case 'E':
                if (un.empty()) {
                    nl();
                    pl("Need to specify some users first - use A or M");
                    nl();
                } else {
                    multimail(un);
                    done = true;
                }
                break;
            case 'D':
                if (!un.empty()) {
                    nl();
                    prt(2, "Delete which? ");
                    int i = atoi(input(2).c_str());
                    if (i > 0 && i <= (int)un.size()) un.erase(un.begin() + i - 1);
                }
                break;
            case 'L':
                for (int i = 0; i < (int)un.size(); ++i) pl(S(i + 1) + ". " + nam(readUser(un[i]), un[i]));
                break;
        }
    } while (!done);
}

// ================================================================== //MAILR, WFC M
void Session::mailr() {
    int i = (int)D.mail.size() - 1;
    char c = ' ';
    while (i >= 0 && c != 'Q') {
        if (i >= (int)D.mail.size()) {
            --i;
            continue;
        }
        Mail m = D.mail[i];
        if (m.toNum != 0) {
            do {
                pl("To   : " + nam(readUser(m.toNum), m.toNum));
                pl("Title: " + m.title);
                originStr.clear();
                bool next = false;
                readMessage1(m.from, ctimeOf(m.date), m.text, m.anony & 0x0f, true, next);
                prt(2, "R,D,Q,<space>  : ");
                if (next) c = ' ';
                else c = onek("QRD ");
                if (c == 'D') delmail(m.id);
                nl();
                nl();
            } while (c == 'R');
        }
        --i;
    }
}

// ================================================================== the full-screen editor
std::vector<ELine> Session::toELines(const std::vector<std::string>& paras, int width) {
    std::vector<ELine> L;
    for (const std::string& p : paras) {
        auto w = wrapText(p, width);
        for (size_t i = 0; i < w.size(); ++i) L.push_back({w[i], i + 1 < w.size()});
    }
    if (L.empty()) L.push_back({"", false});
    return L;
}
std::vector<std::string> Session::fromELines(const std::vector<ELine>& L) {
    std::vector<std::string> out;
    std::string cur;
    bool cont = false;
    for (const ELine& l : L) {
        if (cont) cur += (cur.empty() || l.t.empty() ? "" : " ") + l.t;
        else cur = l.t;
        if (l.soft) cont = true;
        else {
            out.push_back(cur);
            cur.clear();
            cont = false;
        }
    }
    if (cont) out.push_back(cur);
    return out;
}
bool Session::externalEdit(std::vector<std::string>& paras, std::string& title, int maxLines, const std::string& heading) {
    if (!okansi()) {
        nl();
        pl("You can't use that full screen editor.");
        nl();
        return false;
    }
    std::vector<ELine> L = toELines(paras, 79);
    bool ok = fullScreen(L, title, maxLines, heading);
    if (ok) paras = fromELines(L);
    if (!wfc) topscreen();
    return ok;
}
int Session::fsKey() {
    fsedKeys = true;
    int c;
    try {
        c = getkey();
    } catch (...) {
        fsedKeys = false;
        throw;
    }
    fsedKeys = false;
    if (c == 27 && !lastcon) {
        // the rest of an ANSI cursor key from the caller (ESC [ A ...); a lone Esc stays Esc
        auto next = [&](int wait) -> int {
            long long until = B.ms + wait;
            while (B.inq.empty()) {
                if (B.ms >= until) return -1;
                yieldB();
            }
            if (B.inq.front().local) return -1;
            int x = B.inq.front().c;
            B.inq.pop_front();
            return x;
        };
        int d = next(250);
        if (d != '[' && d != 'O') {
            if (d >= 0) B.inq.push_front({d, false});
            return 27;
        }
        std::string n;
        for (int k = 0; k < 6; ++k) {
            int e = next(250);
            if (e < 0) return 27;
            if (isdigit(e) || e == ';') {
                n += (char)e;
                continue;
            }
            switch (e) {
                case 'A': return E_UP;
                case 'B': return E_DOWN;
                case 'C': return E_RIGHT;
                case 'D': return E_LEFT;
                case 'H': return E_HOME;
                case 'F':
                case 'K': return E_END;
                case '~': {
                    int v = atoi(n.c_str());
                    return v == 1 || v == 7 ? E_HOME : v == 4 || v == 8 ? E_END : v == 5 ? E_PGUP : v == 6 ? E_PGDN : v == 3 ? E_DEL : v == 2 ? E_INS : 0;
                }
                default: return 0;
            }
        }
        return 0;
    }
    return c;
}

namespace {
// lines longer than width move their last words down (into the next line of the paragraph, or
// a new line); the caret follows its text
void reflow(std::vector<ELine>& L, int r, int width, int& cr, int& cc) {
    while (r < (int)L.size()) {
        std::string& t = L[r].t;
        if (vis(t) <= width) break;
        size_t lim = byteAt(t, width);
        size_t cut = t.rfind(' ', lim);
        std::string head, tail;
        size_t tailAt;
        if (cut == std::string::npos || cut == 0) {
            head = t.substr(0, lim);
            tail = t.substr(lim);
            tailAt = lim;
        } else {
            head = t.substr(0, cut);
            tail = t.substr(cut + 1);
            tailAt = cut + 1;
        }
        bool caretHere = cr == r && cc > (int)head.size();
        int off = caretHere ? std::max(0, cc - (int)tailAt) : 0;
        if (L[r].soft && r + 1 < (int)L.size()) {
            if (cr == r + 1) cc += (int)tail.size() + (tail.empty() ? 0 : 1);
            L[r + 1].t = tail + (tail.empty() || L[r + 1].t.empty() ? "" : " ") + L[r + 1].t;
        } else {
            if (cr > r) ++cr;
            ELine n;
            n.t = tail;
            n.soft = L[r].soft;
            L.insert(L.begin() + r + 1, n);
            L[r].soft = true;
        }
        L[r].t = head;
        if (caretHere) {
            cr = r + 1;
            cc = off;
        }
        ++r;
    }
}
}  // namespace

bool Session::fullScreen(std::vector<ELine>& L, std::string& title, int maxLines, const std::string& heading) {
    if (L.empty()) L.push_back({"", false});
    const int W = std::min(79, thisuser.screenchars - 1);
    int h = usingModem > 0 ? thisuser.screenlines : defscreenbottom + 1 - topline;
    h = std::clamp(h, 8, 25);
    int top0 = 4, rows = h - top0;   // text rows top0 .. h-1, the last row is the status line
    int top = 0, r = (int)L.size() - 1, c = (int)L[r].t.size(), goal = -1;
    bool full = true;
    auto gotoxy = [&](int x, int y) { outstr("\x1b[" + S(y) + ";" + S(x) + "H"); };
    auto drawLine = [&](int i) {
        int row = top0 + (i - top);
        gotoxy(1, row);
        ansic(0);
        if (i < (int)L.size()) outstr(L[i].t);
        ansic(0);
        outstr("\x1b[K");
    };
    auto frame = [&]() {
        outstr("\x1b[2J\x1b[H");
        std::string head = " WWIV Full-Screen Editor \xb3 " + heading;
        head.resize(79, ' ');
        prt(4, head);
        gotoxy(1, 2);
        outstr("\x03" "1 Esc\x03" "0=menu  \x03" "1^Y\x03" "0=delete line  \x03" "1^P\x03" "0+digit=colour  \x03" "1Arrows PgUp PgDn Home End\x03" "0");
        gotoxy(1, 3);
        std::string ruler;
        for (int i = 1; i <= W; ++i) ruler += i % 10 == 0 ? (char)('0' + (i / 10) % 10) : i % 5 == 0 ? '+' : '-';
        prt(7, ruler);
        for (int i = top; i < top + rows - 1; ++i) drawLine(i);
    };
    auto statusLine = [&](const std::string& msg) {
        gotoxy(1, h);
        if (!msg.empty()) outstr(msg);
        else
            outstr("\x03" "1 Line \x03" "2" + S(r + 1) + "\x03" "1 of \x03" "2" + S((long long)L.size()) + "\x03" "1   Col \x03" "2" +
                   S(vis(L[r].t.substr(0, c)) + 1) + "\x03" "1   Max \x03" "2" + S(maxLines) + "\x03" "1 lines\x03" "0");
        ansic(0);
        outstr("\x1b[K");
    };
    bool saved = false;
    for (;;) {
        r = std::clamp(r, 0, (int)L.size() - 1);
        c = std::clamp(c, 0, (int)L[r].t.size());
        if (r < top) {
            top = r;
            full = true;
        }
        if (r >= top + rows - 1) {
            top = r - (rows - 2);
            full = true;
        }
        if (full) {
            frame();
            full = false;
        }
        statusLine("");
        gotoxy(1 + vis(L[r].t.substr(0, c)), top0 + (r - top));
        int k = fsKey();
        int vr = r;
        if (k == 27) {
            statusLine(std::string("\x03" "1 (\x03" "2S\x03" "1)ave, (\x03" "2A\x03" "1)bort, (\x03" "2C\x03" "1)ontinue, (\x03" "2T\x03" "1)itle") +
                       (!incom ? ", (\x03" "2L\x03" "1)oad document" : "") + " : \x03" "0");
            int m = fsKey();
            m = m < 256 ? toupper(m) : m;
            if (m == 'S') {
                saved = true;
                break;
            }
            if (m == 'A') {
                statusLine("\x03" "1 Abort and lose the text? (Y/N) \x03" "0");
                int y = fsKey();
                if (y < 256 && toupper(y) == 'Y') break;
            } else if (m == 'T') {
                statusLine("\x03" "1 Title: \x03" "0");
                std::string t = inputl(60);
                if (!t.empty()) title = t;
                full = true;
            } else if (m == 'L' && !incom) {
                std::string dt;
                auto paras = H.documentLines(dt);
                if (!dt.empty()) {
                    auto add = toELines(paras, W);
                    if (L.size() == 1 && L[0].t.empty()) L.clear();
                    for (auto& e : add)
                        if ((int)L.size() < maxLines) L.push_back(e);
                    if (L.empty()) L.push_back({"", false});
                    r = (int)L.size() - 1;
                    c = (int)L[r].t.size();
                }
                full = true;
            }
            continue;
        }
        switch (k) {
            case E_UP:
            case 5:   // ^E
                if (goal < 0) goal = vis(L[r].t.substr(0, c));
                if (r > 0) {
                    --r;
                    c = (int)byteAt(L[r].t, goal);
                }
                continue;
            case E_DOWN:
            case 24:  // ^X
                if (goal < 0) goal = vis(L[r].t.substr(0, c));
                if (r + 1 < (int)L.size()) {
                    ++r;
                    c = (int)byteAt(L[r].t, goal);
                }
                continue;
            case E_PGUP:
            case 18:  // ^R
                if (goal < 0) goal = vis(L[r].t.substr(0, c));
                r = std::max(0, r - (rows - 2));
                c = (int)byteAt(L[r].t, goal);
                continue;
            case E_PGDN:
                if (goal < 0) goal = vis(L[r].t.substr(0, c));
                r = std::min((int)L.size() - 1, r + (rows - 2));
                c = (int)byteAt(L[r].t, goal);
                continue;
            default: break;
        }
        goal = -1;
        if (k == E_LEFT || k == 19) {   // ^S
            if (c > 0) {
                --c;
                if (c > 0 && L[r].t[c - 1] == 3 && isdigit((unsigned char)L[r].t[c])) --c;
            } else if (r > 0) {
                --r;
                c = (int)L[r].t.size();
            }
            continue;
        }
        if (k == E_RIGHT || k == 4) {   // ^D
            if (c < (int)L[r].t.size()) {
                if (L[r].t[c] == 3 && c + 1 < (int)L[r].t.size()) c += 2;
                else ++c;
            } else if (r + 1 < (int)L.size()) {
                ++r;
                c = 0;
            }
            continue;
        }
        if (k == E_HOME || k == 1) {
            c = 0;
            continue;
        }
        if (k == E_END || k == 6) {
            c = (int)L[r].t.size();
            continue;
        }
        if (k == 25) {   // ^Y
            if (L.size() > 1) {
                L.erase(L.begin() + r);
                if (r >= (int)L.size()) r = (int)L.size() - 1;
            } else L[0] = {"", false};
            c = 0;
            full = true;
            continue;
        }
        if (k == '\r') {
            if ((int)L.size() >= maxLines) {
                statusLine("\x03" "6 No more lines (" + S(maxLines) + "). Esc S saves.\x03" "0");
                fsKey();
                continue;
            }
            ELine n;
            n.t = L[r].t.substr(c);
            n.soft = L[r].soft;
            L[r].t.resize(c);
            L[r].soft = false;
            L.insert(L.begin() + r + 1, n);
            ++r;
            c = 0;
            full = true;
            continue;
        }
        if (k == 8) {
            if (c > 0) {
                int n = (c >= 2 && L[r].t[c - 2] == 3 && isdigit((unsigned char)L[r].t[c - 1])) ? 2 : 1;
                L[r].t.erase(c - n, n);
                c -= n;
                drawLine(r);
            } else if (r > 0) {   // join with the line above
                int pc = (int)L[r - 1].t.size();
                L[r - 1].t += L[r].t;
                L[r - 1].soft = L[r].soft;
                L.erase(L.begin() + r);
                --r;
                c = pc;
                reflow(L, r, W, r, c);
                full = true;
            }
            continue;
        }
        if (k == E_DEL || k == 7) {   // Del / ^G
            if (c < (int)L[r].t.size()) {
                int n = (L[r].t[c] == 3 && c + 1 < (int)L[r].t.size()) ? 2 : 1;
                L[r].t.erase(c, n);
                drawLine(r);
            } else if (r + 1 < (int)L.size()) {
                L[r].t += L[r + 1].t;
                L[r].soft = L[r + 1].soft;
                L.erase(L.begin() + r + 1);
                reflow(L, r, W, r, c);
                full = true;
            }
            continue;
        }
        std::string ins;
        if (k == 16) {   // ^P digit: a colour
            int d = fsKey();
            if (d < '0' || d > '7') continue;
            ins = std::string("\x03") + (char)d;
        } else if (k >= 32 && k < 256) ins = std::string(1, (char)k);
        else continue;
        L[r].t.insert(c, ins);
        c += (int)ins.size();
        if (vis(L[r].t) > W) {
            if ((int)L.size() >= maxLines && !L[r].soft) {
                L[r].t.erase(c - ins.size(), ins.size());
                c -= (int)ins.size();
                statusLine("\x03" "6 No more lines. Esc S saves.\x03" "0");
                fsKey();
                continue;
            }
            size_t before = L.size();
            reflow(L, r, W, r, c);
            if (L.size() != before) full = true;
            else
                for (int i = vr; i < std::min((int)L.size(), top + rows - 1); ++i) drawLine(i);
            continue;
        }
        drawLine(r);
    }
    outstr("\x1b[2J\x1b[H");
    return saved;
}

}  // namespace wwiv
