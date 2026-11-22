// qmodem.cpp - the communications looks: QModem 4.5 (The Forbin Project / Mustang Software,
// 1991), QModemPro for DOS (Mustang Software, 1992), PC-Talk III (1984) and ProComm (1985).
//
// Each starts on the terminal screen (CommLook below): the remote's screen through the ANSI-BBS,
// VT100/102, Avatar or TTY emulation, the program's own status line, the dialing directory,
// file transfers (Xmodem, Ymodem, Zmodem with auto-download, Kermit, ASCII), capture, scrollback,
// scripts and host mode; the connection itself is Session (session.h). Alt-V switches to the
// program's editor (the QmBase editor with its Alt-key commands, Alt-Z lists them) and Alt-D
// there comes back to the terminal.
#include "menulook.h"
#include "session.h"

using namespace menulook;

namespace {

const HelpItem kHelp[] = {
    {"Alt-V", "View/edit a file", C_OPEN, 'V'},
    {"Alt-W", "Directory", C_DIR, 'W'},
    {"Alt-S", "Save", C_SAVE, 'S'},
    {"Alt-T", "Save to file (as)", C_SAVEAS, 'T'},
    {"Alt-N", "New file", C_NEW, 'N'},
    {"Alt-C", "Close file", C_CLOSE, 'C'},
    {"Alt-E", "Next file", C_NEXTFILE, 'E'},
    {"Alt-P", "Print", C_PRINT, 'P'},
    {"Alt-J", "Jump to DOS", C_SHELL, 'J'},
    {"Alt-X", "Exit", C_EXIT, 'X'},
    {"Alt-F", "Find", C_FIND, 'F'},
    {"Alt-L", "Look again (find next)", C_AGAIN, 'L'},
    {"Alt-R", "Replace", C_REPLACE, 'R'},
    {"Alt-G", "Go to line", C_GOTO, 'G'},
    {"Alt-B", "Mark block on/off", C_MARK, 'B'},
    {"Alt-U", "Undo", C_UNDO, 'U'},
    {"Alt-Y", "Redo", C_REDO, 'Y'},
    {"Alt-A", "Spell check", C_SPELL, 'A'},
    {"Alt-K", "Thesaurus", C_THES, 'K'},
    {"Alt-O", "Options", C_OPTIONS, 'O'},
    {"Alt-I", "Program info", C_INFO, 'I'},
    {"Alt-7", "Status line format", C_STATUSFMT, '7'},
    {"Alt-D", "Terminal / dialing directory", C_TERMINAL, 'D'},
};
const int kHelpN = (int)(sizeof(kHelp) / sizeof(kHelp[0]));

// PC-Talk III (Andrew Fluegelman, The Headlands Press, 1984)
const HelpItem kHelpPCT[] = {
    {"Alt-V", "View/edit a file", C_OPEN, 'V'},
    {"Alt-W", "Write (save) file", C_SAVE, 'W'},
    {"Alt-T", "Transmit to a file", C_SAVEAS, 'T'},
    {"Alt-R", "Receive a file in", C_INSERTFILE, 'R'},
    {"Alt-N", "New file", C_NEW, 'N'},
    {"Alt-C", "Close file", C_CLOSE, 'C'},
    {"Alt-E", "Next file", C_NEXTFILE, 'E'},
    {"Alt-L", "List directory", C_DIR, 'L'},
    {"Alt-P", "Print", C_PRINT, 'P'},
    {"Alt-J", "Jump to DOS", C_SHELL, 'J'},
    {"Alt-X", "Exit", C_EXIT, 'X'},
    {"Alt-F", "Find", C_FIND, 'F'},
    {"Alt-A", "Again (find next)", C_AGAIN, 'A'},
    {"Alt-G", "Go to line", C_GOTO, 'G'},
    {"Alt-B", "Mark block on/off", C_MARK, 'B'},
    {"Alt-U", "Undo", C_UNDO, 'U'},
    {"Alt-Y", "Redo", C_REDO, 'Y'},
    {"Alt-S", "Spell check", C_SPELL, 'S'},
    {"Alt-K", "Thesaurus", C_THES, 'K'},
    {"Alt-O", "Options", C_OPTIONS, 'O'},
    {"Alt-I", "Program info", C_INFO, 'I'},
    {"Alt-7", "Status line format", C_STATUSFMT, '7'},
    {"Alt-D", "Terminal / dialing directory", C_TERMINAL, 'D'},
};

// ProComm (Datastorm Technologies, 1985); key == nullptr: a heading
const HelpItem kHelpPC[] = {
    {nullptr, "FILE", -1, 0},
    {"Alt-V", "View/edit file", C_OPEN, 'V'},
    {"Alt-F", "File directory", C_DIR, 'F'},
    {"Alt-W", "Write (save)", C_SAVE, 'W'},
    {"Alt-T", "Write to file", C_SAVEAS, 'T'},
    {"Alt-A", "Append a file", C_INSERTFILE, 'A'},
    {"Alt-N", "New file", C_NEW, 'N'},
    {"Alt-C", "Close file", C_CLOSE, 'C'},
    {"Alt-E", "Next file", C_NEXTFILE, 'E'},
    {"Alt-P", "Print file", C_PRINT, 'P'},
    {"Alt-J", "DOS gateway", C_SHELL, 'J'},
    {"Alt-X", "Exit", C_EXIT, 'X'},
    {nullptr, "EDIT", -1, 0},
    {"Alt-K", "Find", C_FIND, 'K'},
    {"Alt-L", "Look again", C_AGAIN, 'L'},
    {"Alt-R", "Replace", C_REPLACE, 'R'},
    {"Alt-G", "Go to line", C_GOTO, 'G'},
    {"Alt-B", "Mark block", C_MARK, 'B'},
    {"Alt-U", "Undo", C_UNDO, 'U'},
    {"Alt-Y", "Redo", C_REDO, 'Y'},
    {nullptr, "OTHER", -1, 0},
    {"Alt-Q", "Spell check", C_SPELL, 'Q'},
    {"Alt-M", "Thesaurus", C_THES, 'M'},
    {"Alt-S", "Setup", C_OPTIONS, 'S'},
    {"Alt-I", "Program info", C_INFO, 'I'},
    {"Alt-7", "Status line", C_STATUSFMT, '7'},
    {"Alt-D", "Terminal / dialing", C_TERMINAL, 'D'},
};

const std::vector<MMenu>& qmProMenus() {
    static const std::vector<MMenu> m = {
        {"~F~ile", {{"~N~ew", "Alt-N", C_NEW}, {"~O~pen...", "F3", C_OPEN}, {"~S~ave", "F2", C_SAVE},
                    {"Save ~a~s...", "Alt-T", C_SAVEAS}, {"~C~lose", "Alt-C", C_CLOSE}, {nullptr, nullptr, 0},
                    {"~D~irectory...", "Alt-W", C_DIR}, {"~I~nsert file...", "", C_INSERTFILE},
                    {"~P~rint", "Alt-P", C_PRINT}, {nullptr, nullptr, 0}, {"D~O~S shell", "Alt-J", C_SHELL},
                    {"E~x~it", "Alt-X", C_EXIT}}},
        {"~E~dit", {{"~U~ndo", "Alt-U", C_UNDO}, {"~R~edo", "Alt-Y", C_REDO}, {nullptr, nullptr, 0},
                    {"Cu~t~", "Shift-Del", C_CUT}, {"~C~opy", "Ctrl-Ins", C_COPY}, {"~P~aste", "Shift-Ins", C_PASTE},
                    {nullptr, nullptr, 0}, {"~D~elete line", "Ctrl-Y", C_DELLINE}, {"~M~ark block", "Alt-B", C_MARK},
                    {"Select ~a~ll", "Ctrl-A", C_SELALL}}},
        {"~S~earch", {{"~F~ind...", "Alt-F", C_FIND}, {"~R~eplace...", "Alt-R", C_REPLACE},
                      {"Find ~a~gain", "Alt-L", C_AGAIN}, {nullptr, nullptr, 0}, {"~G~o to line...", "Alt-G", C_GOTO}}},
        {"~T~ools", {{"~S~pell check", "Alt-A", C_SPELL}, {"~T~hesaurus", "Alt-K", C_THES},
                     {"~W~ord count", "", C_WORDS}}},
        {"~O~ptions", {{"~W~ord wrap", "", C_WRAP}, {"~A~uto indent", "", C_INDENT}, {"~T~ab size...", "", C_TABS},
                       {"~C~olours", "", C_COLORS}, {nullptr, nullptr, 0}, {"~S~ettings...", "Alt-O", C_OPTIONS}}},
        {"~W~indow", {{"~N~ext file", "Alt-E", C_NEXTFILE}, {"~L~ist files...", "", C_FILES}, {nullptr, nullptr, 0}, {"~T~erminal", "Alt-D", C_TERMINAL}}},
        {"~H~elp", {{"~C~ommands", "F1", C_HELP}, {"~A~bout QModemPro...", "Alt-I", C_INFO}}},
    };
    return m;
}

const Brand kBrands[] = {
    {K_QMODEM, "qm.", kHelp, kHelpN, "QModem Editor - Command Summary", "QModem", "QModem editor   Alt-Z: commands",
     "QModem 4.5 - look", "after QModem by John Friel III, The Forbin Project", "Program Information", nullptr},
    {K_QMPRO, "qmp.", kHelp, kHelpN, "QModemPro Editor - Commands", "QModemPro", "QModemPro editor   F10: menu   F1: commands",
     "QModemPro for DOS - look", "after Mustang Software's QModemPro (1992)", "About QModemPro", &qmProMenus()},
    {K_PCTALK, "pct.", kHelpPCT, (int)(sizeof(kHelpPCT) / sizeof(kHelpPCT[0])), "PC-TALK III  Command Summary", "PC-TALK III",
     "PC-TALK III   Press F1 for the command summary",
     "PC-TALK III - look", "after Andrew Fluegelman's PC-Talk (Freeware, 1982-84)", "PC-TALK III", nullptr},
    {K_PROCOMM, "pc.", kHelpPC, (int)(sizeof(kHelpPC) / sizeof(kHelpPC[0])), "PROCOMM COMMAND MENU", "PROCOMM",
     "PROCOMM editor   Press Alt-Z for help",
     "PROCOMM - look", "after Datastorm Technologies' ProComm (1985)", "PROCOMM", nullptr},
};


// ==================================================================== the terminal side
// The four communications looks start on the terminal screen: what the remote sends, a status
// line at the bottom, and QModem's / ProComm's Alt-key commands: Alt-D the dialing directory,
// PgUp / PgDn upload and download, Alt-H hang up, Alt-Z the command list, Alt-V the editor
// (whose Alt-D comes back here). The connection lives in Session, so it survives look changes.
enum TModal { TM_NONE, TM_DIR, TM_HELP, TM_PROTO, TM_XFER, TM_FORM, TM_BACK };

struct TField {
    enum Kind { TEXT, CHOICE, SECRET } kind = TEXT;
    std::string label, key;
    std::u32string val;
    std::vector<std::string> choices;
    int ci = 0;
};

struct TermCmd {
    const char* key;
    const char* text;
    int vk;           // Alt + this key (0: PgUp/PgDn etc., shown only)
};
const TermCmd kTermCmds[] = {
    {"Alt-D", "Dialing directory", 'D'},     {"Alt-M", "Manual dial", 'M'},
    {"Alt-R", "Redial last / tagged", 'R'},  {"Alt-H", "Hang up", 'H'},
    {"PgUp", "Upload (send) files", 0},      {"PgDn", "Download (receive)", 0},
    {"Alt-L", "Capture file on/off", 'L'},   {"Alt-B", "Scrollback", 'B'},
    {"Alt-E", "Local echo on/off", 'E'},     {"Alt-C", "Clear screen", 'C'},
    {"Alt-T", "Terminal emulation", 'T'},    {"Alt-G", "Run a script (.SCR)", 'G'},
    {"Alt-K", "Send break", 'K'},            {"Alt-Q", "Host mode (wait for call)", 'Q'},
    {"Alt-S", "Setup", 'S'},                 {"Alt-V", "Editor (view/edit a file)", 'V'},
    {"Alt-I", "Program information", 'I'},   {"Alt-X", "Exit", 'X'},
};
const int kTermCmdN = (int)(sizeof kTermCmds / sizeof *kTermCmds);

class CommLook : public QmBase {
public:
    CommLook(App& a, const Brand& b) : QmBase(a, b), S(Session::get()) {
        S.init(a.hwnd);
        msg.clear();
    }
    bool idle() const override { return termMode ? (tm == TM_NONE && pr.type == Prompt::NONE) : QmBase::idle(); }
    bool isPC() const { return kind == K_PROCOMM || kind == K_PCPLUS; }
    bool requestClose() override {
        if (!termMode) return QmBase::requestClose();
        exitAsk();
        return false;
    }
    void toTerminal() override {
        termMode = true;
        modal = MD_NONE;
    }

