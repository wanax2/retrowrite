// wwivlook.cpp - WWIV v4.12 as a RetroWrite look: the sysop's PC running a bulletin board. The
// board (apps/bbs/core) runs all the time, as WWIV did: at the WFC ("waiting for caller") its
// screen is blank but for what the sysop's keys bring up; Space logs on at the keyboard, ? lists
// the WFC commands. With answering on (C at the WFC: Telnet, or a modem on a COM port) callers
// come in and the session shows on the screen as it goes out to them, with the protected lines
// at the top and the sysop's F-keys (F1 validate, F2 top of screen, F5 hang up, F7 / F8 time,
// F9 temporary sysop, F10 chat ...). Scroll Lock is "sysop available", as in WWIV.
//
// RetroWrite documents meet the board three ways: O at the WFC edits the open document in the
// full-screen editor, P posts it on a sub, //LOAD with no file name puts it in the workspace for
// the next post or E-mail, and E at a message (sysop) can open it as a new document.
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <thread>
#include "app.h"
#include "conn.h"
#include "editor.h"
#include "screen.h"
#include "util.h"
#include "vgafont.h"
#include "wwiv.h"

using namespace wwiv;

namespace {

std::atomic<bool> gTick{false};
std::atomic<void*> gTickWnd{nullptr};
void tickLoop() {
    for (;;) {
        Sleep(100);
        if (gTick) {
            HWND h = (HWND)gTickWnd.load();
            if (h) InvalidateRect(h, nullptr, FALSE);
        }
    }
}

std::string appData() {
    PWSTR p = nullptr;
    std::string r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) r = wToUtf8(p);
    if (p) CoTaskMemFree(p);
    return r;
}
int toCp437(char32_t c) {
    if (c < 0x80) return (int)c;
    for (int i = 128; i < 256; ++i)
        if (cp437_to_uni[i] == c) return i;
    switch (c) {   // a few that have no CP437 glyph
        case 0x2018: case 0x2019: return '\'';
        case 0x201C: case 0x201D: return '"';
        case 0x2013: case 0x2014: return '-';
        case 0x2026: return '.';
        case 0x00A0: return ' ';
    }
    return '?';
}
std::u32string UC(const std::string& cp) { return fromCodepage(cp, 437); }

class WwivTheme : public Theme, public Host {
public:
    explicit WwivTheme(App& a, bool pcbLook = false, int flavorLook = 0) : A(a), bbs(D, *this), isPcb(pcbLook), flavor(flavorLook) {
        static std::thread t(tickLoop);
        static bool started = false;
        if (!started) {
            started = true;
            t.detach();
        }
        std::string err;
        std::string sysop = wToUtf8(A.set.userName);
        if (sysop.empty()) {
            wchar_t n[256];
            DWORD len = 256;
            if (GetUserNameW(n, &len)) sysop = wToUtf8(n);
        }
        static const char* const kFolders[] = {"WWIV", "VisionX", "Telegard", "Renegade", "Wildcat"};
        std::string folder = appData() + "\\RetroWrite\\" + (isPcb ? std::string("PCBoard") : std::string(kFolders[std::clamp(flavor, 0, 4)]));
        CreateDirectoryW(utf8ToW(appData() + "\\RetroWrite").c_str(), nullptr);
        opened = D.open(folder, sysop.empty() ? "The Sysop" : sysop, err);
        if (!opened) note = "Can't open the BBS in " + folder + ": " + err;
        fac = makeWinConnFactory([] {
            HWND h = (HWND)gTickWnd.load();
            if (h) InvalidateRect(h, nullptr, FALSE);
        });
        last = GetTickCount64();
        if (opened && isPcb && !D.subs.empty() && D.subs[0].name == "General") {  // a new PCBoard: conference 0
            D.subs[0].name = "Main Board";
            if (!D.subs[0].msgs.empty() && D.subs[0].msgs[0].title == "Welcome to the board!")
                D.subs[0].msgs[0].text = {"Welcome! This is a PCBoard 14.5 board, running inside RetroWrite.", "",
                                          "R reads the messages, E enters one, J joins a conference, F lists the",
                                          "files and D downloads them. H lists every command; X turns the menu",
                                          "off. G says goodbye.", "", "- the sysop"};
            D.saveSub(0);
            D.saveSubs();
        }
        if (opened && isPcb && D.cfg.telnetPort == 2323) {  // the WWIV board answers on 2323: both can run at once (DESQview)
            D.cfg.telnetPort = 2324;
            D.saveConfig();
        }
        if (opened && flavor && D.cfg.telnetPort == 2323) {  // and the others on 2325 ... 2328
            D.cfg.telnetPort = 2324 + flavor;
            D.saveConfig();
        }
        if (opened && flavor && !D.subs.empty() && !D.subs[0].msgs.empty() && D.subs[0].msgs[0].title == "Welcome to the board!") {
            static const char* const kNames[] = {"", "ViSiON-X", "Telegard", "Renegade", "Wildcat!"};
            D.subs[0].msgs[0].text = {std::string("Welcome! This is a ") + kNames[flavor] + " board, running inside RetroWrite.", "",
                                      "? shows each menu's commands. The Message and File menus have their",
                                      "own letters; Q goes back to the main menu, G says goodbye.", "", "- the sysop"};
            D.saveSub(0);
        }
        bbs.pcb = isPcb;
        bbs.flavor = flavor;
        if (opened) bbs.start();
    }
    ~WwivTheme() override {
        gTick = false;
        bbs.stop();
        if (conn) conn->close();
    }
    const wchar_t* name() const override {
        static const wchar_t* const kNames[] = {L"WWIV", L"ViSiON-X", L"Telegard", L"Renegade", L"Wildcat!"};
        return isPcb ? L"PCBoard" : kNames[std::clamp(flavor, 0, 4)];
    }
    bool idle() const override { return true; }
    void onActivate() override {
        gTickWnd = A.hwnd;
        gTick = true;
    }

