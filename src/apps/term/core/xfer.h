// xfer.h - file transfer protocols of the communications app (no Windows dependencies):
// Xmodem (checksum, CRC, 1K, 1K-G), Ymodem batch (and Ymodem-G), Zmodem (CRC-32, streaming,
// crash recovery / resume, auto start) and Kermit (long packets, CRC), plus ASCII upload.
//
// Each transfer is a state machine. The host feeds it the bytes that arrive (feed), calls
// tick(ms) as time passes and pump() while the connection can take more output, and sends
// whatever it hands to send(). done becomes true when it has finished; ok tells how.
#pragma once
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

enum XferProto {
    XP_XMODEM = 0,  // 128-byte blocks, checksum (falls back from CRC automatically when receiving)
    XP_XMODEM_CRC,
    XP_XMODEM_1K,
    XP_XMODEM_1KG,  // streaming, no ACKs (error-free links)
    XP_YMODEM,      // batch, 1K blocks
    XP_YMODEM_G,
    XP_ZMODEM,
    XP_KERMIT,
    XP_ASCII,       // upload only: the file as typed text
    XP_COUNT
};
const char* protoName(int p);       // "Zmodem"
char protoKey(int p);               // QModem's menu letters: X C 1 G Y H Z K A
int protoByKey(char c);             // -1 if none
bool protoBatch(int p);             // sends file names (no need to ask for one when receiving)

struct XferStatus {
    std::string file;               // current file (name only)
    std::string path;               // current file (full path)
    uint64_t bytes = 0, total = 0;  // of the current file (total 0 = unknown)
    uint64_t start = 0;             // resumed from
    int block = 0;                  // block / packet size in use
    int errors = 0;
    int filesDone = 0, filesTotal = 0;
    std::string check;              // "CRC-32", "CRC-16", "Checksum"
    std::string message;            // last event ("CRC error", "Resuming at 12345")
};

class Transfer {
public:
    virtual ~Transfer() {}
    std::function<void(const std::string&)> send;  // bytes to the remote
    // receiving: where files go; sending: the files
    std::string dir;                    // download folder (ends without a separator)
    std::vector<std::string> files;     // upload paths
    std::string rxName;                 // Xmodem receive: the file name to use
    bool resume = true;                 // Zmodem: continue a partly received file
    bool overwrite = false;             // otherwise duplicates are renamed (NAME.1 ...)
    int asciiLineDelay = 0;             // ASCII upload: ms after each line
    int asciiCharDelay = 0;

    XferStatus st;
    bool done = false, ok = false;
    std::vector<std::string> received;  // full paths of complete files

    virtual void start() = 0;
    virtual void feed(const char* d, size_t n) = 0;
    virtual void tick(int ms) = 0;
    virtual void pump() {}              // produce more output (streaming senders)
    virtual bool wantsPump() const { return false; }
    virtual void cancel();              // abort: tells the remote and ends
    bool sending = false;
    int proto = XP_ZMODEM;

protected:
    void finish(bool good, const std::string& why);
};

// make a transfer; sending = upload
std::unique_ptr<Transfer> makeTransfer(int proto, bool sending);

// Zmodem auto start: feed every received byte; returns 1 when a ZRQINIT arrives (the remote
// is sending: start a download), 2 for ZRINIT (the remote is waiting for an upload)
class ZAutoDetect {
public:
    int feed(unsigned char c);
    void reset() {
        for (char& c : buf) c = 0;
    }

private:
    char buf[7] = {};
};

// helpers (also used by the tests)
uint16_t crc16x(const unsigned char* d, size_t n, uint16_t crc = 0);
uint32_t crc32z(const unsigned char* d, size_t n, uint32_t crc = 0xFFFFFFFFu);
FILE* xferOpen(const std::string& utf8path, const char* mode);
bool xferExists(const std::string& utf8path, uint64_t* size = nullptr);
std::string xferBaseName(const std::string& path);
std::string xferJoin(const std::string& dir, const std::string& name);
std::string xferSafeName(const std::string& remoteName);  // strips paths and characters Windows rejects