    void draw(Screen& s) override {
        if (!termMode) {
            QmBase::draw(s);
            return;
        }
        W = s.w;
        H = s.h;
        takeNotice();
        P = palette(scheme, kind);
        S.init(A.hwnd);  // the window may not have existed when the look was made
        S.poll();
        S.resize(W, termRows());
        if (S.askPending && pr.type == Prompt::NONE) {
            S.askPending = false;
            std::string p = S.askPrompt;
            ask(U8s(p.empty() ? std::string("Answer: ") : p + " "), U(""), [this](const std::u32string& v) { S.scriptAnswer(toUtf8(v)); });
            pr.onCancel = [this] { S.scriptAnswer(""); };
        }
        if (S.zmodemUploadAsked && tm == TM_NONE && pr.type == Prompt::NONE && !(S.xfer && !S.xfer->done)) {
            S.zmodemUploadAsked = false;
            askUploadFiles(XP_ZMODEM);
        }
        if (S.xfer && (!S.xfer->done || S.xferShow) && tm != TM_XFER && tm != TM_FORM) tm = TM_XFER;
        s.curOn = false;
        drawTerminal(s);
        drawTermStatus(s);
        switch (tm) {
            case TM_DIR: drawDirectory(s); break;
            case TM_HELP: drawTermHelp(s); break;
            case TM_PROTO: drawProto(s); break;
            case TM_XFER: drawXfer(s); break;
            case TM_FORM: drawForm(s); break;
            default: break;
        }
        if (S.dialing() && tm != TM_FORM) drawDialing(s);
        if (pr.type != Prompt::NONE) drawPromptBox(s);
    }

    void onKey(const Key& k) override {
        if (!termMode) {
            QmBase::onKey(k);
            return;
        }
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (promptKey(k)) return;
        if (S.dialing() && k.vk == VK_ESCAPE && tm != TM_FORM) {
            eatChar = true;
            S.cancelDial();
            return;
        }
        switch (tm) {
            case TM_DIR: dirKey(k); return;
            case TM_HELP: helpKeyT(k); return;
            case TM_PROTO: protoKeyIn(k); return;
            case TM_XFER: xferKey(k); return;
            case TM_FORM: formKey(k); return;
            case TM_BACK: backKey(k); return;
            default: break;
        }
        S.status.clear();
        if (k.alt && !k.ctrl) {
            eatChar = true;
            termAlt(k.vk);
            return;
        }
        if (!k.ctrl && !k.alt && k.vk == FK(1) && kind == K_PCTALK) {
            tm = TM_HELP;
            return;
        }
        if (!k.ctrl && !k.alt && (k.vk == VK_PRIOR || k.vk == VK_NEXT) && !k.shift) {
            openProto(k.vk == VK_PRIOR);
            return;
        }
        if (k.shift && k.vk == VK_PRIOR) {
            openBack();
            return;
        }
        if (k.vk == VK_RETURN || k.vk == VK_BACK || k.vk == VK_TAB || k.vk == VK_ESCAPE) eatChar = true;
        if (S.online()) S.key(k.vk, k.shift, k.ctrl, k.alt);
        else if (k.vk == VK_RETURN) S.term.feed("\r\n");
    }
    void onChar(char32_t c) override {
        if (!termMode) {
            QmBase::onChar(c);
            return;
        }
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        switch (tm) {
            case TM_DIR: dirChar(c); return;
            case TM_PROTO: protoChar(c); return;
            case TM_FORM: formChar(c); return;
            case TM_HELP: {
                int nc = 0;
                const TermCmd* cmds = termCmds(nc);
                for (int i = 0; i < nc; ++i)
                    if (cmds[i].vk && upc(c) == (char32_t)cmds[i].vk) {
                        tm = TM_NONE;
                        termAlt(cmds[i].vk);
                        return;
                    }
                tm = TM_NONE;
                return;
            }
            case TM_NONE: break;
            default: return;
        }
        if (S.salt.wantsKeys()) {
            S.salt.key((int)c);
            return;
        }
        if (S.online()) S.typeChar(c);
        else if (c >= 32) S.say("Off-line: Alt-D dials, Alt-Z lists the commands");
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (!termMode) {
            QmBase::onMouse(x, y, ev);
            return;
        }
        if (pr.type != Prompt::NONE) return;
        if (tm == TM_DIR && (ev == ME_DOWN || ev == ME_DBL)) {
            int i = dirTop + (y - dirY0);
            if (y >= dirY0 && i >= 0 && i < (int)S.book.entries.size()) {
                dirSel = i;
                if (ev == ME_DBL) dialSel();
            }
            return;
        }
        if (tm == TM_HELP && ev == ME_DOWN) {
            tm = TM_NONE;
            return;
        }
        if (tm == TM_NONE && ev == ME_DOWN && y == H - 1) tm = TM_HELP;
    }
    void onWheel(int lines) override {
        if (!termMode) {
            QmBase::onWheel(lines);
            return;
        }
        if (tm == TM_DIR) {
            dirSel = std::clamp(dirSel + lines, 0, std::max(0, (int)S.book.entries.size() - 1));
            return;
        }
        if (tm == TM_NONE && lines < 0) openBack();
        if (tm == TM_BACK) {
            backOff = std::clamp(backOff - lines, 0, (int)S.term.back.size());
            if (backOff == 0) tm = TM_NONE;
        }
    }

protected:
    Session& S;
    bool termMode = true;
    int tm = TM_NONE;
    int termY0 = 0;  // the terminal's first screen row (Telemate: under its menu bar)
    int dirY = 0;    // the dialing directory's top row
    static std::u32string U8s(const std::string& s) { return fromUtf8(s); }
    virtual int termRows() const { return std::max(1, H - 1); }
    virtual void drawTermStatus(Screen& s) = 0;
    std::u32string lineState() {
        if (S.online()) return S.connType == "Modem" || S.connType == "MODEM" ? U("On-line") : U("On-line");
        if (S.dialing()) return U("Dialing");
        if (S.phase == Session::HOST_WAIT) return U("Host mode");
        return U("Off-line");
    }
    std::u32string speedText() {
        if (!S.conn) return U("Telnet");
        std::string d = S.conn->describe();
        if (S.conn->isSerial()) {
            size_t sp = d.find(' ');
            return U8s((sp == std::string::npos ? d : d.substr(sp + 1)) + " N81");
        }
        return S.connType == "Raw" || S.connType == "RAW" ? U("TCP") : U("Telnet");
    }
    std::u32string statusMsg() {
        if (S.xfer && !S.xfer->done) return U8s(std::string(protoName(S.xfer->proto)) + (S.xfer->sending ? " upload " : " download ") + S.xfer->st.file);
        if (S.scriptRunning()) return U8s("Script " + S.scriptName() + ": " + S.scriptStatus());
        if (!msg.empty()) return msg;
        if (!S.status.empty() && GetTickCount64() - S.statusAt < 8000) return U8s(S.status);
        return U("");
    }

    // ---------------------------------------------------------------- the screen
    void drawTerminal(Screen& s) {
        Terminal& t = S.term;
        int rows = std::min(termRows(), t.rows), cols = std::min(W, t.cols);
        int nb = (int)t.back.size();
        for (int y = 0; y < rows; ++y) {
            int line = y - backOff;  // < 0: scrollback
            for (int x = 0; x < cols; ++x) {
                TCell c;
                if (line >= 0) c = t.at(x, line);
                else {
                    int bi = nb + line;
                    if (bi >= 0 && bi < nb && x < (int)t.back[bi].size()) c = t.back[bi][x];
                }
                s.put(x, y + termY0, c.ch, c.at, c.fx);
            }
        }
        if (tm == TM_NONE && backOff == 0 && t.cursorOn && pr.type == Prompt::NONE && !S.dialing()) {
            s.curX = std::min(t.cx, cols - 1);
            s.curY = t.cy + termY0;
            s.curOn = true;
            s.curBlock = false;
        }
    }

    // ---------------------------------------------------------------- Alt commands
    virtual void termAlt(int vk) {
        switch (vk) {
            case 'D': openDir(); return;
            case 'Z': tm = TM_HELP; return;
            case 'H':
                if (S.online() || S.dialing() || S.phase == Session::HOST_WAIT) S.hangup();
                else S.say("Not connected");
                return;
            case 'M':
                ask(U("Address to call (host:port, or a phone number with M: in front): "), U(""), [this](const std::u32string& v) {
                    std::string a = toUtf8(v);
                    if (a.empty()) return;
                    if (a.size() > 2 && (a[0] == 'M' || a[0] == 'm') && a[1] == ':') S.dialAddress(a.substr(2), "Modem");
                    else S.dialAddress(a, "Telnet");
                });
                return;
            case 'R':
                if (S.dialQueue()) return;
                if (S.entry >= 0) S.dial(S.entry);
                else if (!S.connAddr.empty()) S.dialAddress(S.connAddr, S.connType.empty() ? "Telnet" : S.connType);
                else S.say("Nothing to redial");
                return;
            case 'L': {
                if (S.capturing()) {
                    S.captureOff();
                    return;
                }
                ask(U("Capture to file: "), U8s(S.cfg.get("CaptureFile")), [this](const std::u32string& v) {
                    std::string err;
                    if (!S.captureOn(toUtf8(v), err)) S.say(err);
                });
                return;
            }
            case 'B': openBack(); return;
            case 'E':
                S.localEcho = !S.localEcho;
                S.say(S.localEcho ? "Local echo ON (half duplex)" : "Local echo OFF (full duplex)");
                return;
            case 'C': S.term.clear(); return;
            case 'T': {
                int e = (S.term.emu + 1) % EM_COUNT;
                S.setEmulation(e);
                S.say(std::string("Terminal emulation: ") + emuName(e));
                return;
            }
            case 'G':
                if (S.scriptRunning()) {
                    askYN(U("Stop script ") + U8s(S.scriptName()) + U("? (Y/N) "), [this](bool y) {
                        if (y) S.scriptStop("Stopped");
                    });
                    return;
                }
                ask(U("Script to run: "), U(""), [this](const std::u32string& v) {
                    std::string err;
                    if (!v.empty() && !S.runScript(toUtf8(v), err)) S.say(err);
                });
                return;
            case 'K':
                if (S.conn) S.conn->sendBreak();
                S.say("Break sent");
                return;
            case 'Q':
                if (S.phase == Session::HOST_WAIT) {
                    S.hangup();
                    return;
                }
                askYN(U("Wait for a caller on port ") + U8s(S.cfg.get("HostPort")) + U("? (Y/N) "), [this](bool y) {
                    if (y) S.hostMode();
                });
                return;
            case 'S': openSetup(); return;
            case 'V':
                termMode = false;
                run(C_OPEN);
                return;
            case 'W':
                termMode = false;
                return;
            case 'I':
                S.say(std::string(toUtf8(U(B->about1))) + " - " + B->about2);
                return;
            case 'X': exitAsk(); return;
            case FK(1):
                if (isPC()) {  // ProComm: Alt-F1 toggles the log
                    termAlt('L');
                }
                return;
            default: return;
        }
    }
    void exitAsk() {
        if (S.online()) {
            askYN(U("You are on-line.  Hang up and exit (Y/N)? "), [this](bool y) {
                if (!y) return;
                S.hangup();
                exitCheck();
            });
            return;
        }
        askYN(U("Exit (Y/N)? "), [this](bool y) {
            if (y) exitCheck();
        });
    }