    // ================================================================ Host (called on the board's thread)
    void out(const std::string& b) override {
        if (online && conn) conn->write(b);
    }
    bool caller() override {
        if (!callWaiting) return false;
        callWaiting = false;
        online = true;
        return true;
    }
    bool carrier() override { return online && conn && conn->state() == Conn::C_OPEN && conn->carrier(); }
    void hangup() override {
        if (conn) {
            if (conn->isSerial()) conn->dropDtr();
            else conn->close();
        }
        hungUp = true;
        online = false;
    }
    std::string speed() override { return howText; }
    size_t pending() override { return conn ? conn->pending() : 0; }
    void transferMode(bool on) override {
        if (conn) conn->setTransferMode(on);
    }
    void beep(int ms) override {
        int d = std::clamp(ms, 30, 400);
        std::thread([d] { Beep(880, d); }).detach();
    }
    void paging(bool on) override {
        pagingOn = on;
        lastRing = 0;
    }
    bool scrollLock() override {
        if (forcedScroll >= 0 && GetTickCount64() - forcedAt < 1000) return forcedScroll != 0;
        return (GetKeyState(VK_SCROLL) & 1) != 0;
    }
    void setScrollLock(bool on) override {
        if (scrollLock() == on) return;
        INPUT in[2] = {};
        in[0].type = in[1].type = INPUT_KEYBOARD;
        in[0].ki.wVk = in[1].ki.wVk = VK_SCROLL;
        in[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, in, sizeof(INPUT));
        // SendInput lands later; WWIV reads the flag at once
        forcedScroll = on ? 1 : 0;
        forcedAt = GetTickCount64();
    }
    void answer() override {
        if (conn && conn->isSerial() && !online) {
            modemSay(D.cfg.answerCmd);
            lineState = L_ANSWERING;
            answerAt = GetTickCount64();
        }
    }
    void lineChanged() override { closeLine(); }
    void dropToDos() override { actions.push_back(ACT_DOS); }
    void terminal() override { actions.push_back(ACT_TERMINAL); }
    void quit() override { actions.push_back(ACT_QUIT); }
    std::vector<std::string> documentLines(std::string& title) override {
        Editor& e = A.ed();
        title = docTitle(e);
        std::vector<std::string> out;
        for (const Para& p : e.doc->paras) {
            std::string l;
            for (const Ch& c : p.t) {
                char32_t ch = c.c;
                if (ch == U'\t') l += "    ";
                else if (ch >= 32) l += (char)toCp437(ch);
            }
            out.push_back(l);
        }
        return out;
    }
    bool setDocumentLines(const std::vector<std::string>& lines) override {
        pendingDoc = lines;
        havePendingDoc = true;
        return true;
    }
    void newDocument(const std::string& title, const std::vector<std::string>& lines) override { pendingNew.push_back({title, lines}); }

