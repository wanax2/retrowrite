// terminal.h - the terminal emulator of the communications app (no Windows dependencies):
// a screen of cells fed with the bytes that arrive, in one of QModem's emulations:
//   ANSI-BBS  (ANSI.SYS plus the BBS extensions: CP437, ANSI music, ^L clears the screen)
//   VT100 / VT102 (scroll regions, DEC line drawing, cursor-key modes, DSR / DA answers)
//   Avatar/0+ (^V commands, ^Y repeat; ANSI sequences too)
//   TTY       (control characters only)
// It answers queries through send(), keeps a scrollback, and hands printable text to onText
// (capture files) and music strings to onMusic.
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

enum TermEmu { EM_ANSI = 0, EM_VT100, EM_VT102, EM_AVATAR, EM_TTY, EM_COUNT };
enum TermCharset { CS_CP437 = 0, CS_LATIN1, CS_UTF8 };

const char* emuName(int emu);         // "ANSI", "VT100" ...
int emuByName(const std::string& s);  // -1 if unknown

struct TCell {
    char32_t ch = U' ';
    uint8_t at = 0x07;  // VGA attribute (background << 4 | foreground)
    uint8_t fx = 0;     // 1 underline (Screen FX_UNDER)
};

class Terminal {
public:
    Terminal();
    int cols = 80, rows = 24;
    std::vector<TCell> grid;              // rows x cols
    std::deque<std::vector<TCell>> back;  // scrollback, oldest first
    size_t maxBack = 2000;
    bool keepBack = true;                 // lines scrolled off the top go to the scrollback
    int cx = 0, cy = 0;                   // cursor (0-based)
    bool cursorOn = true;
    int emu = EM_ANSI;
    int charset = CS_CP437;
    bool lineWrap = true;                 // auto wrap at the right margin
    bool crImpliesLf = false;             // a received CR also moves down
    bool music = true;                    // play ANSI music (EM_ANSI)
    bool iceColors = false;               // blink attribute = bright background
    bool appCursor = false, appKeypad = false;
    bool backspaceDel = false;            // Backspace sends DEL (127) instead of ^H
    bool newlineMode = false;             // Enter sends CR LF

    std::function<void(const std::string&)> send;      // answers to the remote (DSR, DA)
    std::function<void(char32_t)> onText;              // printable characters and '\n' (capture)
    std::function<void(const std::string&)> onMusic;   // an ANSI music string (MML)
    std::function<void()> onBell;

    void resize(int c, int r);
    void reset();                         // power-on state, clear screen
    void clear();                         // clear the screen, home the cursor
    void setEmu(int e);                   // also picks the usual charset
    void feed(const char* data, size_t n);
    void feed(const std::string& s) { feed(s.data(), s.size()); }
    TCell& at(int x, int y) { return grid[(size_t)y * cols + x]; }
    const TCell& at(int x, int y) const { return grid[(size_t)y * cols + x]; }
    uint8_t attr() const;                 // the current drawing attribute
    std::u32string lineText(int y) const; // a screen row, trailing blanks removed

    // the bytes a key sends (vk = Windows virtual-key code); "" = not a terminal key
    std::string keyBytes(int vk, bool shift, bool ctrl, bool alt) const;
    // one typed character, encoded for the remote (charset)
    std::string charBytes(char32_t c) const;

    unsigned long seq = 0;                // bumps on every change (redraw)

private:
    enum St { S_GROUND, S_ESC, S_CSI, S_OSC, S_CHARSET, S_HASH, S_MUSIC, S_AVT, S_AVTARGS, S_REP1, S_REP2, S_DCS };
    St st = S_GROUND;
    std::string params;
    char csiPriv = 0, charsetSlot = 0, csiInter = 0;
    std::string music_;
    // SGR state
    int fg = 7, bg = 0;
    bool bold = false, blink = false, reverse = false, under = false, conceal = false;
    // saved cursor
    int sx = 0, sy = 0, sfg = 7, sbg = 0;
    bool sbold = false, sblink = false, sreverse = false, sunder = false;
    bool wrapPending = false;
    int top = 0, bot = 23;                // scroll region
    bool originMode = false, insertMode = false;
    std::vector<bool> tabs;
    bool g0Line = false, g1Line = false, shiftOut = false;
    // UTF-8
    uint32_t u8 = 0;
    int u8left = 0;
    // Avatar
    int avtCmd = 0;
    std::string avtArgs;
    int avtNeed = 0;
    char32_t repCh = 0;
    // ANSI cursor save in csi 's'
    void put(char32_t c);
    void control(unsigned char c);
    void lineFeed();
    void scrollUp(int t, int b, int n);
    void scrollDown(int t, int b, int n);
    void clearCells(int x0, int y0, int x1, int y1);  // inclusive rows, x range [x0,x1) on single row only when y0==y1
    void eraseLine(int y, int x0, int x1);
    void csi(char final);
    void sgr(const std::vector<int>& p);
    void escFinal(unsigned char c);
    void avatar(int cmd, const std::string& a);
    void gotoXY(int x, int y);
    void decode(unsigned char b);
    void touch() { ++seq; }
    std::vector<int> nums() const;
};

uint8_t nearestVga(int r, int g, int b);   // 24-bit colour -> 0..15