    // ---------------------------------------------------------------- command list
    virtual const TermCmd* termCmds(int& n) const {
        n = kTermCmdN;
        return kTermCmds;
    }
    virtual std::string termHelpTitle() const {
        return isPC() ? "PROCOMM COMMAND MENU" : kind == K_PCTALK ? "PC-TALK III  Command Summary" : "Terminal Commands";
    }
    void drawTermHelp(Screen& s) {
        int nc = 0;
        const TermCmd* cmds = termCmds(nc);
        int rows = (nc + 1) / 2;
        int w = 72, h = rows + 4;
        box(s, w, h, U8s(termHelpTitle()));
        for (int i = 0; i < nc; ++i) {
            int col = i % 2, row = i / 2;
            int x = boxX + 2 + col * 35, y = boxY + 2 + row;
            s.text(x, y, cmds[i].key, P.boxKey);
            s.text(x + 7, y, cmds[i].text, P.box, 27);
        }
        s.text(boxX + 2, boxY + h - 1, " Press a letter, or any other key to return ", P.boxDim, w - 4);
    }
    void helpKeyT(const Key& k) {
        if (k.alt) {
            tm = TM_NONE;
            eatChar = true;
            termAlt(k.vk);
            return;
        }
        if (k.vk == VK_PRIOR || k.vk == VK_NEXT) {
            tm = TM_NONE;
            openProto(k.vk == VK_PRIOR);
            return;
        }
        if (k.vk == VK_ESCAPE || k.vk == VK_RETURN || k.vk == FK(1)) {
            eatChar = true;
            tm = TM_NONE;
        }
    }

    // ---------------------------------------------------------------- dialing directory
    int dirSel = 0, dirTop = 0, dirY0 = 0;
    void openDir() {
        std::string err;
        S.book.load(S.fonPath(), err);  // it may have been edited as a file
        dirSel = std::clamp(dirSel, 0, std::max(0, (int)S.book.entries.size() - 1));
        tm = TM_DIR;
    }
    virtual void drawDirectory(Screen& s) {
        bool pc = isPC();
        int w = std::min(W, 80), h = std::min(H - 1 - dirY, 23);
        std::string title = pc ? (kind == K_PCPLUS ? "DIALING DIRECTORY : PCPLUS" : "DIALING DIRECTORY") : kind == K_PCTALK ? "PC-TALK III  Dialing Directory" : "Dialing Directory";
        box(s, w, h, U8s(title), (W - w) / 2, dirY);
        int x0 = boxX + 1, y = boxY + 1;
        uint8_t hd = P.boxTitle;
        s.text(x0 + 1, y, "#   Name", hd);
        s.text(x0 + 33, y, "Address / Number", hd);
        s.text(x0 + 56, y, "Type", hd);
        s.text(x0 + 63, y, "Emul", hd);
        s.text(x0 + 70, y, "Calls", hd);
        dirY0 = y + 1;
        int vis = h - 6;
        int n = (int)S.book.entries.size();
        if (dirSel < dirTop) dirTop = dirSel;
        if (dirSel >= dirTop + vis) dirTop = dirSel - vis + 1;
        for (int i = 0; i < vis && dirTop + i < n; ++i) {
            int k = dirTop + i;
            const DialEntry& e = S.book.entries[k];
            int yy = dirY0 + i;
            bool sel = k == dirSel;
            uint8_t at = sel ? P.boxHi : P.box;
            s.fill(x0, yy, w - 2, 1, U' ', at);
            s.put(x0, yy, e.tagged ? U'►' : U' ', at);
            s.text(x0 + 1, yy, itou(k + 1), at);
            s.text(x0 + 5, yy, U8s(e.name), at, 27);
            s.text(x0 + 33, yy, U8s(e.address), at, 22);
            s.text(x0 + 56, yy, U8s(e.type), at, 6);
            s.text(x0 + 63, yy, U8s(e.emulation), at, 6);
            s.text(x0 + 70, yy, itou(e.calls), at, 5);
        }
        if (n == 0) s.text(x0 + 2, dirY0, "(empty - Ins adds an entry)", P.boxDim);
        int fy = boxY + h - 4;
        if (n > 0 && dirSel < n) {
            const DialEntry& e = S.book.entries[dirSel];
            std::string info = "Protocol: " + e.protocol + "   Last call: " + (e.lastCall.empty() ? std::string("never") : e.lastCall) +
                               (e.script.empty() ? "" : "   Script: " + e.script);
            s.text(x0 + 1, fy, U8s(info), P.boxDim, w - 4);
        }
        s.text(x0 + 1, fy + 1, "Enter Dial  Space Tag  R Dial tagged  M Manual  E Edit  Ins Add  Del Delete", P.boxKey, w - 4);
        s.text(x0 + 1, fy + 2, "F Find  T Edit as text file  Esc Return", P.boxKey, w - 4);
    }
    void dialSel() {
        if (dirSel < 0 || dirSel >= (int)S.book.entries.size()) return;
        tm = TM_NONE;
        S.dial(dirSel);
    }
    void dirKey(const Key& k) {
        int n = (int)S.book.entries.size();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; tm = TM_NONE; return;
            case VK_UP: if (dirSel > 0) --dirSel; return;
            case VK_DOWN: if (dirSel < n - 1) ++dirSel; return;
            case VK_HOME: dirSel = 0; return;
            case VK_END: dirSel = std::max(0, n - 1); return;
            case VK_PRIOR: dirSel = std::max(0, dirSel - 10); return;
            case VK_NEXT: dirSel = std::min(std::max(0, n - 1), dirSel + 10); return;
            case VK_RETURN: eatChar = true; dialSel(); return;
            case VK_SPACE:
                eatChar = true;
                if (dirSel < n) {
                    S.book.entries[dirSel].tagged = !S.book.entries[dirSel].tagged;
                    if (dirSel < n - 1) ++dirSel;
                }
                return;
            case VK_INSERT: editEntry(-1); return;
            case VK_DELETE:
                if (dirSel < n)
                    askYN(U("Delete ") + U8s(S.book.entries[dirSel].name) + U(" (Y/N)? "), [this](bool y) {
                        if (!y || dirSel >= (int)S.book.entries.size()) return;
                        S.book.entries.erase(S.book.entries.begin() + dirSel);
                        dirSel = std::max(0, std::min(dirSel, (int)S.book.entries.size() - 1));
                        S.savePhonebook();
                    });
                return;
            default: return;
        }
    }
    void dirChar(char32_t c) {
        switch (upc(c)) {
            case U'D': dialSel(); return;
            case U'E': if (dirSel < (int)S.book.entries.size()) editEntry(dirSel); return;
            case U'A': editEntry(-1); return;
            case U'R':
                tm = TM_NONE;
                if (!S.dialQueue()) {
                    tm = TM_DIR;
                    S.say("No entries tagged (Space tags)");
                }
                return;
            case U'M':
                tm = TM_NONE;
                termAlt('M');
                return;
            case U'F':
                ask(U("Find: "), U(""), [this](const std::u32string& v) {
                    std::string f = toUtf8(upper(v));
                    int n = (int)S.book.entries.size();
                    for (int k = 1; k <= n; ++k) {
                        int i = (dirSel + k) % n;
                        std::string nm = toUtf8(upper(U8s(S.book.entries[i].name + " " + S.book.entries[i].address)));
                        if (nm.find(f) != std::string::npos) {
                            dirSel = i;
                            return;
                        }
                    }
                    S.say("Not found");
                });
                return;
            case U'T': {  // the directory as a text file in the editor
                tm = TM_NONE;
                termMode = false;
                std::wstring err;
                if (!A.open(utf8ToW(S.fonPath()), 0, err)) error(err);
                else say(U("The dialing directory: save it (Alt-S) and press Alt-D to return"));
                return;
            }
            default: return;
        }
    }