    // ================================================================ drawing
    void draw(Screen& s) override {
        gTickWnd = A.hwnd;
        gTick = true;
        pump();
        s.clear(AT(LIGHTGRAY, BLACK));
        s.curOn = false;
        int ox = std::max(0, (s.w - 80) / 2), oy = std::max(0, (s.h - 25) / 2);
        if (!opened) {
            s.text(ox, oy + 1, UC(note), AT(LIGHTRED, BLACK), 80);
            return;
        }
        const uint16_t* c = bbs.cells();
        bool blank = true;
        for (int y = 0; y < 25; ++y)
            for (int x = 0; x < 80; ++x) {
                uint16_t v = c[y * 80 + x];
                unsigned char ch = (unsigned char)(v & 0xff);
                uint8_t at = (uint8_t)(v >> 8);
                if (ch != ' ' && ch != 0) blank = false;
                // the blink bit: the shell's blink timer shows it as blinking text where it can
                s.put(ox + x, oy + y, ch ? cp437_to_uni[ch] : U' ', at);
            }
        s.curOn = true;
        s.curBlock = false;
        s.curX = ox + std::clamp(bbs.curX(), 0, 79);
        s.curY = oy + std::clamp(bbs.curY(), 0, 24);
        // WWIV's WFC is a blank screen; say once what it is waiting for (gone with the first key)
        if (blank && !bbs.online() && !touched && !isPcb) {
            std::string l = std::string(" ") + kVersion + " - waiting for a caller.  ? lists the WFC commands, Space logs on.";
            std::string r = D.cfg.answer == 1 ? "Answering: Telnet " + std::to_string(D.cfg.telnetPort)
                            : D.cfg.answer == 2 ? "Answering: " + D.cfg.comPort
                                                : "";
            s.text(ox, oy + 23, UC(l), AT(DARKGRAY, BLACK), 80);
            if (!r.empty()) s.text(ox + 1, oy + 24, UC(r + "   Scroll Lock = sysop available"), AT(DARKGRAY, BLACK), 79);
            else s.text(ox + 1, oy + 24, UC("C configures answering calls.   Scroll Lock = sysop available"), AT(DARKGRAY, BLACK), 79);
        }
        if (!A.notice.empty()) {
            std::u32string n = A.notice;
            s.text(ox, oy + 24, fitMsg(n, 80), AT(BLACK, LIGHTGRAY), 80);
        }
    }

    std::string docTitle(Editor& e) {
        if (!e.doc->path.empty()) return wToUtf8(fileNameOf(e.doc->path));
        return "Untitled " + std::to_string(e.doc->number);
    }

