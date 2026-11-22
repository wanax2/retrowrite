// session.h - the connection side of the communications looks (QModem, QModemPro, PC-Talk III,
// ProComm): one session for the whole RetroWrite run, so switching looks keeps the call up.
//
// It ties the terminal emulator, a connection (Telnet / raw TCP / modem / direct serial / host
// mode), file transfers, the script language, capture and log files, ANSI music and the dialing
// directory together. The looks draw it and send it keys; poll() (from draw) moves the data.
#pragma once
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "conn.h"
#include "phonebook.h"
#include "salt.h"
#include "script.h"
#include "terminal.h"
#include "xfer.h"

class Session : public ScriptHost {
public:
    static Session& get();
    Session();
    ~Session() override;
    void init(void* hwnd);                   // once: window to wake, files, settings

    Terminal term;
    TermConfig cfg;
    Phonebook book;
    std::unique_ptr<Conn> conn;
    Script script{*this};
    Salt salt{*this};                        // Telix's SALT (.SLT)
    // whichever script language is running
    bool scriptRunning() const { return script.running() || salt.running(); }
    std::string scriptName() const { return salt.running() ? salt.name : script.name; }
    std::string scriptStatus() const { return salt.running() ? salt.status : script.status; }
    void scriptStop(const std::string& why) {
        if (script.running()) script.stop(why);
        if (salt.running()) salt.stop(why);
    }
    void scriptAnswer(const std::string& text) {
        if (salt.running()) salt.answer(text);
        else script.answer(text);
    }

    enum Phase { OFFLINE, CONNECTING, MODEM_INIT, MODEM_DIAL, REDIAL_WAIT, ONLINE, HOST_WAIT };
    Phase phase = OFFLINE;
    int entry = -1;                          // the dialing-directory entry in use (-1 manual)
    std::string connName, connAddr, connType;
    unsigned long long onlineSince = 0, phaseSince = 0;
    int attempt = 0, maxAttempts = 1;
    std::vector<int> queue;                  // tagged entries still to try
    std::string lastError;
    std::string modemConnect;                // "CONNECT 57600"

    // transfers
    std::unique_ptr<Transfer> xfer;
    unsigned long long xferStart = 0;
    bool xferShow = false;                   // the status box stays up after the end until a key
    bool zmodemUploadAsked = false;          // the remote waits for an upload (ZRINIT seen)
    // capture and log
    bool capturing() const { return cap != nullptr; }
    std::string capPath;
    bool localEcho = false, autoZ = true;
    std::function<void(char32_t)> textHook;   // every character shown (Symphony captures into the worksheet)
    // messages for the status line (newest last)
    std::string status;
    unsigned long long statusAt = 0;
    // script ASK
    bool askPending = false, askPassword = false;
    std::string askPrompt;

    std::string baseDir, scriptDir;          // %APPDATA%\RetroWrite\Comm (UTF-8)
    std::string downloadDir() const;
    std::string uploadDir() const;
    std::string fonPath() const { return baseDir + "\\QMODEM.FON"; }
    std::string cfgPath() const { return baseDir + "\\QMODEM.CFG"; }

    // main thread
    void poll();                             // data in and out, timers, state changes
    bool online() const { return phase == ONLINE; }
    bool dialing() const { return phase == CONNECTING || phase == MODEM_INIT || phase == MODEM_DIAL || phase == REDIAL_WAIT; }
    bool dial(int entryIndex);
    bool dialAddress(const std::string& address, const std::string& type = "Telnet");
    bool dialQueue();                        // the tagged entries, one after another
    void cancelDial();
    void hangup();
    bool hostMode();                         // wait for a caller on HostPort
    void send(const std::string& bytes);     // to the remote (and the screen with local echo)
    void typeChar(char32_t c);
    bool key(int vk, bool shift, bool ctrl, bool alt);  // terminal keys (arrows ...); false if not one
    bool upload(int proto, const std::vector<std::string>& files, std::string& err);
    bool download(int proto, const std::string& name, std::string& err);
    void cancelXfer();
    bool captureOn(const std::string& path, std::string& err);
    void captureOff();
    bool runScript(const std::string& path, std::string& err);
    void setEmulation(int emu);
    void resize(int cols, int rows);
    void applyConfig();                      // settings -> terminal and session
    void saveConfig();
    void savePhonebook();
    void say(const std::string& m);
    void log(const std::string& m);
    std::string elapsed() const;             // "00:12:33" online
    int cps() const;                         // transfer speed

    // ScriptHost
    void scriptSend(const std::string& bytes) override;
    void scriptDisplay(const std::string& text) override;
    void scriptMessage(const std::string& text) override;
    bool scriptDial(const std::string& what) override;
    int scriptDialState() override;
    void scriptHangup() override;
    bool scriptTransfer(int proto, bool upload, const std::vector<std::string>& files) override;
    int scriptTransferState() override;
    void scriptCapture(bool on, const std::string& file) override;
    void scriptEmulation(int emu) override;
    void scriptBeep() override;
    void scriptClear() override;
    void scriptAsk(const std::string& prompt, bool password) override;
    void scriptLog(const std::string& text) override;
    bool scriptConnected() override;
    std::string scriptLoad(const std::string& name, bool& ok) override;

private:
    void* hwnd_ = nullptr;
    bool inited_ = false;
    FILE* cap = nullptr;
    ZAutoDetect zdet;
    std::string modemBuf;
    std::string rxLine;                      // what came in since the last line break (a prompt)
    int dialState_ = 0;                      // for scripts: 0 dialing, 1 connected, -1 failed
    int xferState_ = 1;
    unsigned long long lastPoll_ = 0;
    ConnFactory fac_;
    void startAttempt();
    void connected();
    void dialFailed(const std::string& why);
    void disconnected(const std::string& why);
    void feedIn(const std::string& data);
    void modemSay(const std::string& s);     // AT command with ^M and ~ (pause)
    void startTicker();
    void endXfer();
    static std::string trimRight(std::string s);
};

std::string sessionNow();                    // "10-20-2026 21:04"