    // ---------------------------------------------------------------- forms (entries, setup)
    std::vector<TField> form;
    std::string formTitle;
    int fSel = 0;
    bool fEdit = false;
    std::u32string fBuf;
    int fCur = 0;
    int formReturn = TM_NONE;
    std::function<void()> formOk;
    static TField fText(const char* label, const std::string& v, bool secret = false) {
        TField f;
        f.label = label;
        f.val = fromUtf8(v);
        if (secret) f.kind = TField::SECRET;
        return f;
    }
    static TField fChoice(const char* label, std::vector<std::string> ch, const std::string& v) {
        TField f;
        f.label = label;
        f.kind = TField::CHOICE;
        f.choices = std::move(ch);
        for (int i = 0; i < (int)f.choices.size(); ++i)
            if (upper(fromUtf8(f.choices[i])) == upper(fromUtf8(v))) f.ci = i;
        return f;
    }
    std::string fval(int i) const {
        const TField& f = form[i];
        if (f.kind == TField::CHOICE) return f.choices[f.ci];
        std::string v = toUtf8(f.val);
        while (!v.empty() && v.back() == ' ') v.pop_back();
        return v;
    }
    void openForm(const std::string& title, std::vector<TField> f, std::function<void()> ok) {
        formReturn = tm;
        formTitle = title;
        form = std::move(f);
        fSel = 0;
        fEdit = false;
        formOk = std::move(ok);
        tm = TM_FORM;
    }
    void drawForm(Screen& s) {
        int lw = 0;
        for (const TField& f : form) lw = std::max(lw, (int)f.label.size());
        int w = std::min(W - 2, 72), h = (int)form.size() + 4;
        box(s, w, h, U8s(formTitle));
        int vx = boxX + 3 + lw + 2, vw = w - (vx - boxX) - 2;
        for (int i = 0; i < (int)form.size(); ++i) {
            const TField& f = form[i];
            int y = boxY + 2 + i;
            s.text(boxX + 3, y, U8s(f.label + ":"), P.box);
            std::u32string v = f.kind == TField::CHOICE ? U8s(f.choices[f.ci]) : f.val;
            if (f.kind == TField::SECRET && !(fEdit && i == fSel)) v = std::u32string(v.size(), U'*');
            bool sel = i == fSel;
            if (sel && fEdit) {
                int sc = std::max(0, fCur - vw + 1);
                s.fill(vx, y, vw, 1, U' ', P.input);
                s.text(vx, y, fBuf.substr(std::min((size_t)sc, fBuf.size())), P.input, vw);
                s.curX = vx + fCur - sc;
                s.curY = y;
                s.curOn = true;
                s.curBlock = false;
                continue;
            }
            uint8_t at = sel ? P.boxHi : P.box;
            if (sel) s.fill(vx, y, std::min(vw, std::max(1, (int)v.size())), 1, U' ', at);
            s.text(vx, y, v, at, vw);
            if (sel && f.kind == TField::CHOICE) s.text(std::min(vx + (int)v.size() + 1, vx + vw - 6), y, "(Space)", P.boxDim);
        }
        s.text(boxX + 2, boxY + h - 1, " Enter edits / saves  Up/Down move  Space choices  Esc cancels ", P.boxDim, w - 4);
    }
    void formKey(const Key& k) {
        int n = (int)form.size();
        TField& f = form[fSel];
        if (fEdit) {
            switch (k.vk) {
                case VK_ESCAPE: eatChar = true; fEdit = false; return;
                case VK_RETURN:
                case VK_TAB:
                case VK_UP:
                case VK_DOWN:
                    eatChar = k.vk == VK_RETURN || k.vk == VK_TAB;
                    f.val = fBuf;
                    fEdit = false;
                    if (k.vk == VK_UP) fSel = (fSel + n - 1) % n;
                    else fSel = (fSel + 1) % n;
                    return;
                case VK_LEFT: if (fCur > 0) --fCur; return;
                case VK_RIGHT: if (fCur < (int)fBuf.size()) ++fCur; return;
                case VK_HOME: fCur = 0; return;
                case VK_END: fCur = (int)fBuf.size(); return;
                case VK_BACK: eatChar = true; if (fCur > 0) fBuf.erase(--fCur, 1); return;
                case VK_DELETE: if (fCur < (int)fBuf.size()) fBuf.erase(fCur, 1); return;
                default: return;
            }
        }
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; tm = formReturn; return;
            case VK_UP: fSel = (fSel + n - 1) % n; return;
            case VK_DOWN:
            case VK_TAB: eatChar = true; fSel = (fSel + 1) % n; return;
            case VK_SPACE:
            case VK_RIGHT:
                if (f.kind == TField::CHOICE) {
                    f.ci = (f.ci + 1) % (int)f.choices.size();
                    eatChar = true;
                }
                return;
            case VK_LEFT:
                if (f.kind == TField::CHOICE) f.ci = (f.ci + (int)f.choices.size() - 1) % (int)f.choices.size();
                return;
            case VK_RETURN:
                eatChar = true;
                if (f.kind != TField::CHOICE && !(k.ctrl)) {
                    fEdit = true;
                    fBuf = f.val;
                    fCur = (int)fBuf.size();
                    return;
                }
                [[fallthrough]];
            case FK(10): {
                tm = formReturn;
                auto ok = formOk;
                if (ok) ok();
                return;
            }
            default: return;
        }
    }
    void formChar(char32_t c) {
        if (c < 32) return;
        TField& f = form[fSel];
        if (fEdit) {
            fBuf.insert(fBuf.begin() + fCur++, c);
            return;
        }
        if (f.kind == TField::CHOICE) {
            for (int i = 0; i < (int)f.choices.size(); ++i)
                if (!f.choices[i].empty() && upc((char32_t)(unsigned char)f.choices[i][0]) == upc(c)) f.ci = i;
            return;
        }
        if (c == U' ') return;
        fEdit = true;  // typing replaces
        fBuf = std::u32string(1, c);
        fCur = 1;
    }
    std::vector<std::string> protoNames() {
        std::vector<std::string> v;
        for (int p = 0; p < XP_COUNT; ++p) v.push_back(protoName(p));
        return v;
    }
    void editEntry(int i) {
        DialEntry e;
        if (i >= 0) e = S.book.entries[i];
        else {
            e.emulation = S.cfg.get("Emulation");
            e.protocol = S.cfg.get("Protocol");
        }
        std::vector<TField> f = {fText("Name", e.name),
                                 fText("Address / number", e.address),
                                 fChoice("Type", {"Telnet", "Raw", "Modem", "Serial"}, e.type),
                                 fChoice("Emulation", {"ANSI", "VT100", "VT102", "AVATAR", "TTY"}, e.emulation),
                                 fChoice("Protocol", protoNames(), e.protocol),
                                 fText("Script", e.script),
                                 fText("User name", e.user),
                                 fText("Password", e.password, true),
                                 fText("Baud (modem/serial)", e.baud ? std::to_string(e.baud) : std::string()),
                                 fText("Notes", e.notes)};
        openForm(i >= 0 ? "Edit Entry" : "Add Entry", f, [this, i, e]() mutable {
            if (fval(0).empty() || fval(1).empty()) {
                S.say("An entry needs a name and an address");
                return;
            }
            e.name = fval(0);
            e.address = fval(1);
            e.type = fval(2);
            e.emulation = fval(3);
            e.protocol = fval(4);
            e.script = fval(5);
            e.user = fval(6);
            e.password = fval(7);
            e.baud = std::atoi(fval(8).c_str());
            e.notes = fval(9);
            if (i >= 0 && i < (int)S.book.entries.size()) S.book.entries[i] = e;
            else {
                S.book.entries.push_back(e);
                dirSel = (int)S.book.entries.size() - 1;
            }
            S.savePhonebook();
        });
    }
    void openSetup() {
        TermConfig& c = S.cfg;
        std::vector<std::string> ports = listComPorts();
        if (ports.empty()) ports = {"COM1", "COM2", "COM3", "COM4"};
        bool have = false;
        for (auto& p : ports) have = have || p == c.get("ModemPort");
        if (!have) ports.insert(ports.begin(), c.get("ModemPort"));
        std::vector<TField> f = {
            fText("Download folder", c.get("DownloadDir").empty() ? S.downloadDir() : c.get("DownloadDir")),
            fText("Upload folder", c.get("UploadDir").empty() ? S.uploadDir() : c.get("UploadDir")),
            fChoice("Default emulation", {"ANSI", "VT100", "VT102", "AVATAR", "TTY"}, c.get("Emulation")),
            fChoice("Default protocol", protoNames(), c.get("Protocol")),
            fChoice("Zmodem auto-download", {"No", "Yes"}, c.num("AutoZmodem") ? "Yes" : "No"),
            fChoice("Local echo", {"No", "Yes"}, c.num("LocalEcho") ? "Yes" : "No"),
            fChoice("ANSI music", {"No", "Yes"}, c.num("AnsiMusic") ? "Yes" : "No"),
            fChoice("Enter sends CR LF", {"No", "Yes"}, c.num("CrLf") ? "Yes" : "No"),
            fChoice("Backspace sends DEL", {"No", "Yes"}, c.num("BackspaceDel") ? "Yes" : "No"),
            fChoice("iCE colours", {"No", "Yes"}, c.num("IceColors") ? "Yes" : "No"),
            fText("Scrollback lines", c.get("Scrollback")),
            fChoice("Modem port", ports, c.get("ModemPort")),
            fChoice("Modem speed", {"300", "1200", "2400", "9600", "14400", "19200", "28800", "38400", "57600", "115200"}, c.get("ModemBaud")),
            fText("Modem init string", c.get("InitString")),
            fText("Dial command", c.get("DialPrefix")),
            fText("Host mode port", c.get("HostPort")),
        };
        openForm(isPC() ? "SETUP MENU" : "Setup", f, [this]() {
            TermConfig& c = S.cfg;
            c.set("DownloadDir", fval(0));
            c.set("UploadDir", fval(1));
            c.set("Emulation", fval(2));
            c.set("Protocol", fval(3));
            c.set("AutoZmodem", fval(4) == "Yes" ? 1 : 0);
            c.set("LocalEcho", fval(5) == "Yes" ? 1 : 0);
            c.set("AnsiMusic", fval(6) == "Yes" ? 1 : 0);
            c.set("CrLf", fval(7) == "Yes" ? 1 : 0);
            c.set("BackspaceDel", fval(8) == "Yes" ? 1 : 0);
            c.set("IceColors", fval(9) == "Yes" ? 1 : 0);
            c.set("Scrollback", std::max(100, std::atoi(fval(10).c_str())));
            c.set("ModemPort", fval(11));
            c.set("ModemBaud", fval(12));
            c.set("InitString", fval(13));
            c.set("DialPrefix", fval(14));
            c.set("HostPort", std::max(1, std::atoi(fval(15).c_str())));
            S.saveConfig();
            S.applyConfig();
            S.say("Setup saved");
        });
    }

    // ---------------------------------------------------------------- transfers
    bool protoUp = false;
    int protoSel = XP_ZMODEM;
    void openProto(bool up) {
        if (!S.online()) {
            S.say("Not connected: Alt-D dials");
            return;
        }
        protoUp = up;
        int p = -1;
        std::string def = S.entry >= 0 ? S.book.entries[S.entry].protocol : S.cfg.get("Protocol");
        for (int i = 0; i < XP_COUNT; ++i)
            if (upper(fromUtf8(protoName(i))) == upper(fromUtf8(def))) p = i;
        protoSel = p >= 0 ? p : XP_ZMODEM;
        if (!up && protoSel == XP_ASCII) protoSel = XP_ZMODEM;
        tm = TM_PROTO;
    }
    void drawProto(Screen& s) {
        int n = XP_COUNT;
        int w = 34, h = n + 4;
        box(s, w, h, protoUp ? (isPC() ? U("UPLOAD FILES") : U("Upload")) : (isPC() ? U("DOWNLOAD FILES") : U("Download")));
        for (int i = 0; i < n; ++i) {
            bool dis = !protoUp && i == XP_ASCII;
            bool sel = i == protoSel;
            int y = boxY + 2 + i;
            uint8_t at = sel ? P.boxHi : dis ? P.boxDim : P.box;
            s.fill(boxX + 1, y, w - 2, 1, U' ', at);
            s.put(boxX + 3, y, (char32_t)protoKey(i), sel ? at : P.boxKey);
            s.text(boxX + 6, y, protoName(i), at);
        }
    }
    void protoKeyIn(const Key& k) {
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; tm = TM_NONE; return;
            case VK_UP: protoSel = (protoSel + XP_COUNT - 1) % XP_COUNT; return;
            case VK_DOWN: protoSel = (protoSel + 1) % XP_COUNT; return;
            case VK_RETURN: eatChar = true; protoChosen(protoSel); return;
            default: return;
        }
    }
    void protoChar(char32_t c) {
        int p = protoByKey((char)upc(c));
        if (p >= 0) protoChosen(p);
    }
    void protoChosen(int p) {
        if (!protoUp && p == XP_ASCII) {
            S.say("ASCII is for uploads only (use Alt-L capture to save text)");
            return;
        }
        tm = TM_NONE;
        if (protoUp) {
            askUploadFiles(p);
            return;
        }
        if (protoBatch(p)) {
            std::string err;
            if (!S.download(p, "", err)) S.say(err);
            return;
        }
        ask(U("File name to receive: "), U(""), [this, p](const std::u32string& v) {
            std::string err;
            std::string name = toUtf8(v);
            if (name.empty()) return;
            if (!S.download(p, name, err)) S.say(err);
        });
    }
    void askUploadFiles(int p) {
        std::u32string def = U8s(S.uploadDir() + "\\");
        ask(U8s(std::string("Files to send (") + protoName(p) + ", wildcards allowed): "), def, [this, p](const std::u32string& v) {
            std::wstring spec = toW(v);
            if (spec.size() < 2 || (spec[1] != L':' && spec[0] != L'\\')) spec = utf8ToW(S.uploadDir()) + L"\\" + spec;
            std::vector<std::string> files;
            if (spec.find_first_of(L"*?") != std::wstring::npos) {
                std::wstring dir = dirOf(spec);
                for (const DirEntry& d : listDir(dir, fileNameOf(spec)))
                    if (!d.dir) files.push_back(wToUtf8(dir + L"\\" + d.name));
            } else if (!spec.empty()) {
                files.push_back(wToUtf8(spec));
            }
            if (files.empty()) {
                S.say("No files match");
                return;
            }
            if (!protoBatch(p) && files.size() > 1) files.resize(1);
            std::string err;
            if (!S.upload(p, files, err)) S.say(err);
        });
        pr.fresh = false;  // typing adds to the folder
    }
    void drawXfer(Screen& s) {
        if (!S.xfer) {
            tm = TM_NONE;
            return;
        }
        const Transfer& x = *S.xfer;
        const XferStatus& st = x.st;
        int w = 60, h = 16;
        std::string title = std::string(protoName(x.proto)) + (x.sending ? " Upload" : " Download");
        if (isPC()) title = toUtf8(upper(U8s(title)));
        box(s, w, h, U8s(title));
        int lx = boxX + 3, vx = boxX + 20, y = boxY + 2;
        auto row = [&](const char* l, const std::string& v) {
            s.text(lx, y, l, P.box);
            s.text(vx, y, U8s(v), P.boxKey, w - (vx - boxX) - 2);
            ++y;
        };
        unsigned long long secs = (GetTickCount64() - S.xferStart) / 1000;
        char el[32];
        std::snprintf(el, sizeof el, "%02llu:%02llu", secs / 60, secs % 60);
        int cps = S.cps();
        std::string eta = "";
        if (cps > 0 && st.total > st.bytes) {
            unsigned long long r = (st.total - st.bytes) / (unsigned long long)cps;
            char b[32];
            std::snprintf(b, sizeof b, "%02llu:%02llu", r / 60, r % 60);
            eta = b;
        }
        row("File:", st.file.empty() ? std::string("(waiting)") : st.file);
        row("Size:", st.total ? std::to_string(st.total) : std::string("unknown"));
        row("Bytes:", std::to_string(st.bytes) + (st.start ? " (resumed at " + std::to_string(st.start) + ")" : ""));
        row("Files:", std::to_string(st.filesDone) + (st.filesTotal ? " of " + std::to_string(st.filesTotal) : ""));
        row("Throughput:", std::to_string(cps) + " cps");
        row("Elapsed / left:", std::string(el) + (eta.empty() ? "" : " / " + eta));
        row("Block size:", st.block ? std::to_string(st.block) : std::string("-"));
        row("Check:", st.check.empty() ? std::string("-") : st.check);
        row("Errors:", std::to_string(st.errors));
        row("Last message:", st.message);
        // the progress bar
        int bw = w - 6;
        int fillN = st.total ? (int)std::min<uint64_t>(bw, st.bytes * (uint64_t)bw / st.total) : 0;
        int by = boxY + h - 3;
        for (int i = 0; i < bw; ++i) s.put(boxX + 3 + i, by, i < fillN ? 0x2588 : 0x2591, P.boxKey);
        if (x.done)
            s.text(boxX + 3, boxY + h - 2, U8s(std::string(x.ok ? "Transfer complete." : "Transfer FAILED.") + "  Press any key"), P.boxTitle, w - 6);
        else
            s.text(boxX + 3, boxY + h - 2, "Esc aborts the transfer", P.boxDim, w - 6);
    }
    void xferKey(const Key& k) {
        if (!S.xfer || S.xfer->done) {
            eatChar = true;
            S.xferShow = false;
            tm = TM_NONE;
            return;
        }
        if (k.vk == VK_ESCAPE || (k.ctrl && k.vk == 'X')) {
            eatChar = true;
            askYN(U("Abort the transfer (Y/N)? "), [this](bool y) {
                if (y) S.cancelXfer();
            });
        }
    }

    // ---------------------------------------------------------------- scrollback
    int backOff = 0;
    void openBack() {
        if (S.term.back.empty()) {
            S.say("Nothing in the scrollback yet");
            return;
        }
        tm = TM_BACK;
        backOff = std::min((int)S.term.back.size(), std::max(1, termRows() / 2));
    }
    void backKey(const Key& k) {
        int nb = (int)S.term.back.size(), page = std::max(1, termRows() - 1);
        switch (k.vk) {
            case VK_UP: backOff = std::min(nb, backOff + 1); break;
            case VK_DOWN: backOff = std::max(0, backOff - 1); break;
            case VK_PRIOR: backOff = std::min(nb, backOff + page); break;
            case VK_NEXT: backOff = std::max(0, backOff - page); break;
            case VK_HOME: backOff = nb; break;
            case VK_END: backOff = 0; break;
            default:
                eatChar = true;
                backOff = 0;
                break;
        }
        if (backOff == 0) tm = TM_NONE;
    }
    std::u32string backText() { return U("SCROLLBACK  ") + itou(backOff) + U(" lines up  (Up/Down PgUp/PgDn, Esc returns)"); }

    // ---------------------------------------------------------------- dialing box
    void drawDialing(Screen& s) {
        int w = 54, h = 9;
        bool pc = isPC();
        box(s, w, h, pc ? U("DIALING") : U("Dialing"));
        int lx = boxX + 3, vx = boxX + 16, y = boxY + 2;
        unsigned long long secs = (GetTickCount64() - S.phaseSince) / 1000;
        auto row = [&](const char* l, const std::string& v) {
            s.text(lx, y, l, P.box);
            s.text(vx, y, U8s(v), P.boxKey, w - 19);
            ++y;
        };
        row("Calling:", S.connName);
        row("Address:", S.connAddr + "  (" + S.connType + ")");
        std::string what = S.phase == Session::REDIAL_WAIT ? "Waiting to redial" : S.phase == Session::MODEM_INIT ? "Initializing modem"
                                                                                  : S.phase == Session::MODEM_DIAL ? "Dialing" : "Connecting";
        row("Status:", what + "  " + std::to_string(secs) + "s");
        row("Attempt:", std::to_string(S.attempt) + " of " + std::to_string(S.maxAttempts) +
                            (S.queue.empty() ? "" : "   (" + std::to_string(S.queue.size()) + " more tagged)"));
        row("Last result:", S.lastError.empty() ? std::string("-") : S.lastError);
        s.text(boxX + 3, boxY + h - 2, "Esc cancels", P.boxDim);
    }
};