    // time passes, calls come and go, what the board asked for happens
    void pump() {
        unsigned long long now = GetTickCount64();
        int dt = (int)std::min<unsigned long long>(1000, now - last);
        last = now;
        if (!opened) return;
        pollLine();
        if (bbs.running()) bbs.tick(dt);
        if (pagingOn && now - lastRing > 1500) {
            lastRing = now;
            std::thread([] {
                Beep(1200, 60);
                Beep(900, 60);
            }).detach();
        }
        afterBoard();
    }
    void afterBoard() {
        applyDocs();
        auto acts = actions;
        actions.clear();
        for (int a : acts) {
            switch (a) {
                case ACT_QUIT: A.openLookPicker(); break;
                case ACT_TERMINAL: A.switchTheme(isPcb ? TH_PCPLUS : TH_TELIX); break;
                case ACT_DOS: {
                    // a command prompt in the BBS folder, with WWIV's prompt
                    std::wstring dir = utf8ToW(D.dir);
                    SetEnvironmentVariableW(L"PROMPT", isPcb ? L"PCB: $P$G" : L"WWIV: $P$G");
                    STARTUPINFOW si = {};
                    si.cb = sizeof si;
                    PROCESS_INFORMATION pi = {};
                    wchar_t cmd[] = L"cmd.exe /k echo Type \"EXIT\" to return to the BBS";
                    if (CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, dir.c_str(), &si, &pi)) {
                        CloseHandle(pi.hThread);
                        CloseHandle(pi.hProcess);
                    }
                    SetEnvironmentVariableW(L"PROMPT", nullptr);
                    break;
                }
            }
        }
        if (!bbs.running() && !bbs.ended.empty() && note.empty()) note = "The board stopped: " + bbs.ended;
    }
    void applyDocs() {
        if (havePendingDoc) {
            havePendingDoc = false;
            Editor& e = A.ed();
            std::u32string text;
            for (size_t i = 0; i < pendingDoc.size(); ++i) {
                if (i) text += U'\n';
                text += UC(pendingDoc[i]);
            }
            e.docHome(false);
            e.docEnd(true);
            if (e.hasSel()) e.deleteSel();
            e.insertText(text);
            e.docHome(false);
            A.notice = U"The document was saved from the full-screen editor.";
        }
        for (auto& nd : pendingNew) {
            Editor* e = A.newDoc();
            std::u32string text;
            for (size_t i = 0; i < nd.second.size(); ++i) {
                if (i) text += U'\n';
                text += UC(nd.second[i]);
            }
            e->insertText(text);
            e->docHome(false);
            A.notice = UC("\"" + nd.first + "\" is now a RetroWrite document (another look shows it).");
        }
        pendingNew.clear();
    }

    // ================================================================ the line
    void closeLine() {
        if (conn && !online) {
            conn->close();
            conn.reset();
        }
        lineState = L_OFF;
        callWaiting = false;
    }
    void pollLine() {
        if (online) {
            if (conn && bbs.remote()) {
                std::string in = conn->read();
                for (char c : in) bbs.input((unsigned char)c, false);
            }
            return;
        }
        if (hungUp || (conn && conn->isListener() && conn->state() == Conn::C_CLOSED)) {
            // the call is over: a new listener / modem init on the next poll
            hungUp = false;
            if (conn) conn->close();
            conn.reset();
            lineState = L_OFF;
        }
        int mode = D.cfg.answer;
        if (mode == 0 || !bbs.atWfc()) {
            if (!callWaiting) closeLine();
            return;
        }
        if (!conn) {
            if (mode == 1) {
                conn.reset(fac.listen(D.cfg.telnetPort));
                lineState = L_WAIT;
            } else {
                conn.reset(fac.serial(D.cfg.comPort, D.cfg.baud));
                if (conn->state() == Conn::C_FAILED) {
                    A.notice = UC(conn->error().empty() ? D.cfg.comPort + " is not available" : conn->error());
                    conn.reset();
                    D.cfg.answer = 0;
                    D.saveConfig();
                    return;
                }
                modemSay(D.cfg.modemInit);
                lineState = L_WAIT;
                modemBuf.clear();
            }
            return;
        }
        if (conn->state() == Conn::C_FAILED) {
            A.notice = UC("The line failed: " + conn->error());
            conn.reset();
            D.cfg.answer = 0;
            D.saveConfig();
            return;
        }
        if (callWaiting) return;
        if (conn->isListener()) {
            if (conn->state() == Conn::C_OPEN) {
                howText = "38400";   // what a FOSSIL Telnet driver told DOS programs
                callWaiting = true;
            }
            return;
        }
        // modem: RING -> ATA -> CONNECT
        std::string in = conn->read();
        modemBuf += in;
        if (modemBuf.size() > 512) modemBuf.erase(0, modemBuf.size() - 256);
        if (lineState == L_WAIT && modemBuf.find("RING") != std::string::npos) {
            modemBuf.clear();
            modemSay(D.cfg.answerCmd);
            lineState = L_ANSWERING;
            answerAt = GetTickCount64();
        } else if (lineState == L_ANSWERING) {
            size_t c = modemBuf.find("CONNECT");
            if (c != std::string::npos) {
                size_t e = modemBuf.find('\r', c);
                if (e != std::string::npos) {
                    std::string sp = modemBuf.substr(c + 7, e - c - 7);
                    while (!sp.empty() && sp[0] == ' ') sp.erase(0, 1);
                    size_t slash = sp.find_first_not_of("0123456789");
                    if (slash != std::string::npos) sp.resize(slash);
                    howText = sp.empty() ? "300" : sp;
                    modemBuf.clear();
                    callWaiting = true;
                }
            } else if (modemBuf.find("NO CARRIER") != std::string::npos || GetTickCount64() - answerAt > 60000) {
                modemBuf.clear();
                modemSay("|" + D.cfg.modemInit);
                lineState = L_WAIT;
            }
        }
    }
    void modemSay(const std::string& s) {
        std::string chunk;   // | = Enter, ~ = a half-second pause
        for (char c : s) {
            if (c == '|') chunk += '\r';
            else if (c == '~') {
                if (!chunk.empty()) conn->write(chunk);
                chunk.clear();
                Sleep(500);
            } else chunk += c;
        }
        if (!chunk.empty()) conn->write(chunk);
    }

    // ================================================================ keys
    void in(int c) {
        touched = true;
        A.notice.clear();
        bbs.input(c, true);
        afterBoard();
    }
    void onKey(const Key& k) override {
        if (!opened || !bbs.running()) return;
        last = GetTickCount64();
        if (k.vk >= VK_F1 && k.vk <= VK_F10) {
            int n = k.vk - VK_F1;
            int scan = k.alt ? SC_AF1 + n : k.ctrl ? SC_CF1 + n : k.shift ? SC_SF1 + n : SC_F1 + n;
            in(K_EXT + scan);
            return;
        }
        if (k.ctrl && !k.alt && k.vk >= 'A' && k.vk <= 'Z') {
            in(k.vk - 'A' + 1);
            return;
        }
        switch (k.vk) {
            case VK_RETURN: in('\r'); return;
            case VK_BACK: in(8); return;
            case VK_ESCAPE: in(27); return;
            case VK_TAB: in(9); return;
            case VK_UP: in(K_EXT + SC_UP); return;
            case VK_DOWN: in(K_EXT + SC_DOWN); return;
            case VK_LEFT: in(K_EXT + SC_LEFT); return;
            case VK_RIGHT: in(K_EXT + SC_RIGHT); return;
            case VK_HOME: in(K_EXT + SC_HOME); return;
            case VK_END: in(K_EXT + SC_END); return;
            case VK_PRIOR: in(K_EXT + SC_PGUP); return;
            case VK_NEXT: in(K_EXT + SC_PGDN); return;
            case VK_DELETE: in(K_EXT + SC_DEL); return;
            case VK_INSERT: in(K_EXT + SC_INS); return;
            default: break;
        }
    }
    void onChar(char32_t ch) override {
        if (!opened || !bbs.running()) return;
        if (ch >= 32 && ch != 127) in(toCp437(ch));
    }
    bool requestClose() override { return true; }

