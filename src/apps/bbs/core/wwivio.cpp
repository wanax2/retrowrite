// wwivio.cpp - the bottom of WWIV 4.12: the coroutine the board runs on, the local screen it
// writes (BIOS-style: out1ch, the protected lines at the top, scrolling), outchr / outstr with
// heart codes, ANSI, pausing and the caller's copy, the input routines (getkey with its
// inactivity time-out, input1, inli with word wrap, mmkey, yn / ny / onek), the sysop's keys
// (skey), the top of the screen (topscreen / tleft), chat (chat1 and two-way chat), F1's
// validation window, and the text-file and menu printer (read_message1, printfile, printmenu).
// From CONIO.C, COM.C, BBSUTL.C, BBSUTL1.C, UTILITY.C and MSGBASE.C.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include "wwivsess.h"
#include "xfer.h"

namespace wwiv {

namespace {
std::string S(long long v) { return std::to_string(v); }
}  // namespace

// ================================================================== the coroutine
Bbs::Bbs(Data& d, Host& h) : D(d), H(h) {}
Bbs::~Bbs() { stop(); }
void Bbs::resume() {
    std::unique_lock<std::mutex> l(mu);
    myTurn = true;
    cv.notify_all();
    cv.wait(l, [this] { return !myTurn; });
}
void Bbs::yield() {
    std::unique_lock<std::mutex> l(mu);
    if (stopping) throw Stop{};
    myTurn = false;
    cv.notify_all();
    cv.wait(l, [this] { return myTurn; });
    if (stopping) throw Stop{};
}
void Bbs::body() {
    {
        std::unique_lock<std::mutex> l(mu);
        cv.wait(l, [this] { return myTurn; });
    }
    try {
        if (!stopping) s->main();
    } catch (Stop&) {
    } catch (std::exception& e) {
        ended = e.what();
    }
    std::unique_lock<std::mutex> l(mu);
    finished = true;
    run = false;
    myTurn = false;
    cv.notify_all();
}
void Bbs::start() {
    stop();
    inq.clear();
    ended.clear();
    s = std::make_unique<Session>(*this);
    stopping = finished = false;
    run = true;
    th = std::thread([this] { body(); });
    resume();
    if (finished && th.joinable()) th.join();
}
void Bbs::stop() {
    if (th.joinable()) {
        if (!finished) {
            stopping = true;
            resume();
        }
        th.join();
    }
    run = false;
}
void Bbs::tick(int dms) {
    ms += dms;
    if (!run) {
        if (th.joinable() && finished) th.join();
        return;
    }
    resume();
    if (finished && th.joinable()) th.join();
}
void Bbs::input(int c, bool local) {
    if (!run) return;
    inq.push_back({c, local});
    resume();
    if (finished && th.joinable()) th.join();
}
const uint16_t* Bbs::cells() const {
    static uint16_t blank[25 * 80] = {};
    return s ? &s->scr[0][0] : blank;
}
int Bbs::curX() const { return s ? s->cx : 0; }
int Bbs::curY() const { return s ? s->cy : 0; }
bool Bbs::online() const { return s && run && s->useron; }
bool Bbs::remote() const { return s && run && s->incom; }
bool Bbs::inTransfer() const { return s && run && s->inXfer; }
bool Bbs::atWfc() const { return s && run && s->atWfc(); }

// ================================================================== the session
Session::Session(Bbs& b) : B(b), D(b.D), H(b.H) {
    for (auto& r : scr)
        for (auto& c : r) c = 0x0720;
    for (auto& r : side0) r[0] = 0;
    for (auto& r : side1) r[0] = 0;
}

void Session::flushRemote() {
    if (!rbuf.empty()) {
        if (outcom) H.out(rbuf);
        rbuf.clear();
    }
    if (capturing && !globalCapture.empty()) {
        D.appendText(D.gfiles() + "GLOBAL.TXT", globalCapture);
        globalCapture.clear();
    }
}
void Session::yieldB() {
    flushRemote();
    sinceYield = 0;
    B.yield();
}
void Session::sleepMs(int ms) {
    long long until = B.ms + ms;
    while (B.ms < until) yieldB();
}

// ================================================================== the local screen
void Session::scrollUp(int t, int b, int l) {
    // BIOS function 6: l = 0 clears the window; the new lines get the current attribute
    uint16_t blank = (uint16_t)(' ' | (curatr << 8));
    if (t > b) return;
    if (l <= 0 || l > b - t) {
        for (int y = t; y <= b; ++y)
            for (int x = 0; x < 80; ++x) scr[y][x] = blank;
        return;
    }
    for (int y = t; y <= b - l; ++y)
        for (int x = 0; x < 80; ++x) scr[y][x] = scr[y + l][x];
    for (int y = b - l + 1; y <= b; ++y)
        for (int x = 0; x < 80; ++x) scr[y][x] = blank;
}
void Session::movecsr(int x, int y) {
    if (x < 0) x = 0;
    if (x > 79) x = 79;
    if (y < 0) y = 0;
    y += topline;
    if (y > screenbottom) y = screenbottom;
    cx = x;
    cy = y;
}
void Session::lf() {
    if (cy == screenbottom) scrollUp(topline, screenbottom, 1);
    else ++cy;
}
void Session::clrscrb() {
    scrollUp(topline, screenbottom, 0);
    movecsr(0, 0);
    linesListed = 0;
}
void Session::bsLocal() {
    if (cx == 0) {
        if (cy != topline) {
            cx = 79;
            --cy;
        }
    } else --cx;
}
void Session::out1chx(unsigned char ch) {
    scr[cy][cx] = (uint16_t)(ch | (curatr << 8));
    ++cx;
    if (cx == 80) {
        cx = 0;
        if (cy == screenbottom) scrollUp(topline, screenbottom, 1);
        else ++cy;
    }
}
void Session::out1ch(unsigned char ch) {
    if (ch > 31) out1chx(ch);
    else if (ch == 13) cr();
    else if (ch == 10) lf();
    else if (ch == 12) clrscrb();
    else if (ch == 8) bsLocal();
    else if (ch == 7) {
        if (!outcom) H.beep(220);
    }
}
void Session::outs(const std::string& s) {
    for (unsigned char c : s) out1ch(c);
}

void Session::setProtect(int l) {
    if (l != topline) {
        if (l > topline) {
            if (wherey() + topline - l < 0) {
                // the cursor is in the lines about to be protected: scroll the text down
                int n = l - topline;
                for (int y = screenbottom; y >= topline; --y)
                    for (int x = 0; x < 80; ++x) scr[y][x] = y - n >= topline ? scr[y - n][x] : (uint16_t)0x0720;
                movecsr(wherex(), wherey() + l - topline);
            } else oldy += topline - l;
        } else {
            scrollUp(l, topline - 1, 0);
            oldy += topline - l;
        }
    }
    topline = l;
    screenlinest = usingModem > 0 ? thisuser.screenlines : defscreenbottom + 1 - topline;
}
void Session::savescreen(ScreenSave& s) {
    memcpy(s.s, scr, sizeof scr);
    s.x = wherex();
    s.y = wherey();
    s.top = topline;
    s.atr = curatr;
}
void Session::restorescreen(const ScreenSave& s) {
    memcpy(scr, s.s, sizeof scr);
    topline = s.top;
    curatr = s.atr;
    movecsr(s.x, s.y);
}
void Session::makewindow(int x, int y, int xlen, int ylen) {
    if (xlen > 80) xlen = 80;
    if (ylen > screenbottom + 1 - topline) ylen = screenbottom + 1 - topline;
    if (x + xlen > 80) x = 80 - xlen;
    if (y + ylen > screenbottom + 1) y = screenbottom + 1 - ylen;
    int xx = wherex(), yy = wherey();
    std::string s(xlen, (char)196);
    s[0] = (char)218;
    s[xlen - 1] = (char)191;
    movecsr(x, y);
    outs(s);
    s[0] = (char)192;
    s[xlen - 1] = (char)217;
    movecsr(x, y + ylen - 1);
    outs(s);
    s.assign(xlen, ' ');
    s[0] = (char)179;
    s[xlen - 1] = (char)179;
    for (int i = 1; i < ylen - 1; ++i) {
        movecsr(x, i + y);
        outs(s);
    }
    movecsr(xx, yy);
}
int Session::getchd() {
    // the local keyboard only (the sysop's window, Log on?)
    for (;;) {
        for (size_t i = 0; i < B.inq.size(); ++i)
            if (B.inq[i].local) {
                int c = B.inq[i].c;
                B.inq.erase(B.inq.begin() + (long)i);
                return c;
            }
        yieldB();
    }
}
bool Session::localWaiting() {
    for (const In& i : B.inq)
        if (i.local) return true;
    return false;
}
void Session::editline(std::string& s, int len, int status, int& rc, const std::string& ss) {
    int oldatr = curatr, ecx = wherex(), ecy = wherey();
    s.resize(len, ' ');
    curatr = 0x70;
    outs(s);
    movecsr(ecx, ecy);
    bool done = false, insert = false;
    int pos = 0;
    do {
        int ch = getchd();
        if (ch >= K_EXT) {
            switch (ch - K_EXT) {
                case 59: done = true; rc = DONE; break;
                case SC_HOME: pos = 0; movecsr(ecx, ecy); break;
                case SC_END: pos = len; movecsr(ecx + pos, ecy); break;
                case SC_RIGHT:
                    if (pos < len) {
                        ++pos;
                        movecsr(ecx + pos, ecy);
                    }
                    break;
                case SC_LEFT:
                    if (pos > 0) {
                        --pos;
                        movecsr(ecx + pos, ecy);
                    }
                    break;
                case SC_UP:
                case 15: done = true; rc = PREV; break;
                case SC_DOWN: done = true; rc = NEXT; break;
                case SC_INS:
                    if (status != SET) insert = !insert;
                    break;
                case SC_DEL:
                    if (status != SET) {
                        s.erase(pos, 1);
                        s += ' ';
                        movecsr(ecx, ecy);
                        outs(s);
                        movecsr(ecx + pos, ecy);
                    }
                    break;
            }
        } else if (ch > 31) {
            if (status == UPPER_ONLY) ch = toupper(ch);
            if (status == SET) {
                ch = toupper(ch);
                if (ch != ' ') {
                    bool i1 = true;
                    for (int i = 0; i < len; ++i)
                        if (i < (int)ss.size() && ch == ss[i] && i1) {
                            i1 = false;
                            pos = i;
                            movecsr(ecx + pos, ecy);
                            ch = s[pos] == ' ' ? ss[pos] : ' ';
                        }
                    if (i1) ch = pos < (int)ss.size() ? ss[pos] : ' ';
                }
            }
            if (pos < len && (status == ALL || status == UPPER_ONLY || status == SET || (status == NUM_ONLY && ((ch >= '0' && ch <= '9') || ch == ' ')))) {
                if (insert) {
                    s.insert(s.begin() + pos, (char)ch);
                    s.resize(len);
                    ++pos;
                    movecsr(ecx, ecy);
                    outs(s);
                    movecsr(ecx + pos, ecy);
                } else {
                    s[pos++] = (char)ch;
                    out1ch((unsigned char)ch);
                }
            }
        } else {
            switch (ch) {
                case 13:
                case 9: done = true; rc = NEXT; break;
                case 27: done = true; rc = DONE; break;
                case 8:
                    if (pos > 0) {
                        if (insert) {
                            s.erase(pos - 1, 1);
                            s += ' ';
                            --pos;
                            movecsr(ecx, ecy);
                            outs(s);
                            movecsr(ecx + pos, ecy);
                        } else {
                            --pos;
                            movecsr(ecx + pos, ecy);
                        }
                    }
                    break;
            }
        }
    } while (!done);
    movecsr(ecx, ecy);
    curatr = oldatr;
    outs(s);
    movecsr(ecx, ecy);
}
void Session::prWait(bool on) {
    if (on) {
        if (okansi()) {
            int i = curatr;
            setc((thisuser.sysstatus & SS_COLOR) ? thisuser.colors[3] : thisuser.bwcolors[3]);
            outstr("[WAIT]\x1b[6D");
            setc(i);
        } else outstr("[WAIT]");
    } else {
        if (okansi()) outstr("      \x1b[6D");
        else
            for (int i = 0; i < 6; ++i) backspace();
    }
}

// ================================================================== output
std::string Session::makeansi(int attr) {
    static const char* temp = "04261537";
    std::string s;
    auto addto = [&](int i) {
        s += s.empty() ? "\x1b[" : ";";
        s += S(i);
    };
    int catr = curatr;
    if (attr != catr) {
        if ((catr & 0x88) ^ (attr & 0x88)) {
            addto(0);
            addto(30 + temp[attr & 0x07] - '0');
            addto(40 + temp[(attr & 0x70) >> 4] - '0');
            catr = attr & 0x77;
        }
        if ((catr & 0x07) != (attr & 0x07)) addto(30 + temp[attr & 0x07] - '0');
        if ((catr & 0x70) != (attr & 0x70)) addto(40 + temp[(attr & 0x70) >> 4] - '0');
        if ((catr & 0x08) ^ (attr & 0x08)) addto(1);
        if ((catr & 0x80) ^ (attr & 0x80)) {
            if (checkcomp("Mac")) addto(4);
            else {
                if (checkcomp("Ami")) addto(3);
                addto(5);
            }
        }
    }
    if (!s.empty()) s += "m";
    if (!okansi()) s.clear();
    return s;
}
void Session::executeAnsi() {
    static const char* clrlst = "04261537";
    if (ansistr.size() < 2 || ansistr[1] != '[') {
        ansistr.clear();
        return;
    }
    int args[10] = {0};
    int argptr = 0;
    char cmd = ansistr.back();
    std::string body = ansistr.substr(2, ansistr.size() - 3);
    std::string temp;
    for (char c : body) {
        if (c == ';') {
            if (argptr < 10) args[argptr++] = atoi(temp.c_str());
            temp.clear();
        } else temp += c;
    }
    if (!temp.empty() && argptr < 10) args[argptr++] = atoi(temp.c_str());
    if (cmd >= 'A' && cmd <= 'D' && !args[0]) args[0] = 1;
    switch (cmd) {
        case 'f':
        case 'H': movecsr(args[1] - 1, args[0] - 1); break;
        case 'A': movecsr(wherex(), wherey() - args[0]); break;
        case 'B': movecsr(wherex(), wherey() + args[0]); break;
        case 'C': movecsr(wherex() + args[0], wherey()); break;
        case 'D': movecsr(wherex() - args[0], wherey()); break;
        case 's':
            oldx = wherex();
            oldy = wherey();
            break;
        case 'u': movecsr(oldx, oldy); break;
        case 'J':
            if (args[0] == 2) clrscrb();
            break;
        case 'k':
        case 'K':
            for (int x = cx; x < 80; ++x) scr[cy][x] = (uint16_t)(' ' | (curatr << 8));
            break;
        case 'm':
            if (!argptr) {
                argptr = 1;
                args[0] = 0;
            }
            for (int i = 0; i < argptr; ++i) switch (args[i]) {
                    case 0: curatr = 0x07; break;
                    case 1: curatr |= 0x08; break;
                    case 4: break;
                    case 5: curatr |= 0x80; break;
                    case 7: {
                        int p = curatr & 0x77;
                        curatr = (curatr & 0x88) | ((p << 4) & 0x70) | (p >> 4);
                        break;
                    }
                    case 8: curatr = 0; break;
                    default:
                        if (args[i] >= 30 && args[i] <= 37) curatr = (curatr & 0xf8) | (clrlst[args[i] - 30] - '0');
                        else if (args[i] >= 40 && args[i] <= 47) curatr = (curatr & 0x8f) | ((clrlst[args[i] - 40] - '0') << 4);
                }
            break;
    }
    ansistr.clear();
}
void Session::outchr(unsigned char c) {
    if (changeColor) {
        changeColor = false;
        if (c >= '0' && c <= '7') ansic(c - '0');
        return;
    }
    if (c == 3) {
        changeColor = true;
        return;
    }
    if (c == 10 && !endofline.empty()) {
        std::string e = endofline;
        endofline.clear();
        outstr(e);
    }
    if (capturing && echo) globalCapture += (char)c;
    if (outcom && c != 9) rbuf += echo ? (char)c : 'X';
    if (!ansistr.empty()) {
        ansistr += (char)c;
        if (((c < '0' || c > '9') && c != '[' && c != ';') || ansistr[1] != '[' || ansistr.size() > 75) executeAnsi();
    } else if (c == 27) ansistr = "\x1b";
    else if (c == 9) {
        int i1 = wherex();
        for (int i = i1; i < ((i1 / 8) + 1) * 8; ++i) outchr(32);
    } else if (echo || lecho) {
        out1ch(c);
        if (c == 10) {
            ++linesListed;
            if ((thisuser.sysstatus & SS_PAUSE) && linesListed >= screenlinest - 1) {
                pausescr();
                linesListed = 0;
            }
        }
    } else out1ch('X');
    // let the caller (and the sysop's keys) catch up now and then, the way a modem did
    if (++sinceYield > 1500 || rbuf.size() > 1024) {
        flushRemote();
        while (outcom && H.pending() > 8192 && !hangup && H.carrier()) yieldB();
        if (sinceYield > 1500) yieldB();
    }
}
void Session::outstr(const std::string& s) {
    checkhangup();
    if (hangup) return;
    for (unsigned char c : s) outchr(c);
}
void Session::nl() {
    if (!endofline.empty()) {
        std::string e = endofline;
        endofline.clear();
        outstr(e);
    }
    outstr("\r\n");
}
void Session::pl(const std::string& s) {
    outstr(s);
    nl();
}
void Session::backspace() {
    bool i = echo;
    echo = true;
    outstr("\b \b");
    echo = i;
}
void Session::setc(int attr) { outstr(makeansi(attr)); }
void Session::pausescr() {
    if (okansi()) {
        int i = curatr;
        setc((thisuser.sysstatus & SS_COLOR) ? thisuser.colors[3] : thisuser.bwcolors[3]);
        outstr("[PAUSE]\x1b[7D");
        setc(i);
        getkey();
        outstr("       \x1b[7D");
    } else {
        outstr("[PAUSE]");
        getkey();
        for (int i = 0; i < 7; ++i) backspace();
    }
}
void Session::ansic(int n) {
    int c = (thisuser.sysstatus & SS_COLOR) ? thisuser.colors[n] : thisuser.bwcolors[n];
    if (c == curatr) return;
    outstr(makeansi(c));
    endofline = makeansi((thisuser.sysstatus & SS_COLOR) ? thisuser.colors[0] : thisuser.bwcolors[0]);
}
void Session::prt(int i, const std::string& s) {
    ansic(i);
    outstr(s);
    ansic(0);
}
void Session::mpl(int i) {
    if (okansi()) {
        ansic(4);
        for (int i1 = 0; i1 < i; ++i1) outchr(' ');
        outstr("\x1b[" + S(i) + "D");
    }
}

// ================================================================== input
void Session::checkhangup() {
    if (!hangup && usingModem > 0 && !H.carrier()) {
        hangup = true;
        if (useron) sysoplog("Hung Up.");
    }
}
bool Session::empty() {
    while (!B.inq.empty() && !B.inq.front().local && !incom) B.inq.pop_front();   // the line is off (F3)
    if (!B.inq.empty()) return false;
    if (charbufferpointer && charbufferpointer < charbuffer.size()) return false;
    return true;
}
int Session::inkey() {
    int ch = 0;
    if (charbufferpointer) {
        if (charbufferpointer >= charbuffer.size()) {
            charbufferpointer = 0;
            charbuffer.clear();
        } else return (unsigned char)charbuffer[charbufferpointer++];
    }
    if (B.inq.empty()) return 0;
    In in = B.inq.front();
    B.inq.pop_front();
    if (in.local) {
        lastcon = true;
        if (in.c >= K_EXT) {
            int scan = in.c - K_EXT;
            if (fsedKeys) switch (scan) {
                    case SC_UP: return E_UP;
                    case SC_DOWN: return E_DOWN;
                    case SC_LEFT: return E_LEFT;
                    case SC_RIGHT: return E_RIGHT;
                    case SC_HOME: return E_HOME;
                    case SC_END: return E_END;
                    case SC_PGUP: return E_PGUP;
                    case SC_PGDN: return E_PGDN;
                    case SC_INS: return E_INS;
                    case SC_DEL: return E_DEL;
                }
            skey(scan);
            ch = (scan == 68 || scan == 103) ? 2 : 0;
        } else ch = in.c & 0xff;
        lastKeyMs = B.ms;
    } else {
        if (!incom) return 0;
        ch = in.c & andwith;
        lastcon = false;
        if (ch == 27 && !B.inq.empty() && !B.inq.front().local && B.inq.front().c == '[') {
            // a late cursor-position report (ESC [ row ; col R) from check_ansi: swallow it
            size_t i = 1;
            while (i < B.inq.size() && !B.inq[i].local &&
                   (isdigit(B.inq[i].c) || B.inq[i].c == ';')) i++;
            if (i > 1 && i < B.inq.size() && !B.inq[i].local && B.inq[i].c == 'R') {
                B.inq.erase(B.inq.begin(), B.inq.begin() + i + 1);
                return 0;
            }
        }
    }
    skey1(ch);
    return ch;
}
void Session::skey1(int& ch) {
    int c = ch;
    if (c == 127) c = 8;
    if (okskey) switch (c) {
            case 1:
            case 4:
            case 6:
                if (okmacro && !charbufferpointer) {
                    int m = c == 1 ? 2 : c == 4 ? 0 : 1;
                    charbuffer = thisuser.macros[m];
                    c = charbuffer.empty() ? 0 : (unsigned char)charbuffer[0];
                    if (c) charbufferpointer = 1;
                }
                break;
            case 15:
                if (helpl && !ihelp && !chatting && echo) {
                    ihelp = true;
                    printHelp(helpl);
                    ihelp = false;
                }
                break;
            case 20:
                if (echo) ptime();
                break;
            case 18:
                if (echo) reprint();
                break;
        }
    ch = c;
}
Session::SavedLine Session::savel() {
    SavedLine l;
    l.atr = curatr;
    l.eol = endofline;
    for (int i = 0; i < wherex(); ++i) l.cells.push_back(scr[cy][i]);
    return l;
}
void Session::restorel(const SavedLine& l) {
    if (wherex()) nl();
    for (uint16_t c : l.cells) {
        setc(c >> 8);
        outchr((unsigned char)(c & 0xff));
    }
    setc(l.atr);
    endofline = l.eol;
}
void Session::ptime() {
    SavedLine l = savel();
    ansic(0);
    nl();
    nl();
    std::time_t t = (std::time_t)D.now();
    std::string s = std::ctime(&t);
    if (!s.empty() && s.back() == '\n') s.pop_back();
    pl(s);
    if (useron) {
        pl("Time on   = " + ctim(timer() - timeon));
        pl("Time left = " + ctim(nsl()));
    }
    nl();
    restorel(l);
}
void Session::reprint() {
    std::string a = ansistr;
    ansistr.clear();
    SavedLine l = savel();
    nl();
    restorel(l);
    ansistr = a;
}
void Session::printHelp(int n) {
    SavedLine l = savel();
    ansic(0);
    outstr("\x0c");
    std::string sec = menuSection("HELP.MSG", n);
    if (!sec.empty()) {
        bool abort = false, next = false;
        showText(sec, abort, next, true);
    }
    restorel(l);
}
int Session::getkey() {
    bool beepyet = false;
    long long start = B.ms;
    long long tv = so() ? 600000 : 180000;
    linesListed = 0;
    int ch;
    do {
        while (empty() && !hangup) {
            long long dd = B.ms - start;
            if (dd > tv / 2 && !beepyet) {
                beepyet = true;
                outchr(7);
            }
            if (dd > tv) {
                nl();
                outstr("Call back later when you are there.");
                nl();
                hangup = true;
            }
            checkhangup();
            if (!hangup && empty()) yieldB();
        }
        checkHang();
        ch = inkey();
        checkHang();
    } while (!ch);
    if (checkit && ch > 127) {
        checkit = false;
        andwith = 0x7f;
        ch &= 0x7f;
    }
    return ch;
}
void Session::input1(std::string& s, int maxlen, bool lc, bool crend) {
    s.clear();
    bool done = false;
    while (!done) {
        int ch = getkey();
        if (ch > 31) {
            if ((int)s.size() < maxlen) {
                if (!lc) ch = toupper(ch);
                s += (char)ch;
                outchr((unsigned char)ch);
            }
        } else switch (ch) {
                case 14:
                case 13:
                    done = echo = true;
                    if (crend) nl();
                    break;
                case 8:
                    if (!s.empty()) {
                        s.pop_back();
                        backspace();
                    }
                    break;
                case 21:
                case 24:
                    while (!s.empty()) {
                        s.pop_back();
                        backspace();
                    }
                    break;
            }
    }
}
std::string Session::input(int len) {
    std::string s;
    input1(s, len, false, true);
    return s;
}
std::string Session::inputl(int len) {
    std::string s;
    input1(s, len, true, true);
    return s;
}
bool Session::yn() {
    int ch = 0;
    ansic(1);
    while ((ch = toupper(getkey())) != 'Y' && ch != 'N' && ch != 13)
        ;
    outstr(ch == 'Y' ? "Yes" : "No");
    nl();
    return ch == 'Y';
}
bool Session::ny() {
    int ch = 0;
    ansic(1);
    while ((ch = toupper(getkey())) != 'Y' && ch != 'N' && ch != 13)
        ;
    outstr(ch == 'N' ? "No" : "Yes");
    nl();
    return ch == 'Y' || ch == 13;
}
char Session::onek(const std::string& s) {
    int ch;
    for (;;) {
        ch = getkey();
        if (ch < 256) ch = toupper(ch);
        if (ch && ch < 256 && s.find((char)ch) != std::string::npos) break;
    }
    outchr((unsigned char)ch);
    nl();
    return (char)ch;
}
std::string Session::mmkey(int dl) {
    for (;;) {
        int ch;
        do {
            ch = getkey();
        } while ((ch < ' ' && ch != 13) || ch > 126);
        ch = toupper(ch);
        outchr((unsigned char)ch);
        std::string cmd1 = ch == 13 ? "" : std::string(1, (char)ch);
        const std::string& keys = dl == 1 ? dcd : dl == 2 ? odc : dc;
        bool p = ch != 13 && keys.find((char)ch) != std::string::npos;
        if (p) {
            do {
                ch = getkey();
            } while ((ch < ' ' && ch != 13 && ch != 8) || ch > 126);
            ch = toupper(ch);
            if (ch == 13) {
                nl();
                return cmd1;
            } else if (ch == 8) {
                backspace();
            } else {
                cmd1 += (char)ch;
                outchr((unsigned char)ch);
                if (ch == '/') return input(50);
                nl();
                return cmd1;
            }
        } else {
            nl();
            return cmd1;
        }
    }
}
void Session::inli(std::string& s, std::string& rollover, int maxlen, bool crend) {
    bool cm = chatting;
    int begx = wherex();
    if (!rollover.empty()) {
        if (charbufferpointer) {
            std::string s1 = rollover + charbuffer.substr(std::min(charbufferpointer, charbuffer.size()));
            charbuffer = " " + s1;
        } else charbuffer = " " + rollover;
        charbufferpointer = 1;
        rollover.clear();
    }
    std::string b;   // the line, with ^C colour codes and ^N backspaces
    auto at = [&](int i) -> int { return i >= 0 && i < (int)b.size() ? (unsigned char)b[i] : 0; };
    bool done = false;
    int ch = 0;
    int sc = thisuser.screenchars;
    do {
        ch = getkey();
        if (twoColor) ansic(lastcon ? 1 : 0);
        if (cm && !chatting) ch = 13;
        if (ch >= 32) {
            if (wherex() < sc - 1 && (int)b.size() < maxlen) {
                b += (char)ch;
                outchr((unsigned char)ch);
                if (wherex() == sc - 1) done = true;
            } else if (wherex() >= sc - 1) done = true;
        } else switch (ch) {
                case 7:
                    if (chatting && outcom) rbuf += '\x07';
                    break;
                case 13: done = true; break;
                case 8:
                    if (!b.empty()) {
                        int cp = (int)b.size();
                        if (at(cp - 2) == 3) {
                            b.resize(cp - 2);
                            ansic(0);
                        } else if (at(cp - 1) == 8) {
                            b.pop_back();
                            outchr(32);
                        } else {
                            b.pop_back();
                            backspace();
                        }
                    }
                    break;
                case 24:
                    while (wherex() > begx) {
                        backspace();
                        b.clear();
                    }
                    ansic(0);
                    break;
                case 23:
                    if (!b.empty()) {
                        do {
                            int cp = (int)b.size();
                            if (at(cp - 2) == 3) {
                                b.resize(cp - 2);
                                ansic(0);
                            } else if (at(cp - 1) == 8) {
                                b.pop_back();
                                outchr(32);
                            } else {
                                b.pop_back();
                                backspace();
                            }
                        } while (!b.empty() && at((int)b.size() - 1) != 32 && at((int)b.size() - 1) != 8 && at((int)b.size() - 2) != 3);
                    }
                    break;
                case 14:
                    if (wherex() && (int)b.size() < maxlen) {
                        outchr(8);
                        b += (char)8;
                    }
                    break;
                case 16:
                    if ((int)b.size() < maxlen - 1) {
                        int c2 = getkey();
                        if (c2 >= '0' && c2 <= '7') {
                            b += (char)3;
                            b += (char)c2;
                            ansic(c2 - '0');
                        }
                    }
                    break;
                case 9: {
                    int i = 5 - ((int)b.size() % 5);
                    if ((int)b.size() + i < maxlen && wherex() + i < sc) {
                        i = 5 - ((wherex() + 1) % 5);
                        for (int i1 = 0; i1 < i; ++i1) {
                            b += ' ';
                            outchr(32);
                        }
                    }
                    break;
                }
            }
    } while (!done);
    if (ch != 13) {
        int cp = (int)b.size();
        int i = cp - 1;
        while ((i > 0 && at(i) != 32 && at(i) != 8) || at(i - 1) == 3) --i;
        if (i > wherex() / 2 && i != cp - 1) {
            int i1 = cp - i - 1;
            for (int k = 0; k < i1; ++k) outchr(8);
            for (int k = 0; k < i1; ++k) outchr(32);
            rollover = b.substr(cp - i1);
            b.resize(cp - i1);
        }
        b += (char)1;
    }
    s = b;
    if (crend) nl();
}
void Session::checka(bool& abort, bool& next) {
    while (!empty() && !abort && !hangup) {
        checkhangup();
        int ch = inkey();
        linesListed = 0;
        switch (ch) {
            case 14:
                next = true;
                abort = true;
                break;
            case 3:
            case 32:
            case 24: abort = true; break;
            case 'P':
            case 'p':
            case 19: getkey(); break;
        }
    }
}
void Session::pla(const std::string& s, bool& abort) {
    bool next = false;
    checkhangup();
    if (hangup) abort = true;
    checka(abort, next);
    for (size_t i = 0; i < s.size() && !abort; ++i) {
        outchr((unsigned char)s[i]);
        checka(abort, next);
    }
    if (!abort) nl();
}
void Session::plan(const std::string& s, bool& abort, bool& next) {
    checkhangup();
    if (hangup) abort = true;
    checka(abort, next);
    for (size_t i = 0; i < s.size() && !abort; ++i) {
        outchr((unsigned char)s[i]);
        checka(abort, next);
    }
    if (!abort) nl();
}
void Session::osan(const std::string& s, bool& abort, bool& next) {
    checkhangup();
    if (hangup) abort = true;
    checka(abort, next);
    for (size_t i = 0; i < s.size() && !abort; ++i) {
        outchr((unsigned char)s[i]);
        checka(abort, next);
    }
}

// ================================================================== the sysop's keys
void Session::skey(int ch) {
    if (!okskey) return;
    if (ch >= 104 && ch <= 113) {
        setAutoval(ch - 104);
        return;
    }
    switch (ch) {
        case 59: valCurUser(); break;   // F1
        case 60:                         // F2
            if (++topdata == 3) topdata = 0;
            topscreen();
            break;
        case 61:                         // F3
            if (usingModem > 0) {
                incom = !incom;
                tleft(false);
            }
            break;
        case 62:                         // F4
            chatcall = false;
            H.paging(false);
            topscreen();
            break;
        case 63:                         // F5
            hangup = true;
            H.hangup();
            break;
        case 64:                         // F6
            sysopAlert = !sysopAlert;
            tleft(false);
            break;
        case 65:                         // F7
            thisuser.extratime -= 5.0 * 60.0;
            tleft(false);
            break;
        case 66:                         // F8
            thisuser.extratime += 5.0 * 60.0;
            tleft(false);
            break;
        case 67:                         // F9
            if (realsl != 255) {
                if (thisuser.sl != 255) thisuser.sl = 255;
                else thisuser.sl = realsl;
                int i = realsl;
                changedsl();
                realsl = i;
                tleft(false);
            }
            break;
        case 68:                         // F10
            if (!chatting) chat1("", D.cfg.twoWay);
            else chatting = false;
            break;
        case 71:                         // Home
            if (chatting) chatFile = !chatFile;
            break;
        case 88: {                       // Shift-F5
            int i1 = (rand() % 20) + 10;
            for (int i = 0; i < i1; ++i) outchr((unsigned char)(rand() % 256));
            hangup = true;
            H.hangup();
            break;
        }
        case 98:                         // Ctrl-F5
            nl();
            pl("Call back later when you are there.");
            nl();
            hangup = true;
            H.hangup();
            break;
        case 103:                        // Ctrl-F10
            if (!chatting) chat1("", false);
            else chatting = false;
            break;
        case 84:                         // Shift-F1
            capturing = !capturing;
            if (!capturing) flushRemote();
            tleft(false);
            break;
        case 93:                         // Shift-F10
            H.dropToDos();
            break;
    }
}
void Session::setAutoval(int n) {
    const AutoVal& v = D.cfg.autoval[n];
    thisuser.sl = v.sl;
    thisuser.dsl = v.dsl;
    thisuser.ar = v.ar;
    thisuser.dar = v.dar;
    thisuser.restrict = v.restrict;
    changedsl();
}
void Session::valCurUser() {
    prWait(true);
    thisuser.sl = realsl;
    ScreenSave ss;
    savescreen(ss);
    curatr = 7;
    int wx = 15, wy = 4;
    makewindow(wx, wy, 50, 7);
    std::string sl = S(thisuser.sl), dsl = S(thisuser.dsl), exempt = S(thisuser.exempt), sysopsub = S(thisuser.sysopsub);
    std::string ar(16, ' '), dar(16, ' '), rst(16, ' ');
    for (int i = 0; i < 16; ++i) {
        if (thisuser.ar & (1u << i)) ar[i] = (char)('A' + i);
        if (thisuser.dar & (1u << i)) dar[i] = (char)('A' + i);
        if (thisuser.restrict & (1u << i)) rst[i] = kRestrictString[i];
    }
    auto put = [&](int x, int y, const std::string& t) {
        movecsr(x, y);
        outs(t);
    };
    put(wx + 2, wy + 1, "SL  : " + sl);
    put(wx + 26, wy + 1, "AR  : " + ar);
    put(wx + 2, wy + 2, "DSL : " + dsl);
    put(wx + 26, wy + 2, "DAR : " + dar);
    put(wx + 2, wy + 3, "EXMT: " + exempt);
    put(wx + 26, wy + 3, "RSTR: " + rst);
    put(wx + 2, wy + 4, "SYSOPSUB: " + sysopsub);
    put(wx + 2, wy + 5, "NOTE: " + thisuser.note);
    int cp = 0, rc = NEXT;
    bool done = false;
    auto num = [&](std::string& v) {
        int n = atoi(v.c_str());
        v = S(n);
        char b[8];
        snprintf(b, sizeof b, "%-3s", v.c_str());
        outs(b);
        return n;
    };
    auto bits = [](const std::string& v) {
        unsigned r = 0;
        for (int i = 0; i < 16 && i < (int)v.size(); ++i)
            if (v[i] != ' ') r |= 1u << i;
        return r;
    };
    while (!done) {
        switch (cp) {
            case 0:
                movecsr(wx + 8, wy + 1);
                editline(sl, 3, NUM_ONLY, rc, "");
                thisuser.sl = std::clamp(num(sl), 0, 255);
                break;
            case 1:
                movecsr(wx + 32, wy + 1);
                editline(ar, 16, SET, rc, "ABCDEFGHIJKLMNOP");
                thisuser.ar = bits(ar);
                break;
            case 2:
                movecsr(wx + 8, wy + 2);
                editline(dsl, 3, NUM_ONLY, rc, "");
                thisuser.dsl = std::clamp(num(dsl), 0, 255);
                break;
            case 3:
                movecsr(wx + 32, wy + 2);
                editline(dar, 16, SET, rc, "ABCDEFGHIJKLMNOP");
                thisuser.dar = bits(dar);
                break;
            case 4:
                movecsr(wx + 8, wy + 3);
                editline(exempt, 3, NUM_ONLY, rc, "");
                thisuser.exempt = std::clamp(num(exempt), 0, 255);
                break;
            case 5:
                movecsr(wx + 32, wy + 3);
                editline(rst, 16, SET, rc, kRestrictString);
                thisuser.restrict = bits(rst);
                break;
            case 6:
                movecsr(wx + 12, wy + 4);
                editline(sysopsub, 3, NUM_ONLY, rc, "");
                thisuser.sysopsub = std::clamp(num(sysopsub), 0, 255);
                break;
            case 7: {
                movecsr(wx + 8, wy + 5);
                std::string n = thisuser.note;
                editline(n, 40, ALL, rc, "");
                while (!n.empty() && n.back() == ' ') n.pop_back();
                thisuser.note = n;
                break;
            }
        }
        switch (rc) {
            case DONE: done = true; break;
            case NEXT: cp = (cp + 1) % 8; break;
            case PREV:
                if (--cp == -1) cp = 7;
                break;
        }
    }
    restorescreen(ss);
    changedsl();
    prWait(false);
}

// ================================================================== the top of the screen
void Session::tleft(bool x) {
    if (B.pcb || B.flavor) {
        if (x && useron && nsl() == 0.0) {
            outstr("\r\nTime expired.\r\n");
            hangup = true;
        }
        return;
    }
    int ccx = wherex(), ccy = wherey(), ctl = topline, cc = curatr;
    curatr = 0x0e;
    topline = 0;
    double nsln = nsl();
    int ln = (chatcall && topdata == 2) ? 5 : 4;
    std::string bar13(13, (char)205), bar10(10, (char)205), bar7(7, (char)205), bar5(5, (char)205), bar9(9, (char)205);
    if (topdata) {
        movecsr(6, ln);
        outs(usingModem > 0 && !incom ? "Comm Disabled" : bar13);
        movecsr(24, ln);
        outs(realsl != 255 && thisuser.sl == 255 ? "Temp Sysop" : bar10);
        movecsr(41, ln);
        outs(capturing ? "Capture" : bar7);
        movecsr(55, ln);
        outs(sysopAlert ? "Alert" : bar5);
        movecsr(65, ln);
        outs(sysop1() ? "Available" : bar9);
    }
    char tl[40];
    switch (topdata) {
        case 1:
            if (useron) {
                movecsr(18, 3);
                snprintf(tl, sizeof tl, "T-%6.2f", nsln / 60.0);
                outs(tl);
            }
            break;
        case 2:
            movecsr(64, 3);
            if (useron) snprintf(tl, sizeof tl, "T-%6.2f", nsln / 60.0);
            else snprintf(tl, sizeof tl, "%s", thisuser.pw.c_str());
            outs(tl);
            break;
    }
    topline = ctl;
    curatr = cc;
    movecsr(ccx, ccy);
    if (x && useron && nsln == 0.0) {
        outstr("\r\nTime expired.\r\n");
        hangup = true;
    }
}
void Session::topscreen() {
    if (B.pcb) {  // PCBoard: its status lines at the bottom instead
        pcbStatus();
        return;
    }
    if (B.flavor) {  // the other programs: one status line at the bottom
        flStatus();
        return;
    }
    switch (topdata) {
        case 0: setProtect(0); break;
        case 1: setProtect(5); break;
        case 2:
            if (chatcall) setProtect(6);
            else {
                if (topline == 6) setProtect(0);
                setProtect(5);
            }
            break;
    }
    int ccx = wherex(), ccy = wherey(), ctl = topline, cc = curatr;
    curatr = 0x0e;
    topline = 0;
    std::string sl(80, (char)205);
    char ol[400];
    auto line = [&](int y) {
        movecsr(0, y);
        outs(ol);
    };
    switch (topdata) {
        case 0: break;
        case 1: {
            snprintf(ol, sizeof ol, "%-50s  Activity for %8s:      ", D.cfg.systemName.c_str(), D.st.date1.c_str());
            line(0);
            snprintf(ol, sizeof ol, "Users: %4d       Total Calls: %5lld      Calls Today: %4d    Posted      :%3d ", D.activeUsers(), D.st.callernum,
                     D.st.callsToday, D.st.msgsToday);
            line(1);
            snprintf(ol, sizeof ol, "%-36s      %-4d min   /  %2d%%    E-mail sent :%3d ", nam(thisuser, usernum).c_str(), D.st.activeToday,
                     10 * D.st.activeToday / 144, D.st.emailToday);
            line(2);
            snprintf(ol, sizeof ol, "SL=%3d   DL=%3d               FW=%3d      Uploaded:%2d files    Feedback    :%3d ", thisuser.sl, thisuser.dsl, fwaiting(),
                     D.st.ulToday, D.st.fbToday);
            line(3);
            break;
        }
        case 2: {
            std::string ar(16, ' '), dar(16, ' '), rst(16, ' ');
            for (int i = 0; i < 16; ++i) {
                if (thisuser.ar & (1u << i)) ar[i] = (char)('A' + i);
                if (thisuser.dar & (1u << i)) dar[i] = (char)('A' + i);
                if (thisuser.restrict & (1u << i)) rst[i] = kRestrictString[i];
            }
            char lo[40];
            if (thisuser.laston != date()) snprintf(lo, sizeof lo, "%s", thisuser.laston.c_str());
            else snprintf(lo, sizeof lo, "Today:%2d", thisuser.ontoday);
            snprintf(ol, sizeof ol, "%-36s W=%2d UL=%4d/%6lld SL=%3d LO=%5d PO=%4d", nam(thisuser, usernum).c_str(), waiting(usernum), thisuser.uploaded,
                     thisuser.uk, thisuser.sl, thisuser.logons, thisuser.msgpost);
            line(0);
            long to = (long)((thisuser.timeon + (useron ? timer() - timeon : 0)) / 60.0);
            snprintf(ol, sizeof ol, "%-20s %12s  %-6s DL=%4d/%6lld DL=%3d TO=%5ld ES=%4d", thisuser.realName.c_str(), thisuser.phone.c_str(),
                     thisuser.callsign.c_str(), thisuser.downloaded, thisuser.dk, thisuser.dsl, to, thisuser.emailsent);
            line(1);
            snprintf(ol, sizeof ol, "ARs=%-16s/%-16s R=%-16s EX=%3d %-8s FS=%4d", ar.c_str(), dar.c_str(), rst.c_str(), thisuser.exempt, lo,
                     thisuser.feedbacksent);
            line(2);
            snprintf(ol, sizeof ol, "%-40s %c %2d %-17s          FW= %3d", thisuser.note.c_str(), thisuser.sex ? thisuser.sex : ' ', thisuser.age(),
                     kComputers[std::clamp(thisuser.comp, 0, kNumComputers - 1)], fwaiting());
            line(3);
            if (chatcall) {
                movecsr(0, 4);
                outs(chatreason);
            }
            break;
        }
    }
    if (ctl != 0) {
        movecsr(0, ctl - 1);
        outs(sl);
    }
    topline = ctl;
    movecsr(ccx, ccy);
    curatr = cc;
    tleft(false);
}

// ================================================================== chat
void Session::twoWayChat(std::string& s, std::string& rollover, int maxlen, bool crend) {
    bool cm = chatting;
    int begx = wherex();
    if (!rollover.empty()) {
        if (charbufferpointer) {
            std::string s1 = rollover + charbuffer.substr(std::min(charbufferpointer, charbuffer.size()));
            charbuffer = " " + s1;
        } else charbuffer = " " + rollover;
        charbufferpointer = 1;
        rollover.clear();
    }
    auto go = [&](int y, int x) { outstr("\x1b[" + S(y) + ";" + S(x) + "H"); };
    auto S0 = [&](int i) -> char* { return side0[std::clamp(i, 0, 11)]; };
    auto S1 = [&](int i) -> char* { return side1[std::clamp(i, 0, 11)]; };
    auto c0 = [&](int i) -> int { return i >= 0 ? (unsigned char)S0(wherey())[i] : 0; };
    auto c1 = [&](int i) -> int { return i >= 0 ? (unsigned char)S1(wherey() - 13)[i] : 0; };
    int sc = thisuser.screenchars;
    bool done = false;
    int side = 0;
    int ch = 0;
    do {
        ch = getkey();
        if (lastcon) {
            if (wherey() == 11) {
                go(12, 1);
                ansic(3);
                std::string s2(sc, (char)205);
                std::string temp1 = "\x03" "4 Two Way Chat \x03" "3";
                int cnt = (sc - (int)temp1.size()) / 2;
                s2.replace(cnt + 1, temp1.size(), temp1);
                s2.resize(sc);
                outstr(s2);
                for (int cntr = 1; cntr < 12; ++cntr) {
                    go(cntr, 1);
                    if (cntr >= 0 && cntr < 5) {
                        ansic(1);
                        outstr(S0(cntr + 6));
                    }
                    outstr("\x1b[K");
                }
                go(5, 1);
            } else if (wherey() > 11) {
                tx2 = wherex() + 1;
                ty2 = wherey() + 1;
                go(ty1, tx1);
            }
            side = 0;
            ansic(1);
        } else {
            if (wherey() >= 23) {
                for (int cntr = 13; cntr < 25; ++cntr) {
                    go(cntr, 1);
                    if (cntr >= 13 && cntr < 17) {
                        ansic(5);
                        outstr(S1(cntr - 7));
                    }
                    outstr("\x1b[K");
                }
                go(17, 1);
            } else if (wherey() < 12 && side == 0) {
                tx1 = wherex() + 1;
                ty1 = wherey() + 1;
                go(ty2, tx2);
            }
            side = 1;
            ansic(5);
        }
        if (cm && !chatting) ch = 13;
        if (ch >= 32) {
            int& cp = side == 0 ? cp0 : cp1;
            if (wherex() < sc - 1 && cp < maxlen) {
                if (side == 0) {
                    if (wherey() < 11) {
                        S0(wherey())[cp++] = (char)ch;
                        S0(wherey())[cp] = 0;
                        outchr((unsigned char)ch);
                    } else {
                        S0(wherey())[cp++] = (char)ch;
                        S0(wherey())[cp] = 0;
                        for (int cntr = 0; cntr < 12; ++cntr) {
                            go(cntr, 1);
                            if (cntr >= 0 && cntr < 6) {
                                ansic(1);
                                outstr(S0(cntr + 6));
                                ty1 = wherey() + 1;
                                tx1 = wherex() + 1;
                            }
                            outstr("\x1b[K");
                        }
                        go(ty1, tx1);
                    }
                } else {
                    if (wherey() < 23) {
                        S1(wherey() - 13)[cp++] = (char)ch;
                        S1(wherey() - 13)[cp] = 0;
                        outchr((unsigned char)ch);
                    } else {
                        S1(wherey() - 13)[cp++] = (char)ch;
                        S1(wherey() - 13)[cp] = 0;
                        for (int cntr = 13; cntr < 25; ++cntr) {
                            go(cntr, 1);
                            if (cntr >= 13 && cntr < 18) {
                                ansic(5);
                                outstr(S1(cntr - 7));
                                ty2 = wherey() + 1;
                                tx2 = wherex() + 1;
                            }
                            outstr("\x1b[K");
                        }
                        go(ty2, tx2);
                    }
                }
                if (wherex() == sc - 1) done = true;
            } else if (wherex() >= sc - 1) done = true;
        } else switch (ch) {
                case 7:
                    if (chatting && outcom) rbuf += '\x07';
                    break;
                case 13:
                    if (side == 0) S0(wherey())[cp0] = 0;
                    else S1(wherey() - 13)[cp1] = 0;
                    done = true;
                    break;
                case 8: {
                    int& cp = side == 0 ? cp0 : cp1;
                    auto cc = [&](int i) { return side == 0 ? c0(i) : c1(i); };
                    if (cp) {
                        if (cc(cp - 2) == 3) {
                            cp -= 2;
                            ansic(0);
                        } else if (cc(cp - 1) == 8) {
                            --cp;
                            outchr(32);
                        } else {
                            --cp;
                            backspace();
                        }
                    }
                    break;
                }
                case 24:
                    while (wherex() > begx) {
                        backspace();
                        (side == 0 ? cp0 : cp1) = 0;
                    }
                    ansic(0);
                    break;
                case 23: {
                    int& cp = side == 0 ? cp0 : cp1;
                    auto cc = [&](int i) { return side == 0 ? c0(i) : c1(i); };
                    if (cp) {
                        do {
                            if (cc(cp - 2) == 3) {
                                cp -= 2;
                                ansic(0);
                            } else if (cc(cp - 1) == 8) {
                                --cp;
                                outchr(32);
                            } else {
                                --cp;
                                backspace();
                            }
                        } while (cp && cc(cp - 1) != 32 && cc(cp - 1) != 8 && cc(cp - 2) != 3);
                    }
                    break;
                }
                case 14: {
                    int& cp = side == 0 ? cp0 : cp1;
                    if (wherex() && cp < maxlen) {
                        outchr(8);
                        (side == 0 ? S0(wherey()) : S1(wherey() - 13))[cp++] = 8;
                    }
                    break;
                }
                case 16: {
                    int& cp = side == 0 ? cp0 : cp1;
                    if (cp < maxlen - 1) {
                        int c2 = getkey();
                        if (c2 >= '0' && c2 <= '7') {
                            char* l = side == 0 ? S0(wherey()) : S1(wherey() - 13);
                            l[cp++] = 3;
                            l[cp++] = (char)c2;
                            ansic(c2 - '0');
                        }
                    }
                    break;
                }
                case 9: {
                    int& cp = side == 0 ? cp0 : cp1;
                    int i = 5 - (cp % 5);
                    if (cp + i < maxlen && wherex() + i < sc) {
                        i = 5 - ((wherex() + 1) % 5);
                        char* l = side == 0 ? S0(wherey()) : S1(wherey() - 13);
                        for (int i1 = 0; i1 < i; ++i1) {
                            l[cp++] = 32;
                            outchr(32);
                        }
                    }
                    break;
                }
            }
    } while (!done);
    if (ch != 13) {
        int& cp = side == 0 ? cp0 : cp1;
        char* l = side == 0 ? S0(wherey()) : S1(wherey() - 13);
        auto cc = [&](int i) -> int { return i >= 0 ? (unsigned char)l[i] : 0; };
        int i = cp - 1;
        while ((i > 0 && cc(i) != 32 && cc(i) != 8) || cc(i - 1) == 3) --i;
        if (i > wherex() / 2 && i != cp - 1) {
            int i1 = cp - i - 1;
            for (int k = 0; k < i1; ++k) outchr(8);
            for (int k = 0; k < i1; ++k) outchr(32);
            rollover.assign(l + cp - i1, i1);
            cp -= i1;
        }
        l[cp] = 0;
    }
    if (crend && wherey() != 11 && wherey() < 23) nl();
    if (side == 0) cp0 = 0;
    else cp1 = 0;
    s.clear();
}
void Session::chat1(const std::string& chatline, bool twoWay) {
    chatcall = false;
    H.paging(false);
    chatting = true;
    double tc = timer();
    std::string chatName = D.gfiles() + "CHAT.TXT";
    bool cf = false;
    SavedLine sv = savel();
    bool oe = echo;
    echo = true;
    nl();
    nl();
    int tempdata = topdata;
    if (!okansi()) twoWay = false;
    if (D.cfg.twoColor) twoColor = true;
    if (twoWay) {
        clrscrb();
        cp0 = 0;
        cp1 = 1;
        if (defscreenbottom == 24) {
            topdata = 0;
            topscreen();
        }
        for (auto& r : side0) r[0] = 0;
        for (auto& r : side1) r[0] = 0;
        outstr("\x1b[2J");
        tx2 = 1;
        ty2 = 13;
        outstr("\x1b[1;1H");
        tx1 = wherex();
        ty1 = wherey();
        outstr("\x1b[12;1H");
        ansic(3);
        for (int cnt = 0; cnt < thisuser.screenchars; ++cnt) outchr(205);
        std::string s = " Two Way Chat ";
        int cnt = (thisuser.screenchars - (int)s.size()) / 2;
        outstr("\x1b[12;" + S(cnt) + "H");
        ansic(4);
        outstr(s);
        outstr("\x1b[1;1H");
    }
    ansic(7);
    outstr(D.cfg.sysopName + "'s here...");
    nl();
    nl();
    std::string s1 = chatline, s;
    do {
        if (twoWay) twoWayChat(s, s1, 160, true);
        else inli(s, s1, 160, true);
        if (chatFile && !twoWay) {
            if (!cf) {
                outs("-] Chat file opened.\r\n");
                cf = true;
                D.appendText(chatName, "\r\n\r\nChat file opened " + date() + " " + times() + "\r\n----------------------------------\r\n\r\n");
            }
            D.appendText(chatName, s + "\r\n");
        } else if (cf) {
            cf = false;
            if (!twoWay) outs("-] Chat file closed.\r\n");
        }
        if (hangup) chatting = false;
    } while (chatting);
    chatFile = false;
    ansic(0);
    twoColor = false;
    if (twoWay) outstr("\x1b[2J");
    nl();
    ansic(7);
    pl("Chat mode over...");
    nl();
    chatting = false;
    tc = timer() - tc;
    if (tc < 0) tc += 86400.0;
    extratimecall += tc;
    topdata = tempdata;
    if (useron) topscreen();
    echo = oe;
    restorel(sv);
}
void Session::reqchat() {
    nl();
    nl();
    bool ok = sysop2();
    if (thisuser.restrict & R_CHAT) ok = false;
    if (ok) {
        if (chatcall) {
            chatcall = false;
            H.paging(false);
            pl("Chat call turned off.");
            topscreen();
        } else {
            prt(2, "Reason: ");
            std::string s = inputl(70);
            if (!s.empty()) {
                chatcall = true;
                chatreason = "Chat: " + s;
                nl();
                sysoplog(chatreason);
                chatreason.resize(80, ' ');
                H.paging(true);
                topscreen();
                pl("Chat call turned ON.");
                nl();
            }
        }
    } else {
        pl("Sysop not available.");
        nl();
        pl("Use feedback instead.");
        irt = "Tried Chatting.";
        imail(1);
    }
}

// ================================================================== text files and menus
void Session::showText(const std::string& buf, bool& abort, bool& next, bool isFile) {
    (void)isFile;
    std::string s;
    int p1 = 0;
    bool printit = false, ctrla = false, centre = false, ansi = false, done = false;
    int ctrld = 0;
    for (size_t l1 = 0; !done && !abort && !hangup; ++l1) {
        unsigned char ch = l1 >= buf.size() ? 26 : (unsigned char)buf[l1];
        if (ch == 26) done = true;
        else if (ch != 10) {
            if (ch == 13 || !ch) {
                if (ch == 13) ctrld = 0;
                printit = true;
            } else if (ch == 1) ctrla = true;
            else if (ch == 2) centre = true;
            else if (ch == 4) ctrld = 1;
            else if (ctrld == 1) {
                if (ch >= '0' && ch <= '9') ctrld = thisuser.optional < ch - '0' ? 0 : -1;
                else ctrld = 0;
            } else {
                if (ch == 27) {
                    if (topline && screenbottom == 24 && !ansi) setProtect(0);
                    ansi = true;
                    linesListed = 0;
                }
                s += (char)ch;
                if (ch == 3 || ch == 8) --p1;
                else ++p1;
                if (ch == 32 && !centre) printit = true;
            }
            if (printit || ansi || s.size() >= 80) {
                printit = false;
                if (centre && ctrld != -1) {
                    int i1 = (thisuser.screenchars - wherex() - p1) / 2;
                    for (int i = 0; i < i1 && !abort && !hangup; ++i) osan(" ", abort, next);
                }
                if (!s.empty()) {
                    if (ctrld != -1) {
                        if (wherex() + p1 >= thisuser.screenchars && !centre && !ansi) nl();
                        osan(s, abort, next);
                        if (ctrla && s.back() != 32 && !ansi) outchr(32);
                    }
                    p1 = 0;
                    s.clear();
                }
                centre = false;
            }
            checka(abort, next);
            if (ch == 13) {
                if (!ctrla) {
                    if (ctrld != -1) nl();
                } else ctrla = false;
            }
        } else ctrld = 0;
    }
    if (!abort && !s.empty()) pl(s);
    nl();
    if (express && abort && !next) expressabort = true;
    if (ansi && topdata && useron) topscreen();
}
void Session::readMessage1(const std::string& n, const std::string& d, const std::vector<std::string>& text, int an, bool readit, bool& next) {
    bool abort = false;
    next = false;
    const int MSG_COLOR = 0;
    switch (an) {
        default:
        case 0:
            osan("Name: ", abort, next);
            ansic(MSG_COLOR);
            plan(n, abort, next);
            osan("Date: ", abort, next);
            ansic(MSG_COLOR);
            plan(d, abort, next);
            if (!originStr.empty()) {
                osan("From:", abort, next);
                plan(originStr, abort, next);
            }
            break;
        case AN_SENDER:
            if (readit) {
                osan("Name:", abort, next);
                ansic(MSG_COLOR);
                plan(" <<< " + n + " >>>", abort, next);
                osan("Date: ", abort, next);
                ansic(MSG_COLOR);
                plan(d, abort, next);
            } else {
                osan("Name: ", abort, next);
                ansic(MSG_COLOR);
                plan(">UNKNOWN<", abort, next);
                osan("Date: ", abort, next);
                ansic(MSG_COLOR);
                plan(">UNKNOWN<", abort, next);
            }
            break;
        case AN_SENDER_DA:
        case AN_SENDER_PP:
            osan("Name: ", abort, next);
            ansic(MSG_COLOR);
            plan(an == AN_SENDER_DA ? "Abby" : "Problemed Person", abort, next);
            if (readit) {
                osan("Name: ", abort, next);
                ansic(MSG_COLOR);
                plan(n, abort, next);
                osan("Date: ", abort, next);
                plan(d, abort, next);
            } else {
                osan("Date: ", abort, next);
                ansic(MSG_COLOR);
                plan(">UNKNOWN<", abort, next);
            }
            break;
    }
    nl();
    std::string body;
    for (const std::string& l : text) body += l + "\r\n";
    showText(body, abort, next, false);
}
std::string Session::menuSection(const std::string& file, int n) {
    std::string buf = D.readText(D.gfiles() + file);
    size_t i = 0;
    while (i < buf.size()) {
        if (buf[i] == '`') {
            size_t j = i + 1;
            int num = 0;
            bool any = false;
            while (j < buf.size() && isdigit((unsigned char)buf[j])) {
                num = num * 10 + (buf[j] - '0');
                ++j;
                any = true;
            }
            size_t e = buf.find('\n', j);
            size_t start = e == std::string::npos ? buf.size() : e + 1;
            if (any && num == n) {
                size_t end = buf.find('`', start);
                return buf.substr(start, end == std::string::npos ? std::string::npos : end - start);
            }
            i = start;
        } else ++i;
    }
    return "";
}
bool Session::printfile(const std::string& fn) {
    std::string s = D.gfiles() + fn;
    if (fn.find('.') == std::string::npos) {
        if (thisuser.sysstatus & SS_ANSI) {
            if ((thisuser.sysstatus & SS_COLOR) && D.exists(s + ".ANS")) s += ".ANS";
            else if (D.exists(s + ".B&W")) s += ".B&W";
            else s += ".MSG";
        } else s += ".MSG";
    }
    bool abort = false, next = false;
    if (!D.exists(s)) {
        plan("File Not Found.", abort, next);
        nl();
        return false;
    }
    showText(D.readText(s), abort, next, true);
    return next || abort;
}
void Session::printmenu(int i) {
    if ((thisuser.sysstatus & (SS_COLOR | SS_ANSI)) == (SS_COLOR | SS_ANSI) && D.exists(D.gfiles() + "MENU" + S(i) + ".ANS")) {
        printfile("MENU" + S(i) + ".ANS");
        return;
    }
    if (D.exists(D.gfiles() + "MENU" + S(i) + ".MSG")) {
        printfile("MENU" + S(i) + ".MSG");
        return;
    }
    std::string sec;
    if (thisuser.screenchars == 40) sec = menuSection("MENUS40.MSG", i);
    if (sec.empty() && okansi()) sec = menuSection("MENUSANS.MSG", i);
    if (sec.empty()) sec = menuSection("MENUS.MSG", i);
    if (!sec.empty()) {
        bool abort = false, next = false;
        showText(sec, abort, next, true);
    }
}

// ================================================================== utilities
std::string Session::nam(const User& u, int un) {
    std::string o;
    bool f = true;
    for (char c : u.name) {
        if (f) {
            if (c >= 'A' && c <= 'Z') f = false;
            o += c;
        } else {
            if (c >= 'A' && c <= 'Z') o += (char)(c - 'A' + 'a');
            else {
                if (c >= ' ' && c <= '/') f = true;
                o += c;
            }
        }
    }
    return o + " #" + S(un);
}
std::string Session::ctim(double d) {
    if (d < 0) d = 0;
    long h = (long)(d / 3600.0);
    d -= (double)(h * 3600);
    long m = (long)(d / 60.0);
    d -= (double)(m * 60);
    long s = (long)d;
    char b[32];
    snprintf(b, sizeof b, "%02ld:%02ld:%02ld", h, m, s);
    return b;
}
double Session::nsl() {
    double rtn;
    if (useron) {
        double dd = timer();
        if (timeon > dd) timeon = dd;
        double tot = dd - timeon;
        const SlRec& xx = slr();
        double tpl = xx.perLogon * 60.0, tpd = xx.perDay * 60.0;
        double tlc = tpl - tot + thisuser.extratime + extratimecall;
        double tlt = tpd - tot - thisuser.timeontoday + thisuser.extratime;
        tlt = std::min(tlc, tlt);
        rtn = std::clamp(tlt, 0.0, 32767.0);
    } else rtn = 1.0;
    return std::clamp(rtn, 0.0, 32767.0);
}
bool Session::cs() { return so() || (slr().ability & AB_COSYSOP); }
bool Session::lcs() {
    if (cs()) return true;
    if (slr().ability & AB_LIMITED_COSYSOP) {
        if (thisuser.sysopsub == 255) return true;
        return thisuser.sysopsub == subOf(cursub);
    }
    return false;
}
bool Session::dcs() { return cs() || thisuser.dsl >= 100; }
bool Session::checkcomp(const char* s) { return strstr(kComputers[std::clamp(thisuser.comp, 0, kNumComputers - 1)], s) != nullptr; }
bool Session::sysop2() {
    bool ok = sysop1();
    if (thisuser.restrict & R_CHAT) ok = false;
    int lo = D.cfg.sysopLow, hi = D.cfg.sysopHigh;
    if (lo != hi) {
        double t = D.timer();
        if (hi > lo) {
            if (t <= lo * 60.0 || t >= hi * 60.0) ok = false;
        } else {
            if (t <= lo * 60.0 && t >= hi * 60.0) ok = false;
        }
    }
    return ok;
}
bool Session::okfsed() { return okansi() && thisuser.defed == 1; }
double Session::ratio() {
    if (thisuser.dk == 0) return 99.999;
    return std::min(99.998, (double)thisuser.uk / (double)thisuser.dk);
}
double Session::postRatio() {
    if (thisuser.logons == 0) return 99.999;
    return std::min(99.998, (double)thisuser.msgpost / (double)thisuser.logons);
}
int Session::yearsOld(int m, int d, int y) {
    std::time_t t = (std::time_t)D.now();
    std::tm tm = *std::localtime(&t);
    int a = tm.tm_year - y;
    if (tm.tm_mon + 1 < m) --a;
    else if (tm.tm_mon + 1 == m && tm.tm_mday < d) --a;
    return a;
}
void Session::sysoplog(const std::string& s) {
    if (incom || thisuser.sl != 255) D.sysoplog(s);
}
void Session::sysopchar(const std::string& s) {
    if ((incom || thisuser.sl != 255) && !s.empty()) D.sysopchar(s);
}
User Session::readUser(int un) {
    if ((useron && un == usernum) || (wfc && un == 1)) {
        User u = thisuser;
        if (useron) u.sl = realsl;
        return u;
    }
    if (un < 1 || un > (int)D.users.size()) {
        User u;
        u.deleted = true;
        u.num = un;
        return u;
    }
    return D.users[un - 1];
}
void Session::writeUser(int un, const User& u0) {
    if (un < 1) return;
    User u = u0;
    u.num = un;
    if ((useron && un == usernum) || (wfc && un == 1)) {
        int oldsl = thisuser.sl;
        thisuser = u;
        if (useron) {
            u.sl = realsl;
            thisuser.sl = oldsl;
        }
    }
    while ((int)D.users.size() < un) {
        User x;
        x.num = (int)D.users.size() + 1;
        x.deleted = true;
        D.users.push_back(x);
    }
    D.users[un - 1] = u;
    D.saveUsers();
}
int Session::finduser(const std::string& s) {
    if (s == "NEW") return -1;
    if (s.empty()) return 0;
    int un = atoi(s.c_str());
    if (un > 0) {
        if (un > (int)D.users.size()) return 0;
        User u = readUser(un);
        return u.deleted ? 0 : un;
    }
    for (const User& u : D.users)
        if (!u.deleted && u.name == s) return u.num;
    return 0;
}
std::vector<int> Session::namesList() {
    std::vector<int> v;
    for (const User& u : D.users)
        if (!u.deleted) v.push_back(u.num);
    std::sort(v.begin(), v.end(), [&](int a, int b) { return D.users[a - 1].name < D.users[b - 1].name; });
    return v;
}
int Session::finduser1(const std::string& sx) {
    if (sx.empty()) return 0;
    int i = finduser(sx);
    if (i > 0) return i;
    std::string s = sx;
    for (char& c : s) c = (char)toupper((unsigned char)c);
    for (int n : namesList()) {
        if (D.users[n - 1].name.find(s) != std::string::npos) {
            User u = readUser(n);
            prt(5, "Do you mean " + nam(u, n) + " (Y/N/Q) ? ");
            char ch = onek("QYN");
            if (ch == 'Y') return n;
            if (ch == 'Q') return 0;
        }
    }
    return 0;
}
void Session::changedsl() {
    realsl = thisuser.sl;
    topscreen();
    dc = "/";
    dcd = "/";
    usub.clear();
    udir.clear();
    int i1 = 1, i2 = 0;
    for (int i = 0; i < (int)D.subs.size(); ++i) {
        const Sub& s = D.subs[i];
        bool ok = true;
        if (realsl < s.readSL) ok = false;
        if (thisuser.age() < s.age) ok = false;
        if (s.ar && !(thisuser.ar & s.ar)) ok = false;
        if (s.ansiOnly && !okansi()) ok = false;
        if (!ok) continue;
        USub u;
        u.subnum = i;
        if (s.keych) {
            u.keys = std::string(1, s.keych);
            usub.push_back(u);
        } else {
            if (i1 % 10 == 0) dc += (char)('0' + i1 / 10);
            u.keys = S(i1++);
            usub.insert(usub.begin() + i2++, u);
        }
    }
    i1 = 1;
    for (int i = 0; i < (int)D.dirs.size(); ++i) {
        const Dir& d = D.dirs[i];
        bool ok = true;
        if (thisuser.dsl < d.dsl) ok = false;
        if (thisuser.age() < d.age) ok = false;
        if (d.dar && !(d.dar & thisuser.dar)) ok = false;
        if (!ok) continue;
        USub u;
        u.subnum = i;
        if (i == 0) u.keys = "0";
        else {
            if (i1 % 10 == 0) dcd += (char)('0' + i1 / 10);
            u.keys = S(i1++);
        }
        udir.push_back(u);
    }
}
void Session::ssm(int un, const std::string& s) {
    if (un < 1 || un > (int)D.users.size() || D.users[un - 1].deleted) return;
    D.addShortMsg(un, s);
}
void Session::rsm(int un) {
    bool any = false;
    for (size_t i = 0; i < D.smw.size();) {
        if (D.smw[i].to == un) {
            pl(D.smw[i].text);
            D.smw.erase(D.smw.begin() + (long)i);
            any = true;
        } else ++i;
    }
    if (any) {
        D.saveSmw();
        smwcheck = true;
        nl();
    }
}
void Session::frequentInit() {
    ansistr.clear();
    curatr = 0x07;
    outcom = false;
    incom = false;
    charbufferpointer = 0;
    charbuffer.clear();
    andwith = 0xff;
    checkit = false;
    topline = 0;
    screenlinest = defscreenbottom + 1;
    clrscrb();
    endofline.clear();
    hangup = false;
    chatcall = false;
    H.paging(false);
    chatreason.clear();
    useron = false;
    changeColor = false;
    chatting = false;
    echo = true;
    irt.clear();
    okskey = false;
    linesListed = 0;
    thisuser = D.users.empty() ? User() : D.users[0];
    usernum = 1;
    okmacro = true;
    okskey = true;
    helpl = 0;
    ihelp = false;
    mailcheck = smwcheck = false;
    useWorkspace = false;
    extratimecall = 0.0;
    twoColor = false;
    usingModem = 0;
    capturing = false;
    globalCapture.clear();
    liveUser = true;
    inXfer = false;
}
int Session::checkpw() {
    nl();
    prt(2, "SY: ");
    echo = false;
    std::string s = input(20);
    echo = true;
    return s == D.cfg.sysPassword;
}

}  // namespace wwiv