// ==================================================================== QModem 4.5
class QModemTheme : public CommLook {
public:
    explicit QModemTheme(App& a) : CommLook(a, kBrands[K_QMODEM]) {}
    const wchar_t* name() const override { return L"QModem 4.5"; }

protected:
    void textRect(int& x, int& y, int& w, int& h) override {
        x = 0;
        y = 0;
        w = W;
        h = H - 1;
    }
    void drawChrome(Screen& s) override { s.clear(P.text); }
    void drawTermStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.status);
        if (tm == TM_BACK) {
            s.text(1, y, backText(), P.statusHi, W - 2);
            return;
        }
        std::vector<std::u32string> f = {U("QModem"), U8s(emuName(S.term.emu)), speedText(),
                                         lineState() + (S.online() ? U(" ") + U8s(S.elapsed()) : U(""))};
        if (S.capturing()) f.push_back(U("Capture"));
        if (S.localEcho) f.push_back(U("Echo"));
        std::u32string m = statusMsg();
        if (!m.empty()) f.push_back(m);
        else if (S.online()) f.push_back(U8s(S.connName));
        std::u32string right = std::u32string(U"Alt-Z: Help \x2502 ") + clock() + U(" ");
        int rx = W - (int)right.size();
        int x = 1;
        for (size_t i = 0; i < f.size(); ++i) {
            if (i) {
                s.put(x, y, 0x2502, P.statusSep);
                x += 2;
            }
            if (x >= rx - 2) break;
            x += s.text(x, y, f[i], i == 0 ? P.statusHi : P.status, std::max(0, rx - 2 - x));
            x += 1;
        }
        if (rx > 0) {
            s.put(rx - 2, y, 0x2502, P.statusSep);
            s.text(rx, y, right, P.status);
            s.text(rx, y, U("Alt-Z"), P.statusHi);
        }
    }
    std::vector<LRect> statusHits;
    void drawStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.status);
        statusHits.clear();
        if (!msg.empty()) {
            s.text(1, y, fitMsg(msg, W - 2), P.statusHi, W - 2);
            return;
        }
        Editor& e = E();
        std::vector<std::u32string> f;
        if (statusFmt == 0) {
            f = {U("QModem"), U("EDIT"), docName(e) + (e.doc->dirty ? U("*") : U("")),
                 U("Ln ") + itou(e.cur.p + 1) + U(" Col ") + itou(e.curCol() + 1), e.overwrite ? U("Ovr") : U("Ins"),
                 wrap ? U("Wrap") : U("NoWrap"), U("Offline")};
        } else {
            f = {U("ANSI"), U("2400 N81"), U("FDX"), U("Offline"), docName(e) + (e.doc->dirty ? U("*") : U("")),
                 itou(e.cur.p + 1) + U(":") + itou(e.curCol() + 1)};
        }
        std::u32string right = std::u32string(U"Alt-Z: Help \x2502 ") + clock() + U(" ");
        int rx = W - (int)right.size();
        // drop fields from the right until the line fits
        auto width = [&]() {
            int n = 1;
            for (size_t i = 0; i < f.size(); ++i) n += (int)f[i].size() + (i ? 3 : 1);
            return n;
        };
        while (f.size() > 2 && width() > rx - 1) f.erase(f.end() - 2);  // keep the last (Offline)
        int x = 1;
        for (size_t i = 0; i < f.size(); ++i) {
            if (i) {
                s.put(x, y, 0x2502, P.statusSep);
                x += 2;
            }
            x += s.text(x, y, f[i], i == 0 ? P.statusHi : P.status, std::max(0, rx - 1 - x));
            x += 1;
        }
        if (rx > 0) {
            s.put(rx - 2, y, 0x2502, P.statusSep);
            s.text(rx, y, right, P.status);
            s.text(rx, y, U("Alt-Z"), P.statusHi);
            s.put(rx + 12, y, 0x2502, P.statusSep);
            statusHits.push_back({rx, y, 11, C_HELP});
        }
    }
    bool chromeClick(int x, int y) override {
        for (const LRect& r : statusHits)
            if (y == r.y && x >= r.x && x < r.x + r.w) {
                run(r.cmd);
                return true;
            }
        return false;
    }
};

// ==================================================================== PC-Talk III / ProComm
// editor looks with one status line at the bottom, like QModem 4.5
class StatusLook : public CommLook {
public:
    StatusLook(App& a, int k) : CommLook(a, kBrands[k]) {}
    StatusLook(App& a, const Brand& b) : CommLook(a, b) {}
    const wchar_t* name() const override { return kind == K_PCTALK ? L"PC-Talk III" : kind == K_PCPLUS ? L"ProComm Plus" : L"ProComm"; }

protected:
    void textRect(int& x, int& y, int& w, int& h) override {
        x = 0;
        y = 0;
        w = W;
        h = H - 1;
    }
    void drawChrome(Screen& s) override { s.clear(P.text); }
    void drawTermStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.status);
        if (tm == TM_BACK) {
            s.text(1, y, backText(), P.statusHi, W - 2);
            return;
        }
        std::u32string m = statusMsg();
        if (kind == K_PCTALK) {
            std::vector<std::u32string> f = {U("PC-TALK III"), lineState() + (S.online() ? U(" ") + U8s(S.elapsed()) : U("")),
                                             S.localEcho ? U("Echo ON") : U("Echo OFF"), S.capturing() ? U("Capture ON") : U("Capture OFF"),
                                             U8s(emuName(S.term.emu)), m.empty() ? U("F1=Commands") : m};
            int x = 1;
            for (const auto& t : f) {
                if (x >= W - 1) break;
                x += s.text(x, y, t, P.status, W - 1 - x) + 3;
            }
            return;
        }
        // ProComm
        std::vector<std::u32string> f = {U("ALT-Z FOR HELP")};
        if (!m.empty()) f.push_back(upper(m));
        else {
            f.push_back(U8s(emuName(S.term.emu)));
            f.push_back(S.localEcho ? U("HDX") : U("FDX"));
            f.push_back(upper(speedText()));
            f.push_back(S.capturing() ? U("LOG OPEN") : U("LOG CLOSED"));
            f.push_back(U("PRINT OFF"));
        }
        f.push_back(S.online() ? U("ON-LINE ") + U8s(S.elapsed()) : S.dialing() ? U("DIALING") : U("OFF-LINE"));
        auto width = [&]() {
            int n = 1;
            for (const auto& t : f) n += (int)t.size() + 3;
            return n;
        };
        while (f.size() > 3 && width() > W) f.erase(f.end() - 2);
        int x = 1;
        for (size_t i = 0; i < f.size(); ++i) {
            if (i) {
                s.put(x, y, 0x2502, P.statusSep);
                x += 2;
            }
            if (x >= W - 1) break;
            x += s.text(x, y, f[i], i == 0 ? P.statusHi : P.status, std::max(0, W - x - 1)) + 1;
        }
    }
    bool helpHit = false;
    void drawStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.status);
        if (!msg.empty()) {
            s.text(1, y, fitMsg(msg, W - 2), P.statusHi, W - 2);
            return;
        }
        Editor& e = E();
        std::u32string file = docName(e) + (e.doc->dirty ? U("*") : U(""));
        std::vector<std::u32string> f;
        if (kind == K_PCTALK) {
            if (statusFmt == 0)
                f = {U("PC-TALK III"), file, U("Line ") + itou(e.cur.p + 1) + U("  Col ") + itou(e.curCol() + 1),
                     e.overwrite ? U("Overtype") : U("Insert"), U("F1=Commands")};
            else
                f = {U("PC-TALK III"), U("1200 E-7-1"), U("Echo OFF"), U("Off-line"), U("F1=Commands")};
            int x = 1;
            for (const auto& t : f) {
                if (x >= W - 1) break;
                x += s.text(x, y, t, P.status, W - 1 - x) + 3;
            }
            return;
        }
        // ProComm
        if (statusFmt == 0)
            f = {U("ALT-Z FOR HELP"), U("EDIT"), upper(file), U("LINE ") + itou(e.cur.p + 1) + U(" COL ") + itou(e.curCol() + 1),
                 e.overwrite ? U("OVERTYPE") : U("INSERT"), wrap ? U("WRAP") : U("NO WRAP"), U("OFF-LINE")};
        else
            f = {U("ALT-Z FOR HELP"), U("ANSI"), U("FDX"), U("2400 N81"), U("LOG CLOSED"), U("PRINT OFF"), U("OFF-LINE")};
        auto width = [&]() {
            int n = 1;
            for (const auto& t : f) n += (int)t.size() + 3;
            return n;
        };
        while (f.size() > 3 && width() > W) f.erase(f.end() - 2);
        int x = 1;
        for (size_t i = 0; i < f.size(); ++i) {
            if (i) {
                s.put(x, y, 0x2502, P.statusSep);
                x += 2;
            }
            x += s.text(x, y, f[i], i == 0 ? P.statusHi : P.status, std::max(0, W - x - 1)) + 1;
        }
    }
    bool chromeClick(int x, int y) override {
        if (y == H - 1 && x < 16) {
            run(C_HELP);
            return true;
        }
        return false;
    }
};