private:
    App& A;
    Data D;
    Bbs bbs;
    bool isPcb = false;
    int flavor = 0;  // ViSiON-X, Telegard, Renegade, Wildcat! (wwiv::FL_...)
    bool opened = false, touched = false;
    std::string note;
    // the line
    ConnFactory fac;
    std::unique_ptr<Conn> conn;
    bool online = false, hungUp = false, callWaiting = false, pagingOn = false;
    int forcedScroll = -1;
    unsigned long long forcedAt = 0, lastRing = 0;
    enum { L_OFF, L_WAIT, L_ANSWERING } lineState = L_OFF;
    std::string howText = "38400", modemBuf;
    unsigned long long answerAt = 0, last = 0;
    // what the board asked for (done on the main thread)
    enum { ACT_QUIT, ACT_TERMINAL, ACT_DOS };
    std::vector<int> actions;
    std::vector<std::string> pendingDoc;
    bool havePendingDoc = false;
    std::vector<std::pair<std::string, std::vector<std::string>>> pendingNew;
};

}  // namespace

Theme* makeWwivTheme(App& a) { return new WwivTheme(a); }
Theme* makePcboardTheme(App& a) { return new WwivTheme(a, true); }
Theme* makeVisionXTheme(App& a) { return new WwivTheme(a, false, wwiv::FL_VISIONX); }
Theme* makeTelegardTheme(App& a) { return new WwivTheme(a, false, wwiv::FL_TELEGARD); }
Theme* makeRenegadeTheme(App& a) { return new WwivTheme(a, false, wwiv::FL_RENEGADE); }
Theme* makeWildcatTheme(App& a) { return new WwivTheme(a, false, wwiv::FL_WILDCAT); }