// ==================================================================== QModemPro
class QModemProTheme : public CommLook {
public:
    explicit QModemProTheme(App& a) : CommLook(a, kBrands[K_QMPRO]) {}
    const wchar_t* name() const override { return L"QModemPro"; }

protected:
    void textRect(int& x, int& y, int& w, int& h) override {
        x = 1;
        y = 2;
        w = W - 3;  // frame left, scroll bar right
        h = H - 4;  // menu bar, frame top, frame bottom, status bar
    }
    void drawChrome(Screen& s) override {
        s.clear(P.desk, 0x2591);
        drawMenuBar(s, modal == MD_MENU);
        Editor& e = E();
        int y0 = 1, h = H - 2;
        s.fill(0, y0, W, h, U' ', P.text);
        s.box(0, y0, W, h, P.frameAct, true);
        s.text(2, y0, std::u32string(U"[\x25A0]"), P.frameAct);
        std::u32string t = U" " + docName(e, true) + U" ";
        if ((int)t.size() > W - 16) t = U" " + docName(e) + U" ";
        s.text(std::max(6, (W - (int)t.size()) / 2), y0, t, P.title, W - 12);
        std::u32string num = itou(A.curEd + 1);
        s.text(W - 4 - (int)num.size(), y0, num, P.frameAct);
        s.text(W - 4, y0, std::u32string(U"[\x2195]"), P.frameAct);
        std::u32string pos = U(" ") + itou(e.cur.p + 1) + U(":") + itou(e.curCol() + 1) + U(" ");
        s.text(3, y0 + h - 1, (e.doc->dirty ? std::u32string(U"\x263C") : std::u32string(U"\x2550")) + pos, P.frameAct);
    }
    void drawTermStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.bar);
        if (tm == TM_BACK) {
            s.text(1, y, backText(), P.bar, W - 2);
            return;
        }
        std::u32string right = U8s(emuName(S.term.emu)) + std::u32string(U" \x2502 ") + lineState() +
                               (S.online() ? U(" ") + U8s(S.elapsed()) : U("")) + (S.capturing() ? std::u32string(U" \x2502 Capture") : U("")) + U(" ");
        std::u32string m = statusMsg();
        int rx = W - (int)right.size();
        if (!m.empty()) s.text(1, y, m, P.bar, std::max(0, rx - 2));
        else {
            int x = 1;
            const char* keys[][2] = {{"Alt-Z", "Help"}, {"Alt-D", "Dial"}, {"PgUp", "Send"}, {"PgDn", "Receive"}, {"Alt-H", "Hang up"}, {"Alt-V", "Editor"}};
            for (auto& k : keys) {
                if (x + 14 > rx) break;
                x += s.text(x, y, k[0], P.barKey);
                x += s.text(x + 1, y, k[1], P.bar) + 3;
            }
        }
        if (rx > 0) s.text(rx, y, right, P.bar);
    }
    void drawFrameExtras(Screen& s) override {
        Editor& e = E();
        int x = W - 1, y0 = ty, h = th;
        if (h < 3) return;
        s.put(x, y0, 0x25B2, P.scroll);
        s.put(x, y0 + h - 1, 0x25BC, P.scroll);
        for (int y = y0 + 1; y < y0 + h - 1; ++y) s.put(x, y, 0x2592, P.scroll);
        int n = std::max(1, (int)e.lay.lines.size() - 1);
        int pos = y0 + 1 + (int)((long long)e.lay.lineOf(e.cur) * std::max(0, h - 3) / n);
        s.put(x, std::min(pos, y0 + h - 2), 0x25A0, P.scroll);
    }
    void drawStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.bar);
        if (!msg.empty()) {
            s.text(1, y, fitMsg(msg, W - 2), P.bar, W - 2);
            return;
        }
        if (modal == MD_MENU) {
            s.text(1, y, "\x18\x19 choose   Enter selects   \x1B\x1A next menu   Esc closes", P.bar);
            return;
        }
        int x = 1;
        const char* keys[][2] = {{"F1", "Help"}, {"F2", "Save"}, {"F3", "Open"}, {"F7", "Find"}, {"F10", "Menu"}, {"Alt-X", "Exit"}};
        for (auto& k : keys) {
            x += s.text(x, y, k[0], P.barKey);
            x += s.text(x + 1, y, k[1], P.bar) + 3;
        }
        Editor& e = E();
        std::u32string right = (e.overwrite ? U("Ovr") : U("Ins")) + std::u32string(U" \x2502 ") + (wrap ? U("Wrap") : U("    ")) + std::u32string(U" \x2502 Offline ");
        if (W - (int)right.size() > x) s.text(W - (int)right.size(), y, right, P.bar);
    }
    bool chromeClick(int x, int y) override {
        if (y == H - 1) {  // status bar keys
            if (x < 9) run(C_HELP);
            else if (x < 18) run(C_SAVE);
            else if (x < 27) run(C_OPEN);
            else if (x < 36) run(C_FIND);
            else if (x < 46) openMenu(menuSel);
            else if (x < 57) run(C_EXIT);
            return true;
        }
        if (y == 1 && x >= 2 && x <= 4) {
            run(C_CLOSE);
            return true;
        }
        if (x == W - 1 && y >= ty && y < ty + th) {  // scroll bar
            Editor& e = E();
            if (y == ty) onWheel(-1);
            else if (y == ty + th - 1) onWheel(1);
            else if (y < ty + th / 2) e.pageUp(th - 1, false);
            else e.pageDown(th - 1, false);
            return true;
        }
        return false;
    }
};

}  // namespace

// ==================================================================== Telix
// Telix (deltaComm / Colin Sampaleanu and Greg Quinn, 1986-): the terminal with Telix's status bar,
// its dialing directory and SALT scripts (.SLT, run by Session's Salt) beside the .SCR ones.
const Brand kTelixBrand = {K_TELIX, "tlx.", kHelp, kHelpN, "Telix Editor - Command Summary", "Telix", "Telix editor   Alt-Z: commands",
                           "Telix - look", "after Telix by deltaComm Development (1986-)", "Telix", nullptr};
const TermCmd kTelixCmds[] = {
    {"Alt-D", "Dialing directory", 'D'},       {"Alt-M", "Manual dial", 'M'},
    {"Alt-R", "Redial (tagged entries)", 'R'}, {"Alt-H", "Hang-up", 'H'},
    {"PgUp", "Send files (upload)", 0},        {"PgDn", "Receive files (download)", 0},
    {"Alt-L", "Capture file", 'L'},            {"Alt-B", "Scroll-back buffer", 'B'},
    {"Alt-E", "Local echo (half duplex)", 'E'},{"Alt-C", "Clear screen", 'C'},
    {"Alt-T", "Terminal emulation", 'T'},      {"Alt-G", "Run script (.SLT / .SCR)", 'G'},
    {"Alt-K", "Send break", 'K'},              {"Alt-W", "Host mode (wait for call)", 'W'},
    {"Alt-O", "Configuration", 'O'},           {"Alt-V", "Edit a file", 'V'},
    {"Alt-I", "Program information", 'I'},     {"Alt-X", "Exit Telix", 'X'},
};

class TelixTheme : public CommLook {
public:
    explicit TelixTheme(App& a) : CommLook(a, kTelixBrand) {}
    const wchar_t* name() const override { return L"Telix"; }

protected:
    const TermCmd* termCmds(int& n) const override {
        n = (int)(sizeof kTelixCmds / sizeof *kTelixCmds);
        return kTelixCmds;
    }
    std::string termHelpTitle() const override { return "Telix Command Summary"; }
    void termAlt(int vk) override {
        switch (vk) {
            case 'O': CommLook::termAlt('S'); return;    // Configuration
            case 'W': CommLook::termAlt('Q'); return;    // host mode
            case 'Q': CommLook::termAlt('X'); return;    // quit
            default: CommLook::termAlt(vk); return;
        }
    }
    void textRect(int& x, int& y, int& w, int& h) override {
        x = 0;
        y = 0;
        w = W;
        h = H - 1;
    }
    void drawChrome(Screen& s) override { s.clear(P.text); }
    // " Alt-Z for Help | ANSI-BBS | Telnet FDX | CP | SC | Offline "
    void drawTermStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.status);
        if (tm == TM_BACK) {
            s.text(1, y, backText(), P.statusHi, W - 2);
            return;
        }
        std::vector<std::u32string> f = {U("Alt-Z for Help"), U8s(emuName(S.term.emu)),
                                         speedText() + (S.localEcho ? U(" HDX") : U(" FDX")),
                                         S.capturing() ? U("CP") : U("  "), S.scriptRunning() ? U("SC") : U("  "),
                                         S.online() ? U("Online ") + U8s(S.elapsed()) : lineState()};
        std::u32string m = statusMsg();
        int need = 1;
        for (auto& t : f) need += (int)t.size() + 3;
        if (!m.empty() && need + (int)m.size() + 2 > W) f = {f[0]};   // a long message gets the line
        int x = 1;
        for (size_t i = 0; i < f.size(); ++i) {
            if (i) {
                s.put(x, y, 0x2502, P.statusSep);
                x += 2;
            }
            if (x >= W - 1) break;
            x += s.text(x, y, f[i], i == 0 ? P.statusHi : P.status, W - 1 - x) + 1;
        }
        if (!m.empty() && x < W - 4) {
            s.put(x, y, 0x2502, P.statusSep);
            s.text(x + 2, y, m, P.statusHi, W - x - 3);
        }
    }
    std::vector<LRect> statusHits;
    void drawStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.status);
        statusHits.clear();
        if (!msg.empty()) {
            s.text(1, y, fitMsg(msg, W - 2), P.statusHi, W - 2);
            return;
        }
        Editor& e = E();
        std::vector<std::u32string> f = {U("Alt-Z for Help"), U("Telix Editor"), docName(e) + (e.doc->dirty ? U("*") : U("")),
                                         U("Ln ") + itou(e.cur.p + 1) + U(" Col ") + itou(e.curCol() + 1),
                                         e.overwrite ? U("Over") : U("Ins"), U("Alt-D Terminal")};
        int x = 1;
        for (size_t i = 0; i < f.size(); ++i) {
            if (i) {
                s.put(x, y, 0x2502, P.statusSep);
                x += 2;
            }
            if (x >= W - 1) break;
            if (i == 0) statusHits.push_back({x, y, (int)f[0].size(), C_HELP});
            x += s.text(x, y, f[i], i == 0 ? P.statusHi : P.status, W - 1 - x) + 1;
        }
    }
    bool chromeClick(int x, int y) override {
        for (const LRect& r : statusHits)
            if (y == r.y && x >= r.x && x < r.x + r.w) {
                run(r.cmd);
                return true;
            }
        return false;
    }
    // the dialing directory, Telix's way: the entries above, the commands in a box below
    void drawDirectory(Screen& s) override {
        int w = std::min(W, 80), h = std::min(H - 1, 23);
        box(s, w, h, U(" Telix Dialing Directory "), (W - w) / 2, 0);
        int x0 = boxX + 1, y = boxY + 1;
        uint8_t hd = P.boxTitle;
        s.text(x0 + 1, y, " ##  Name", hd);
        s.text(x0 + 30, y, "Number / Address", hd);
        s.text(x0 + 51, y, "Type", hd);
        s.text(x0 + 58, y, "Script", hd);
        s.text(x0 + 68, y, "Total", hd);
        dirY0 = y + 1;
        int vis = h - 7;
        int n = (int)S.book.entries.size();
        if (dirSel < dirTop) dirTop = dirSel;
        if (dirSel >= dirTop + vis) dirTop = dirSel - vis + 1;
        for (int i = 0; i < vis && dirTop + i < n; ++i) {
            int k = dirTop + i;
            const DialEntry& e = S.book.entries[k];
            int yy = dirY0 + i;
            uint8_t at = k == dirSel ? P.boxHi : P.box;
            s.fill(x0, yy, w - 2, 1, U' ', at);
            s.put(x0 + 1, yy, e.tagged ? U'►' : U' ', at);
            char num[8];
            snprintf(num, sizeof num, "%3d", k + 1);
            s.text(x0 + 2, yy, num, at);
            s.text(x0 + 6, yy, U8s(e.name), at, 23);
            s.text(x0 + 30, yy, U8s(e.address), at, 20);
            s.text(x0 + 51, yy, U8s(e.type), at, 6);
            s.text(x0 + 58, yy, U8s(e.script), at, 9);
            s.text(x0 + 68, yy, itou(e.calls), at, 6);
        }
        if (n == 0) s.text(x0 + 2, dirY0, "(empty - Ins adds an entry)", P.boxDim);
        int fy = boxY + h - 5;
        s.fill(x0, fy, w - 2, 1, 0x2500, P.box);
        if (n > 0 && dirSel < n) {
            const DialEntry& e = S.book.entries[dirSel];
            std::string info = "Last call: " + (e.lastCall.empty() ? std::string("never") : e.lastCall) + "   Protocol: " + e.protocol +
                               "   Terminal: " + e.emulation;
            s.text(x0 + 2, fy + 1, U8s(info), P.boxDim, w - 4);
        }
        int kx = x0 + 2;
        for (const char* c : {"~D~ial", "~E~dit", "~F~ind", "~M~anual", "~R~edial tagged", "~T~ext"}) kx += s.hot(kx, fy + 2, c, P.box, P.boxKey) + 2;
        kx = x0 + 2;
        for (const char* c : {"~Space~ Tag", "~Ins~ Add", "~Del~ Delete", "~Enter~ Dial", "~Esc~ Exit"}) kx += s.hot(kx, fy + 3, c, P.box, P.boxKey) + 2;
    }
};


// ==================================================================== ProComm Plus 2 (Datastorm, 1991)
// ProComm's successor: the same terminal and status line, its own command menu and keys
const Brand kPCPlusBrand = {K_PCPLUS, "pcp.", kHelpPC, (int)(sizeof(kHelpPC) / sizeof(kHelpPC[0])), "PROCOMM PLUS EDITOR", "PROCOMM PLUS",
                            "PROCOMM PLUS editor   Press Alt-Z for help",
                            "PROCOMM PLUS - look", "after Datastorm Technologies' PROCOMM PLUS 2.01 (1991)", "PROCOMM PLUS", nullptr};
const TermCmd kPCPlusCmds[] = {
    {"Alt-D", "Dialing directory", 'D'},      {"Alt-M", "Manual dial", 'M'},
    {"Alt-R", "Redial", 'R'},                 {"Alt-H", "Hang up", 'H'},
    {"PgUp", "Send files", 0},                {"PgDn", "Receive files", 0},
    {"Alt-F1", "Log file on/off", 0},         {"Alt-F6", "Redisplay (scrollback)", 0},
    {"Alt-E", "Duplex (echo)", 'E'},          {"Alt-C", "Clear screen", 'C'},
    {"Alt-T", "Terminal emulation", 'T'},     {"Alt-F5", "Script files (.ASP)", 0},
    {"Alt-B", "Send break", 'B'},             {"Alt-Q", "Host mode", 'Q'},
    {"Alt-S", "Setup facility", 'S'},         {"Alt-P", "Line / port settings", 'P'},
    {"Alt-V", "View / edit a file", 'V'},     {"Alt-I", "Program info", 'I'},
    {"Alt-Z", "This command menu", 'Z'},      {"Alt-X", "Exit PROCOMM PLUS", 'X'},
};
class PCPlusTheme : public StatusLook {
public:
    explicit PCPlusTheme(App& a) : StatusLook(a, kPCPlusBrand) {}

protected:
    const TermCmd* termCmds(int& n) const override {
        n = (int)(sizeof kPCPlusCmds / sizeof *kPCPlusCmds);
        return kPCPlusCmds;
    }
    std::string termHelpTitle() const override { return "PROCOMM PLUS COMMAND MENU"; }
    void termAlt(int vk) override {
        switch (vk) {
            case 'P': StatusLook::termAlt('S'); return;          // line settings: in the setup
            case 'B': StatusLook::termAlt('K'); return;          // send break
            case VK_F5: StatusLook::termAlt('G'); return;        // scripts
            case VK_F6: StatusLook::termAlt('B'); return;        // redisplay: the scrollback
            default: StatusLook::termAlt(vk); return;
        }
    }
};


// ==================================================================== Telemate (White River Software, 1988-)
// The multitasking communications program: a menu bar over the terminal (F10, or Alt tapped
// alone), the editor and the scrollback in windows over the live terminal - it goes on receiving
// while you edit - and a grey status line with the line settings and the time on line.
enum {
    TMT_ALT = 300,                 // + the Alt key: the terminal commands
    TMT_UP = 600, TMT_DOWN, TMT_EDITWIN, TMT_TERMWIN, TMT_ZOOM,
};
const std::vector<MMenu>& telemateMenus() {
    static const std::vector<MMenu> m = {
        {"~T~erminal", {{"~C~lear screen", "Alt-C", TMT_ALT + 'C'}, {"~E~cho on/off", "Alt-E", TMT_ALT + 'E'},
                        {"E~m~ulation", "Alt-T", TMT_ALT + 'T'}, {"Ca~p~ture file", "Alt-L", TMT_ALT + 'L'},
                        {"Send ~b~reak", "Alt-K", TMT_ALT + 'K'}, {nullptr, nullptr, 0},
                        {"~S~cript...", "Alt-G", TMT_ALT + 'G'}, {"~H~ost mode", "Alt-Q", TMT_ALT + 'Q'},
                        {nullptr, nullptr, 0}, {"E~x~it Telemate", "Alt-X", TMT_ALT + 'X'}}},
        {"~P~hone", {{"~D~ial directory", "Alt-D", TMT_ALT + 'D'}, {"~M~anual dial...", "Alt-M", TMT_ALT + 'M'},
                     {"~R~edial", "Alt-R", TMT_ALT + 'R'}, {nullptr, nullptr, 0}, {"~H~ang up", "Alt-H", TMT_ALT + 'H'}}},
        {"~X~fer", {{"~U~pload...", "PgUp", TMT_UP}, {"~D~ownload...", "PgDn", TMT_DOWN}}},
        {"~E~dit", {{"~O~pen file...", "", C_OPEN}, {"~N~ew", "", C_NEW}, {"~S~ave", "F2", C_SAVE},
                    {"Save ~a~s...", "", C_SAVEAS}, {"~C~lose", "", C_CLOSE}, {nullptr, nullptr, 0},
                    {"~F~ind...", "F7", C_FIND}, {"~R~eplace...", "", C_REPLACE}, {"~G~o to line...", "", C_GOTO},
                    {nullptr, nullptr, 0}, {"Cu~t~", "Shift-Del", C_CUT}, {"Co~p~y", "Ctrl-Ins", C_COPY},
                    {"Pa~s~te", "Shift-Ins", C_PASTE}, {"~U~ndo", "Ctrl-Z", C_UNDO}}},
        {"~B~ack", {{"~S~crollback", "Alt-B", TMT_ALT + 'B'}}},
        {"~O~ption", {{"~S~etup...", "Alt-S", TMT_ALT + 'S'}, {"~W~ord wrap", "", C_WRAP}, {"~C~olours", "", C_COLORS}}},
        {"~W~indow", {{"~T~erminal", "Alt-W", TMT_TERMWIN}, {"~E~ditor", "Alt-V", TMT_EDITWIN},
                      {"~Z~oom editor", "F5", TMT_ZOOM}, {"~N~ext file", "", C_NEXTFILE}}},
        {"~H~elp", {{"~C~ommands", "Alt-Z", TMT_ALT + 'Z'}, {"~A~bout Telemate...", "", TMT_ALT + 'I'}}},
    };
    return m;
}
const TermCmd kTelemateCmds[] = {
    {"F10", "Menu bar (or tap Alt)", 0},       {"Alt-D", "Dial directory", 'D'},
    {"Alt-M", "Manual dial", 'M'},             {"Alt-R", "Redial", 'R'},
    {"Alt-H", "Hang up", 'H'},                 {"PgUp", "Upload", 0},
    {"PgDn", "Download", 0},                   {"Alt-B", "Back (scrollback)", 'B'},
    {"Alt-L", "Capture file", 'L'},            {"Alt-E", "Echo", 'E'},
    {"Alt-C", "Clear screen", 'C'},            {"Alt-T", "Emulation", 'T'},
    {"Alt-G", "Script", 'G'},                  {"Alt-K", "Send break", 'K'},
    {"Alt-Q", "Host mode", 'Q'},               {"Alt-S", "Setup", 'S'},
    {"Alt-V", "Editor window", 'V'},           {"Alt-X", "Exit Telemate", 'X'},
};
const Brand kTelemateBrand = {K_TELEMATE, "tm.", kHelp, kHelpN, "Telemate Editor", "Telemate",
                              "Editor window   F10 menu   Alt-W terminal", "Telemate - look",
                              "after Telemate 4 by White River Software (1988-)", "About Telemate", &telemateMenus()};

class TelemateTheme : public CommLook {
public:
    explicit TelemateTheme(App& a) : CommLook(a, kTelemateBrand) {
        termY0 = 1;
        dirY = 1;
    }
    const wchar_t* name() const override { return L"Telemate"; }
    bool wantsAltTap() const override { return true; }

    void draw(Screen& s) override {
        if (termMode) {  // the bar first: the dialing directory and the other boxes may cover it
            W = s.w;
            H = s.h;
            P = palette(scheme, kind);
            drawMenuBar(s, modal == MD_MENU);
        }
        CommLook::draw(s);
        if (termMode && modal == MD_MENU) drawMenu(s);
    }
    void onKey(const Key& k) override {
        if (k.vk == VK_MENU && !k.ctrl && !k.shift) {  // Alt tapped alone: the menu bar
            if (pr.type != Prompt::NONE || (termMode && tm != TM_NONE)) return;
            if (modal == MD_MENU) modal = MD_NONE;
            else if (modal == MD_NONE) openMenu(menuSel);
            return;
        }
        if (termMode && modal == MD_MENU) {
            if (k.vk == VK_SHIFT || k.vk == VK_CONTROL) return;
            eatChar = true;
            menuKey(k);
            return;
        }
        if (termMode && tm == TM_NONE && pr.type == Prompt::NONE && !k.alt && !k.ctrl && k.vk == FK(10)) {
            eatChar = true;
            openMenu(menuSel);
            return;
        }
        if (!termMode && modal == MD_NONE && pr.type == Prompt::NONE && k.alt && !k.ctrl && (k.vk == 'W' || k.vk == 'D')) {
            eatChar = true;
            toTerminal();
            return;
        }
        if (!termMode && modal == MD_NONE && !k.alt && !k.ctrl && k.vk == FK(5)) {
            zoomEd = !zoomEd;
            return;
        }
        CommLook::onKey(k);
    }
    void onChar(char32_t c) override {
        if (termMode && modal == MD_MENU) {
            if (eatChar) {
                eatChar = false;
                return;
            }
            menuChar(c);
            return;
        }
        CommLook::onChar(c);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (termMode && pr.type == Prompt::NONE) {
            if (modal == MD_MENU) {
                menuMouse(x, y, ev);
                return;
            }
            if (ev == ME_DOWN && y == 0 && tm == TM_NONE) {
                int m = menuAt(x);
                if (m >= 0) openMenu(m);
                return;
            }
        }
        CommLook::onMouse(x, y, ev);
    }

protected:
    bool zoomEd = false;
    int termRows() const override { return std::max(1, H - 2); }
    const TermCmd* termCmds(int& n) const override {
        n = (int)(sizeof kTelemateCmds / sizeof *kTelemateCmds);
        return kTelemateCmds;
    }
    std::string termHelpTitle() const override { return "Telemate Commands"; }
    bool lookCmd(int cmd) override {
        if (cmd >= TMT_ALT && cmd < TMT_ALT + 256) {
            if (!termMode && cmd != TMT_ALT + 'X') toTerminal();
            termAlt(cmd - TMT_ALT);
            return true;
        }
        switch (cmd) {
            case TMT_UP:
            case TMT_DOWN:
                toTerminal();
                openProto(cmd == TMT_UP);
                return true;
            case TMT_EDITWIN: termMode = false; return true;
            case TMT_TERMWIN: toTerminal(); return true;
            case TMT_ZOOM:
                termMode = false;
                zoomEd = !zoomEd;
                return true;
            default: break;
        }
        // the editor's commands open the editor window
        if (termMode && (cmd == C_OPEN || cmd == C_NEW || cmd == C_SAVE || cmd == C_SAVEAS || cmd == C_CLOSE || cmd == C_FIND ||
                         cmd == C_REPLACE || cmd == C_GOTO || cmd == C_NEXTFILE))
            termMode = false;
        return false;
    }
    void termAlt(int vk) override {
        switch (vk) {
            case 'W': return;  // already the terminal window
            default: CommLook::termAlt(vk); return;
        }
    }
    // the editor window over the terminal
    int wx = 0, wy = 0, ww = 80, wh = 20;
    void textRect(int& x, int& y, int& w, int& h) override {
        if (zoomEd) {
            wx = 0;
            wy = 1;
            ww = W;
            wh = H - 2;
        } else {
            wx = std::min(4, W / 20);
            wy = 3;
            ww = W - 2 * wx;
            wh = H - 5;
        }
        x = wx + 1;
        y = wy + 1;
        w = ww - 2;
        h = wh - 2;
    }
    void drawChrome(Screen& s) override {
        s.clear(AT(LIGHTGRAY, BLACK));
        S.init(A.hwnd);
        S.poll();
        S.resize(W, termRows());
        drawTerminal(s);  // still live under the window
        s.curOn = false;
        if (!zoomEd)
            for (int y = 1; y < H - 1; ++y)
                for (int x = 0; x < W; ++x)
                    if (Cell* c = s.at(x, y)) c->at = (uint8_t)(c->at & 0x07 ? AT(DARKGRAY, BLACK) : c->at);
        drawMenuBar(s, modal == MD_MENU);
        Editor& e = E();
        s.fill(wx, wy, ww, wh, U' ', P.text);
        s.box(wx, wy, ww, wh, P.frameAct, true);
        std::u32string t = U" Edit: " + docName(e) + (e.doc->dirty ? U" *" : U"") + U" ";
        s.text(wx + 2, wy, t, P.title, ww - 12);
        std::u32string pos = U" " + itou(e.cur.p + 1) + U":" + itou(e.curCol() + 1) + U" ";
        s.text(wx + ww - 2 - (int)pos.size(), wy + wh - 1, pos, P.frameAct);
        if (!zoomEd) s.shadow(wx, wy, ww, wh);
    }
    void drawFrameExtras(Screen& s) override {}
    std::u32string clockText() const {
        SYSTEMTIME t;
        GetLocalTime(&t);
        char b[16];
        std::snprintf(b, sizeof b, "%02d:%02d", t.wHour, t.wMinute);
        return U(b);
    }
    void statusFields(Screen& s, std::vector<std::u32string> f, const std::u32string& m) {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.status);
        std::u32string right = U" " + clockText() + U" ";
        int rx = W - (int)right.size();
        int x = 1;
        if (!m.empty()) f = {f[0], m};
        for (size_t i = 0; i < f.size(); ++i) {
            if (i) {
                s.put(x, y, 0x2502, P.statusSep);
                x += 2;
            }
            if (x >= rx - 1) break;
            x += s.text(x, y, f[i], i == 0 ? P.statusHi : P.status, rx - 1 - x) + 1;
        }
        s.text(rx, y, right, P.status);
    }
    void drawTermStatus(Screen& s) override {
        if (tm == TM_BACK) {
            s.fill(0, H - 1, W, 1, U' ', P.status);
            s.text(1, H - 1, backText(), P.statusHi, W - 2);
            return;
        }
        statusFields(s, {U("F10 Menu"), U8s(emuName(S.term.emu)), speedText(), S.localEcho ? U("HDX") : U("FDX"),
                         S.capturing() ? U("CAPTURE") : U("       "),
                         S.online() ? U("On line ") + U8s(S.elapsed()) : lineState()},
                     statusMsg());
    }
    void drawStatus(Screen& s) override {
        Editor& e = E();
        statusFields(s, {U("F10 Menu"), U("EDIT"), e.overwrite ? U("Over") : U("Ins"), wrap ? U("Wrap") : U("    "),
                         U("Alt-W Terminal"), S.online() ? U("On line ") + U8s(S.elapsed()) : lineState()},
                     modal == MD_MENU ? U("\x18\x19 choose  Enter selects  \x1B\x1A next menu  Esc closes") : msg);
    }
    bool chromeClick(int x, int y) override {
        if (y == H - 1 && x < 10) {
            openMenu(menuSel);
            return true;
        }
        return false;
    }
};

// ==================================================================== Crosstalk XVI
// Crosstalk XVI (Microstuf, 1983-86): the terminal fills the screen; Esc (the attention key) brings
// up the status screen - the session's settings in Crosstalk's two-letter style (NAme, NUmber,
// SPeed, PArity, DUplex, EMulate, CApture ...) - and the "Command?" prompt, where two letters are
// enough: DIal, GO, BYe, SEnd / RQuest (upload / download), CApture, DUplex, EMulate, LIst (the
// dialing directory), SCript (DO), CLear, HElp, QUit. Built from memory of the program.
const Brand kCrosstalkBrand = {K_PCTALK, "xt.", kHelpPCT, (int)(sizeof(kHelpPCT) / sizeof(kHelpPCT[0])),
                               "Crosstalk XVI  Editor Commands", "CROSSTALK", "Crosstalk XVI   Esc for the command prompt",
                               "Crosstalk XVI - look", "after Microstuf's Crosstalk XVI (1983)", "CROSSTALK XVI", nullptr};
class CrosstalkTheme : public StatusLook {
public:
    explicit CrosstalkTheme(App& a) : StatusLook(a, kCrosstalkBrand) {}
    const wchar_t* name() const override { return L"Crosstalk XVI"; }

    void draw(Screen& s) override {
        StatusLook::draw(s);
        if (termMode && cmdMode && tm == TM_NONE) drawCommandScreen(s);
    }
    void onKey(const Key& k) override {
        if (!termMode) {
            StatusLook::onKey(k);
            return;
        }
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (cmdMode && tm == TM_NONE && pr.type == Prompt::NONE) {
            eatChar = true;
            switch (k.vk) {
                case VK_ESCAPE: cmdMode = false; cmd.clear(); return;
                case VK_RETURN: {
                    std::string c = toUtf8(cmd);
                    cmd.clear();
                    runCommand(c);
                    return;
                }
                case VK_BACK: if (!cmd.empty()) cmd.pop_back(); return;
                default: eatChar = false; return;
            }
        }
        if (k.vk == VK_ESCAPE && !k.alt && !k.ctrl && tm == TM_NONE && pr.type == Prompt::NONE) {
            eatChar = true;
            cmdMode = true;
            cmd.clear();
            return;
        }
        StatusLook::onKey(k);
    }
    void onChar(char32_t c) override {
        if (termMode && cmdMode && tm == TM_NONE && pr.type == Prompt::NONE) {
            if (eatChar) {
                eatChar = false;
                return;
            }
            if (c >= 32 && cmd.size() < 60) cmd += c;
            return;
        }
        StatusLook::onChar(c);
    }

protected:
    bool cmdMode = true;   // starts at the command prompt, as Crosstalk did
    std::u32string cmd, reply;

    void drawTermStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.status);
        std::u32string m = statusMsg();
        std::u32string t = U(" Crosstalk XVI   ") + lineState() + (S.online() ? U(" ") + U8s(S.elapsed()) : U("")) + U("   ") +
                           speedText() + U("   ") + (S.localEcho ? U("Half duplex") : U("Full duplex")) + U("   ") +
                           (S.capturing() ? U("Capture On") : U("Capture Off"));
        s.text(0, y, m.empty() ? t + U("   Esc=Command") : U(" ") + m, P.status, W);
    }
    // the status screen over the top of the terminal
    void drawCommandScreen(Screen& s) {
        uint8_t a = AT(LIGHTGRAY, BLACK), hi = AT(WHITE, BLACK), lbl = AT(LIGHTCYAN, BLACK);
        int rows = 12;
        s.fill(0, 0, W, rows, U' ', a);
        auto field = [&](int x, int y, const char* name, const std::u32string& v) {
            // the capital letters are the command
            int n = 0;
            for (const char* p = name; *p; ++p) s.put(x + n++, y, (char32_t)*p, (*p >= 'A' && *p <= 'Z') ? hi : lbl);
            s.text(x + 11, y, v, a, 24);
        };
        std::u32string title = U(" CROSSTALK - XVI    Status Screen    ") + lineState();
        s.fill(0, 0, W, 1, U' ', AT(BLACK, LIGHTGRAY));
        s.text(0, 0, title, AT(BLACK, LIGHTGRAY), W);
        std::string date = []() {
            SYSTEMTIME st;
            GetLocalTime(&st);
            char b[32];
            std::snprintf(b, sizeof b, "%02d/%02d/%02d %02d:%02d", st.wMonth, st.wDay, st.wYear % 100, st.wHour, st.wMinute);
            return std::string(b);
        }();
        s.text(W - (int)date.size() - 1, 0, U8s(date), AT(BLACK, LIGHTGRAY));
        field(1, 2, "NAme", S.connName.empty() ? U("(none)") : U8s(S.connName));
        field(1, 3, "NUmber", S.connAddr.empty() ? U("(none)") : U8s(S.connAddr));
        field(1, 4, "LIst", U8s(std::to_string(S.book.entries.size()) + " entries"));
        field(1, 5, "CApture", S.capturing() ? U8s("On  " + S.capPath) : U("Off"));
        field(40, 2, "SPeed", speedText());
        field(40, 3, "DUplex", S.localEcho ? U("Half") : U("Full"));
        field(40, 4, "EMulate", U8s(emuName(S.term.emu)));
        field(40, 5, "SCript", S.scriptRunning() ? U8s(S.scriptName()) : U("(none)"));
        for (int x = 0; x < W; ++x) s.put(x, 7, 0x2500, AT(DARKGRAY, BLACK));
        s.text(1, 8, U("DIal GO BYe SEnd RQuest CApture DUplex EMulate LIst SCript CLear HElp QUit"), lbl, W - 2);
        s.text(1, 9, reply, hi, W - 2);
        s.text(1, 10, U("Command? "), hi);
        s.text(10, 10, cmd, a, W - 12);
        for (int x = 0; x < W; ++x) s.put(x, 11, 0x2550, AT(DARKGRAY, BLACK));
        s.curX = std::min(10 + (int)cmd.size(), W - 1);
        s.curY = 10;
        s.curOn = true;
        s.curBlock = false;
    }
    void runCommand(const std::string& line) {
        std::string w, rest;
        {
            size_t a = line.find_first_not_of(' ');
            if (a == std::string::npos) return;
            size_t b = line.find(' ', a);
            w = line.substr(a, b == std::string::npos ? std::string::npos : b - a);
            rest = b == std::string::npos ? "" : line.substr(line.find_first_not_of(' ', b) == std::string::npos ? line.size() : line.find_first_not_of(' ', b));
        }
        for (auto& c : w) c = (char)toupper((unsigned char)c);
        std::string k = w.substr(0, 2);
        reply.clear();
        if (k == "DI" || k == "NU") {
            std::string addr = rest.empty() ? S.connAddr : rest;
            if (addr.empty()) {
                reply = U("NUmber first: DIal host:port (or M:phone for the modem)");
                return;
            }
            cmdMode = false;
            if (addr.size() > 2 && (addr[0] == 'M' || addr[0] == 'm') && addr[1] == ':') S.dialAddress(addr.substr(2), "Modem");
            else S.dialAddress(addr, "Telnet");
            return;
        }
        if (k == "GO") { cmdMode = false; return; }
        if (k == "BY") {
            if (S.online() || S.dialing()) S.hangup();
            reply = U("Disconnected");
            return;
        }
        if (k == "LI" || k == "NA") { cmdMode = false; openDir(); return; }
        if (k == "SE" || k == "XM") { cmdMode = false; openProto(true); return; }
        if (k == "RQ" || k == "RX") { cmdMode = false; openProto(false); return; }
        if (k == "CA") { termAlt('L'); reply = S.capturing() ? U("Capture is on") : U("Capture"); return; }
        if (k == "DU") {
            S.localEcho = !S.localEcho;
            reply = S.localEcho ? U("DUplex Half") : U("DUplex Full");
            return;
        }
        if (k == "EM") { termAlt('T'); reply = U8s(std::string("EMulate ") + emuName(S.term.emu)); return; }
        if (k == "SC" || k == "DO") {
            if (rest.empty()) { termAlt('G'); return; }
            std::string err;
            if (!S.runScript(rest, err)) reply = U8s(err);
            else cmdMode = false;
            return;
        }
        if (k == "CL") { S.term.clear(); return; }
        if (k == "SP" || k == "PA") { cmdMode = false; termAlt('S'); return; }
        if (k == "HE" || w == "?") {
            reply = U("Two letters are enough. Esc returns to the terminal; Alt-V edits a file.");
            return;
        }
        if (k == "QU" || k == "EX") { termAlt('X'); return; }
        if (k == "ED") { termAlt('V'); return; }
        reply = U8s("Unknown command: " + w);
        A.beep();
    }
};

Theme* makeTelemateTheme(App& a) { return new TelemateTheme(a); }
Theme* makeCrosstalkTheme(App& a) { return new CrosstalkTheme(a); }

Theme* makeQModemTheme(App& a) { return new QModemTheme(a); }
Theme* makeQModemProTheme(App& a) { return new QModemProTheme(a); }
Theme* makePCTalkTheme(App& a) { return new StatusLook(a, K_PCTALK); }
Theme* makeProcommTheme(App& a) { return new StatusLook(a, K_PROCOMM); }
Theme* makeTelixTheme(App& a) { return new TelixTheme(a); }
Theme* makePCPlusTheme(App& a) { return new PCPlusTheme(a); }
