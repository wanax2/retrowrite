// xfer.cpp - see xfer.h
#include "xfer.h"
#include <algorithm>
#include <cstring>
#include <ctime>
#ifdef _WIN32
#include <sys/stat.h>
#include <io.h>
#include "util.h"
#else
#include <sys/stat.h>
#endif

// ==================================================================== helpers
const char* protoName(int p) {
    switch (p) {
        case XP_XMODEM: return "Xmodem";
        case XP_XMODEM_CRC: return "Xmodem-CRC";
        case XP_XMODEM_1K: return "Xmodem-1K";
        case XP_XMODEM_1KG: return "Xmodem-1K-G";
        case XP_YMODEM: return "Ymodem";
        case XP_YMODEM_G: return "Ymodem-G";
        case XP_ZMODEM: return "Zmodem";
        case XP_KERMIT: return "Kermit";
        case XP_ASCII: return "ASCII";
        default: return "?";
    }
}
char protoKey(int p) {
    static const char k[] = "XC1GYHZKA";
    return p >= 0 && p < XP_COUNT ? k[p] : '?';
}
int protoByKey(char c) {
    c = (char)std::toupper((unsigned char)c);
    for (int i = 0; i < XP_COUNT; ++i)
        if (protoKey(i) == c) return i;
    return -1;
}
bool protoBatch(int p) { return p == XP_YMODEM || p == XP_YMODEM_G || p == XP_ZMODEM || p == XP_KERMIT; }

uint16_t crc16x(const unsigned char* d, size_t n, uint16_t crc) {
    for (size_t i = 0; i < n; ++i) {
        crc ^= (uint16_t)(d[i] << 8);
        for (int k = 0; k < 8; ++k) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

static uint32_t crcTab[256];
static void crcInit() {
    static bool did = false;
    if (did) return;
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crcTab[i] = c;
    }
    did = true;
}
uint32_t crc32z(const unsigned char* d, size_t n, uint32_t crc) {
    crcInit();
    for (size_t i = 0; i < n; ++i) crc = crcTab[(crc ^ d[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}

FILE* xferOpen(const std::string& path, const char* mode) {
#ifdef _WIN32
    std::wstring m;
    for (const char* c = mode; *c; ++c) m += (wchar_t)*c;
    return _wfopen(utf8ToW(path).c_str(), m.c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

bool xferExists(const std::string& path, uint64_t* size) {
#ifdef _WIN32
    struct _stat64 s;
    if (_wstat64(utf8ToW(path).c_str(), &s) != 0) return false;
#else
    struct stat s;
    if (stat(path.c_str(), &s) != 0) return false;
#endif
    if (size) *size = (uint64_t)s.st_size;
    return true;
}

static int64_t fileMtime(const std::string& path) {
#ifdef _WIN32
    struct _stat64 s;
    if (_wstat64(utf8ToW(path).c_str(), &s) != 0) return 0;
#else
    struct stat s;
    if (stat(path.c_str(), &s) != 0) return 0;
#endif
    return (int64_t)s.st_mtime;
}

std::string xferBaseName(const std::string& p) {
    size_t k = p.find_last_of("/\\:");
    return k == std::string::npos ? p : p.substr(k + 1);
}
std::string xferJoin(const std::string& dir, const std::string& name) {
    if (dir.empty()) return name;
    char last = dir.back();
#ifdef _WIN32
    const char* sep = "\\";
#else
    const char* sep = "/";
#endif
    return (last == '/' || last == '\\') ? dir + name : dir + sep + name;
}
std::string xferSafeName(const std::string& remote) {
    std::string n = xferBaseName(remote), o;
    for (unsigned char c : n) {
        if (c < 32 || std::strchr("<>:\"/\\|?*", c)) o += '_';
        else o += (char)c;
    }
    while (!o.empty() && (o.back() == '.' || o.back() == ' ')) o.pop_back();
    while (!o.empty() && o[0] == '.') o.erase(0, 1);  // no hidden / relative names
    if (o.empty()) o = "download.bin";
    return o;
}

// a name in dir that does not exist yet: NAME.EXT, NAME(1).EXT ...
static std::string uniquePath(const std::string& dir, const std::string& name) {
    std::string p = xferJoin(dir, name);
    if (!xferExists(p)) return p;
    size_t dot = name.find_last_of('.');
    std::string base = dot == std::string::npos ? name : name.substr(0, dot), ext = dot == std::string::npos ? "" : name.substr(dot);
    for (int i = 1; i < 1000; ++i) {
        p = xferJoin(dir, base + "(" + std::to_string(i) + ")" + ext);
        if (!xferExists(p)) return p;
    }
    return xferJoin(dir, name);
}

void Transfer::finish(bool good, const std::string& why) {
    if (done) return;
    done = true;
    ok = good;
    st.message = why;
}

void Transfer::cancel() {
    if (done) return;
    if (send) send(std::string(8, '\x18') + std::string(8, '\x08'));  // CAN x8 + BS x8 (Zmodem / X/Ymodem)
    finish(false, "Cancelled");
}

// ==================================================================== Xmodem / Ymodem
namespace {
const unsigned char SOH = 0x01, STX = 0x02, EOT = 0x04, ACK = 0x06, NAK = 0x15, CAN = 0x18, SUB = 0x1A;

class XYRecv : public Transfer {
public:
    explicit XYRecv(int p) {
        proto = p;
        sending = false;
        batch = p == XP_YMODEM || p == XP_YMODEM_G;
        streaming = p == XP_XMODEM_1KG || p == XP_YMODEM_G;
        useCrc = p != XP_XMODEM;
    }
    ~XYRecv() override {
        if (f) std::fclose(f);
    }
    void start() override {
        expect = batch ? 0 : 1;
        startByte();
    }
    void feed(const char* d, size_t n) override {
        for (size_t i = 0; i < n && !done; ++i) byte((unsigned char)d[i]);
    }
    void tick(int ms) override {
        if (done) return;
        idle += ms;
        if (inBlock && idle > 1000) {  // block interrupted
            inBlock = false;
            pkt.clear();
        }
        int limit = started ? 10000 : 3000;
        if (idle < limit) return;
        idle = 0;
        if (++tries > 10) {
            abort("No response from the sender");
            return;
        }
        if (!started) {
            if (!batch && proto == XP_XMODEM_CRC && tries >= 4) useCrc = false;  // fall back to checksum
            startByte();
        } else if (!streaming) out(NAK);
        else abort("Timed out");
    }

private:
    bool batch, streaming, useCrc;
    bool started = false, inBlock = false, gotEot = false, wantHeader = false;
    int expect = 1, tries = 0, idle = 0, cans = 0;
    std::string pkt;
    FILE* f = nullptr;
    uint64_t fsize = 0;  // Ymodem: from the header (0 = unknown)

    void out(unsigned char c) {
        if (send) send(std::string(1, (char)c));
    }
    void startByte() { out(streaming ? 'G' : useCrc ? 'C' : NAK); }
    void abort(const std::string& why) {
        if (send) send(std::string(5, (char)CAN));
        closeFile(false);
        finish(false, why);
    }
    void closeFile(bool good) {
        if (!f) return;
        std::fclose(f);
        f = nullptr;
        if (good) {
            received.push_back(st.path);
            ++st.filesDone;
        }
    }
    void byte(unsigned char c) {
        idle = 0;
        if (inBlock) {
            pkt += (char)c;
            size_t len = (unsigned char)pkt[0] == STX ? 1024 : 128;
            size_t need = 3 + len + (useCrc ? 2 : 1);
            if (pkt.size() >= need) {
                inBlock = false;
                block(len);
                pkt.clear();
            }
            return;
        }
        if (c == SOH || c == STX) {
            inBlock = true;
            pkt.assign(1, (char)c);
            cans = 0;
            return;
        }
        if (c == CAN) {
            if (++cans >= 2) {
                closeFile(false);
                finish(false, "Cancelled by the sender");
            }
            return;
        }
        cans = 0;
        if (c == EOT) {
            started = true;
            if (batch && !gotEot && !streaming) {  // Ymodem: NAK the first EOT, ACK the second
                gotEot = true;
                out(NAK);
                return;
            }
            out(ACK);
            gotEot = false;
            closeFile(true);
            if (!batch) {
                finish(true, "Transfer complete");
                return;
            }
            expect = 0;  // next header
            tries = 0;
            started = false;
            startByte();
        }
    }
    void block(size_t len) {
        const unsigned char* p = (const unsigned char*)pkt.data();
        int blk = p[1], inv = p[2];
        const unsigned char* data = p + 3;
        bool good;
        if (useCrc) good = crc16x(data, len) == (uint16_t)((p[3 + len] << 8) | p[4 + len]);
        else {
            unsigned sum = 0;
            for (size_t i = 0; i < len; ++i) sum += data[i];
            good = (sum & 0xFF) == p[3 + len];
        }
        if ((blk ^ inv) != 0xFF) good = false;
        if (!good) {
            ++st.errors;
            st.message = "Block error";
            if (streaming) abort("Error in a streaming block");
            else out(NAK);
            return;
        }
        started = true;
        tries = 0;
        if (batch && expect == 0) {  // Ymodem header block
            if (blk != 0) {          // data without a header: treat as one unnamed file
                header("", 0);
                expect = 1;
            } else {
                std::string name((const char*)data, strnlen((const char*)data, len));
                if (name.empty()) {
                    out(ACK);
                    finish(true, st.filesDone ? "Batch complete" : "No files sent");
                    return;
                }
                const char* rest = (const char*)data + name.size() + 1;
                unsigned long long sz = std::strtoull(rest, nullptr, 10);
                header(name, sz);
                out(ACK);
                expect = 1;
                startByte();
                return;
            }
        }
        if (!batch && !f) header(rxName.empty() ? "xmodem.dat" : rxName, 0);
        if (blk == ((expect - 1) & 0xFF)) {  // duplicate
            if (!streaming) out(ACK);
            if (batch && blk == 0) startByte();  // our ACK of the header got lost
            return;
        }
        if (blk != (expect & 0xFF)) {
            abort("Blocks out of sequence");
            return;
        }
        ++expect;
        size_t n = len;
        if (fsize && st.bytes + n > fsize) n = (size_t)(fsize - std::min(fsize, st.bytes));
        if (f && n) std::fwrite(data, 1, n, f);
        st.bytes += n;
        st.block = (int)len;
        if (!streaming) out(ACK);
    }
    void header(const std::string& remote, uint64_t size) {
        std::string name = xferSafeName(remote.empty() ? (rxName.empty() ? "ymodem.dat" : rxName) : remote);
        st.path = overwrite ? xferJoin(dir, name) : uniquePath(dir, name);
        st.file = xferBaseName(st.path);
        st.bytes = 0;
        st.total = size;
        fsize = size;
        st.check = useCrc ? "CRC-16" : "Checksum";
        f = xferOpen(st.path, "wb");
        if (!f) abort("Can't create " + st.path);
    }
};

class XYSend : public Transfer {
public:
    explicit XYSend(int p) {
        proto = p;
        sending = true;
        batch = p == XP_YMODEM || p == XP_YMODEM_G;
        big = p != XP_XMODEM && p != XP_XMODEM_CRC;
    }
    ~XYSend() override {
        if (f) std::fclose(f);
    }
    void start() override {
        st.filesTotal = (int)files.size();
        state = WAIT_START;
        if (!batch && files.empty()) finish(false, "No file to send");
    }
    void feed(const char* d, size_t n) override {
        for (size_t i = 0; i < n && !done; ++i) byte((unsigned char)d[i]);
    }
    void tick(int ms) override {
        if (done) return;
        idle += ms;
        if (idle >= (state == WAIT_START ? 60000 : 10000)) {
            idle = 0;
            if (state == WAIT_START) {
                finish(false, "The receiver did not start");
                return;
            }
            if (++tries > 10) {
                if (send) send(std::string(5, (char)CAN));
                finish(false, "No response from the receiver");
                return;
            }
            resend();
        }
    }
    bool wantsPump() const override { return streaming && state == DATA && !done; }
    void pump() override {
        if (!wantsPump()) return;
        for (int i = 0; i < 16 && state == DATA; ++i) {
            if (!nextBlock()) {
                state = EOT1;
                sendRaw(EOT);
                return;
            }
            sendRaw(last);
        }
    }

private:
    enum { WAIT_START, HEADER_ACK, WAIT_C2, DATA, WAIT_ACK, EOT1, EOT2, FIN_ACK } state = WAIT_START;
    bool batch, big, useCrc = true, streaming = false;
    int idle = 0, tries = 0, cans = 0, blk = 1;
    size_t fileIx = 0;
    FILE* f = nullptr;
    std::string last;  // the block in flight

    void sendRaw(unsigned char c) {
        if (send) send(std::string(1, (char)c));
    }
    void sendRaw(const std::string& s) {
        if (send) send(s);
    }
    std::string makeBlock(int num, const unsigned char* data, size_t len) {
        std::string b;
        b += (char)(len == 1024 ? STX : SOH);
        b += (char)(num & 0xFF);
        b += (char)(~num & 0xFF);
        b.append((const char*)data, len);
        if (useCrc) {
            uint16_t c = crc16x(data, len);
            b += (char)(c >> 8);
            b += (char)(c & 0xFF);
        } else {
            unsigned s = 0;
            for (size_t i = 0; i < len; ++i) s += data[i];
            b += (char)(s & 0xFF);
        }
        return b;
    }
    bool openNext() {
        if (f) {
            std::fclose(f);
            f = nullptr;
        }
        if (fileIx >= files.size()) return false;
        st.path = files[fileIx++];
        st.file = xferBaseName(st.path);
        f = xferOpen(st.path, "rb");
        if (!f) {
            finish(false, "Can't open " + st.path);
            return false;
        }
        uint64_t sz = 0;
        xferExists(st.path, &sz);
        st.total = sz;
        st.bytes = 0;
        blk = 1;
        return true;
    }
    void sendHeader(bool empty) {
        unsigned char buf[1024] = {0};
        size_t len = 128;
        if (!empty) {
            std::string info = st.file;
            std::string meta = std::to_string(st.total) + " " + [&] {
                char o[32];
                std::snprintf(o, sizeof o, "%llo", (unsigned long long)fileMtime(st.path));
                return std::string(o);
            }() + " 100644";
            size_t need = info.size() + 1 + meta.size() + 1;
            if (need > 128) len = 1024;
            std::memcpy(buf, info.data(), std::min(info.size(), len - 2));
            std::memcpy(buf + info.size() + 1, meta.data(), std::min(meta.size(), len - info.size() - 2));
        }
        last = makeBlock(0, buf, len);
        sendRaw(last);
        state = empty ? FIN_ACK : HEADER_ACK;
    }
    bool nextBlock() {
        unsigned char buf[1024];
        size_t want = big ? 1024 : 128;
        size_t n = f ? std::fread(buf, 1, want, f) : 0;
        if (n == 0) return false;
        if (big && n <= 128) want = 128;  // short last block
        std::memset(buf + n, SUB, want - n);
        last = makeBlock(blk++, buf, want);
        st.bytes += n;
        st.block = (int)want;
        return true;
    }
    void resend() {
        switch (state) {
            case HEADER_ACK:
            case FIN_ACK:
            case WAIT_ACK: sendRaw(last); break;
            case EOT1:
            case EOT2: sendRaw(EOT); break;
            default: break;
        }
    }
    void sendData() {
        if (streaming) {
            state = DATA;
            return;
        }
        if (!nextBlock()) {
            state = EOT1;
            sendRaw(EOT);
            return;
        }
        state = WAIT_ACK;
        sendRaw(last);
    }
    void fileDone() {
        ++st.filesDone;
        if (f) {
            std::fclose(f);
            f = nullptr;
        }
        if (!batch) {
            finish(true, "Transfer complete");
            return;
        }
        state = WAIT_C2;  // the receiver asks for the next header with 'C'
        wantHeader = true;
    }
    bool wantHeader = false;

    void byte(unsigned char c) {
        idle = 0;
        if (c == CAN) {
            if (++cans >= 2) finish(false, "Cancelled by the receiver");
            return;
        }
        cans = 0;
        switch (state) {
            case WAIT_START:
                if (c == 'C' || c == NAK || c == 'G') {
                    useCrc = c != NAK;
                    streaming = c == 'G' && (proto == XP_XMODEM_1KG || proto == XP_YMODEM_G);
                    st.check = useCrc ? "CRC-16" : "Checksum";
                    tries = 0;
                    if (batch) {
                        if (!openNext()) {
                            if (!done) sendHeader(true);
                            return;
                        }
                        sendHeader(false);
                    } else {
                        if (!openNext()) return;
                        sendData();
                    }
                }
                break;
            case HEADER_ACK:
                if (c == ACK) {
                    state = WAIT_C2;
                    wantHeader = false;
                    if (streaming) {  // Ymodem-G: the receiver sends G again
                    }
                } else if (c == NAK) sendRaw(last);
                break;
            case WAIT_C2:
                if (c == 'C' || c == 'G' || c == NAK) {
                    tries = 0;
                    if (wantHeader) {  // between files: next header
                        wantHeader = false;
                        if (!openNext()) {
                            if (!done) sendHeader(true);
                            return;
                        }
                        sendHeader(false);
                    } else sendData();
                }
                break;
            case WAIT_ACK:
                if (c == ACK) {
                    tries = 0;
                    sendData();
                } else if (c == NAK) {
                    ++st.errors;
                    sendRaw(last);
                }
                break;
            case EOT1:
                if (c == NAK && batch) {
                    state = EOT2;
                    sendRaw(EOT);
                } else if (c == ACK) fileDone();
                else if (c == NAK) sendRaw(EOT);
                break;
            case EOT2:
                if (c == ACK) fileDone();
                else if (c == NAK) sendRaw(EOT);
                break;
            case FIN_ACK:
                if (c == ACK) finish(true, "Batch complete");
                else if (c == NAK || c == 'C') sendRaw(last);
                break;
            case DATA: break;  // streaming: errors arrive as CAN
        }
    }
};

// ==================================================================== Zmodem
enum ZType {
    ZRQINIT = 0, ZRINIT, ZSINIT, ZACK, ZFILE, ZSKIP, ZNAK, ZABORT, ZFIN, ZRPOS, ZDATA, ZEOF, ZFERR, ZCRC,
    ZCHALLENGE, ZCOMPL, ZCAN, ZFREECNT, ZCOMMAND, ZSTDERR
};
const unsigned char ZPAD = '*', ZDLE = 0x18, ZBIN = 'A', ZHEX = 'B', ZBIN32 = 'C';
const unsigned char ZCRCE = 'h', ZCRCG = 'i', ZCRCQ = 'j', ZCRCW = 'k', ZRUB0 = 'l', ZRUB1 = 'm';
const unsigned char CANFDX = 0x01, CANOVIO = 0x02, CANFC32 = 0x20, ESCCTL = 0x40;
const unsigned char ZCRESUM = 3;

class Zmodem : public Transfer {
public:
    explicit Zmodem(bool snd) {
        proto = XP_ZMODEM;
        sending = snd;
    }
    ~Zmodem() override {
        if (f) std::fclose(f);
    }
    void start() override {
        st.filesTotal = (int)files.size();
        st.check = "CRC-32";
        if (sending) {
            if (files.empty()) {
                finish(false, "No files to send");
                return;
            }
            out("rz\r");
            hexHeader(ZRQINIT, 0);
            state = S_INIT;
        } else {
            sendZrinit();
            state = R_INIT;
        }
    }
    void feed(const char* d, size_t n) override {
        for (size_t i = 0; i < n && !done; ++i) byte((unsigned char)d[i]);
    }
    void tick(int ms) override {
        if (done) return;
        idle += ms;
        int limit = 10000;
        if (state == S_INIT || state == R_INIT) limit = 5000;
        if (state == S_DATA) limit = 60000;  // streaming: we are the one talking
        if (state == S_FIN) limit = 3000;
        if (idle < limit) return;
        idle = 0;
        if (++tries > 10) {
            cancel();
            st.message = "Timed out";
            return;
        }
        switch (state) {
            case S_INIT: hexHeader(ZRQINIT, 0); break;
            case S_WAITPOS: sendZfile(); break;
            case S_EOF: binHeader(ZEOF, (uint32_t)pos); break;
            case S_WAITACK: sendDataPacket(); break;
            case S_FIN:
                if (tries > 3) {
                    finish(true, "Transfer complete");
                    return;
                }
                hexHeader(ZFIN, 0);
                break;
            case R_INIT: sendZrinit(); break;
            case R_DATA:
            case R_WAITDATA: hexHeader(ZRPOS, (uint32_t)pos); break;
            default: break;
        }
    }
    bool wantsPump() const override { return state == S_DATA && !done; }
    void pump() override {
        for (int i = 0; i < 8 && state == S_DATA && !done; ++i) {
            unsigned char buf[8192];
            size_t want = (size_t)blockLen;
            size_t n = f ? std::fread(buf, 1, want, f) : 0;
            bool eof = n < want;
            unsigned char end = eof ? ZCRCE : (++sinceAck >= 16 ? ZCRCQ : ZCRCG);
            if (end == ZCRCQ) sinceAck = 0;
            dataPacket(buf, n, end);
            pos += n;
            st.bytes = pos;
            if (eof) {
                binHeader(ZEOF, (uint32_t)pos);
                state = S_EOF;
                tries = 0;
                idle = 0;
            }
        }
    }

private:
    enum State { S_INIT, S_WAITPOS, S_DATA, S_WAITACK, S_EOF, S_FIN, R_INIT, R_FILEINFO, R_WAITDATA, R_DATA, R_SINIT };
    State state = R_INIT;
    FILE* f = nullptr;
    uint64_t pos = 0;
    int idle = 0, tries = 0, sinceAck = 0, blockLen = 1024, goodRun = 0;
    size_t fileIx = 0;
    bool use32 = true, escCtl = false, rxStream = true;
    unsigned char lastSent = 0;
    std::vector<unsigned char> pending;  // ZCRCW mode: the packet waiting for its ACK
    unsigned char pendingEnd = 0;

    // ---- output
    void out(const std::string& s) {
        if (send) send(s);
    }
    void esc(std::string& o, unsigned char c) {
        bool need = false;
        switch (c) {
            case ZDLE: case 0x10: case 0x11: case 0x13: case 0x90: case 0x91: case 0x93: need = true; break;
            case 0x0D: case 0x8D: need = (lastSent & 0x7F) == '@'; break;
            case 0xFF: need = false; break;
            default: need = escCtl && (c & 0x60) == 0; break;
        }
        if (need) {
            o += (char)ZDLE;
            c ^= 0x40;
        }
        o += (char)c;
        lastSent = c;
    }
    static void hex2(std::string& o, unsigned char c) {
        static const char* h = "0123456789abcdef";
        o += h[c >> 4];
        o += h[c & 15];
    }
    static void put4(unsigned char* b, uint32_t v) {
        b[0] = (unsigned char)(v & 0xFF);
        b[1] = (unsigned char)((v >> 8) & 0xFF);
        b[2] = (unsigned char)((v >> 16) & 0xFF);
        b[3] = (unsigned char)((v >> 24) & 0xFF);
    }
    void hexHeader(int type, uint32_t arg) {
        unsigned char b[5];
        b[0] = (unsigned char)type;
        put4(b + 1, arg);
        std::string o = "**";
        o += (char)ZDLE;
        o += (char)ZHEX;
        for (unsigned char c : b) hex2(o, c);
        uint16_t crc = crc16x(b, 5);
        hex2(o, (unsigned char)(crc >> 8));
        hex2(o, (unsigned char)(crc & 0xFF));
        o += "\r\x8a";
        if (type != ZFIN && type != ZACK) o += '\x11';
        out(o);
    }
    void binHeader(int type, uint32_t arg) {
        unsigned char b[5];
        b[0] = (unsigned char)type;
        put4(b + 1, arg);
        std::string o = "*";
        o += (char)ZDLE;
        o += (char)(use32 ? ZBIN32 : ZBIN);
        for (unsigned char c : b) esc(o, c);
        if (use32) {
            uint32_t crc = ~crc32z(b, 5);
            for (int i = 0; i < 4; ++i) esc(o, (unsigned char)(crc >> (8 * i)));
        } else {
            uint16_t crc = crc16x(b, 5);
            esc(o, (unsigned char)(crc >> 8));
            esc(o, (unsigned char)(crc & 0xFF));
        }
        out(o);
    }
    void dataPacket(const unsigned char* d, size_t n, unsigned char end) {
        std::string o;
        o.reserve(n + n / 8 + 16);
        for (size_t i = 0; i < n; ++i) esc(o, d[i]);
        o += (char)ZDLE;
        o += (char)end;
        if (use32) {
            uint32_t crc = crc32z(d, n);
            crc = ~crc32z(&end, 1, crc);
            for (int i = 0; i < 4; ++i) esc(o, (unsigned char)(crc >> (8 * i)));
        } else {
            uint16_t crc = crc16x(d, n);
            crc = crc16x(&end, 1, crc);
            esc(o, (unsigned char)(crc >> 8));
            esc(o, (unsigned char)(crc & 0xFF));
        }
        if (end == ZCRCW) o += '\x11';
        out(o);
    }
    void sendZrinit() {
        // flags in ZF0 (the last byte of the argument); buffer size 0 = full streaming
        hexHeader(ZRINIT, (uint32_t)(CANFDX | CANOVIO | CANFC32) << 24);
    }

    // ---- input: header / data-subpacket parser
    enum In { IN_HUNT, IN_PAD, IN_ZDLE, IN_HEX, IN_BIN, IN_DATA, IN_CRC };
    In in = IN_HUNT;
    bool dle = false;
    int cans = 0;
    int hdrKind = 0;  // ZHEX / ZBIN / ZBIN32
    std::string hexBuf;
    std::vector<unsigned char> hb;    // binary header bytes
    std::vector<unsigned char> data;  // data subpacket
    unsigned char dataEnd = 0;
    std::vector<unsigned char> crcBytes;
    bool data32 = true;
    int afterHeader = 0;  // what the data subpacket belongs to (ZFILE, ZSINIT, ZDATA)

    void byte(unsigned char c) {
        idle = 0;
        // five CANs in a row (ZDLE = CAN) abort at any time
        if (c == ZDLE) {
            if (++cans >= 5) {
                if (f) std::fclose(f);
                f = nullptr;
                finish(false, "Cancelled by the remote");
                return;
            }
        } else cans = 0;
        switch (in) {
            case IN_HUNT:
                if (c == ZPAD) in = IN_PAD;
                return;
            case IN_PAD:
                if (c == ZPAD) return;
                if (c == ZDLE) {
                    in = IN_ZDLE;
                    return;
                }
                in = IN_HUNT;
                return;
            case IN_ZDLE:
                if (c == ZHEX) {
                    in = IN_HEX;
                    hexBuf.clear();
                } else if (c == ZBIN || c == ZBIN32) {
                    in = IN_BIN;
                    hdrKind = c;
                    hb.clear();
                    dle = false;
                } else if (c != ZDLE) in = IN_HUNT;
                return;
            case IN_HEX: {
                bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
                if (!isHex) {
                    in = IN_HUNT;
                    return;
                }
                hexBuf += (char)c;
                if (hexBuf.size() == 14) {
                    in = IN_HUNT;
                    unsigned char b[7];
                    for (int i = 0; i < 7; ++i) b[i] = (unsigned char)std::strtoul(hexBuf.substr(i * 2, 2).c_str(), nullptr, 16);
                    uint16_t crc = crc16x(b, 5);
                    if (crc != (uint16_t)((b[5] << 8) | b[6])) {
                        badHeader();
                        return;
                    }
                    data32 = false;
                    header(b[0], b + 1);
                }
                return;
            }
            case IN_BIN: {
                int v = unesc(c);
                if (v < 0) return;
                if (v > 0xFF) {  // a frame end inside a header: garbage
                    in = IN_HUNT;
                    return;
                }
                hb.push_back((unsigned char)v);
                size_t need = hdrKind == ZBIN32 ? 9 : 7;
                if (hb.size() == need) {
                    in = IN_HUNT;
                    bool good;
                    if (hdrKind == ZBIN32) {
                        uint32_t crc = ~crc32z(hb.data(), 5);
                        uint32_t got = hb[5] | (hb[6] << 8) | (hb[7] << 16) | ((uint32_t)hb[8] << 24);
                        good = crc == got;
                    } else good = crc16x(hb.data(), 5) == (uint16_t)((hb[5] << 8) | hb[6]);
                    if (!good) {
                        badHeader();
                        return;
                    }
                    data32 = hdrKind == ZBIN32;
                    header(hb[0], hb.data() + 1);
                }
                return;
            }
            case IN_DATA: {
                int v = unesc(c);
                if (v < 0) return;
                if (v > 0xFF) {
                    dataEnd = (unsigned char)(v - 0x100);
                    in = IN_CRC;
                    crcBytes.clear();
                    return;
                }
                data.push_back((unsigned char)v);
                if (data.size() > 8192) {  // runaway: lost the frame end
                    in = IN_HUNT;
                    dataError();
                }
                return;
            }
            case IN_CRC: {
                int v = unesc(c);
                if (v < 0) return;
                if (v > 0xFF) {
                    in = IN_HUNT;
                    dataError();
                    return;
                }
                crcBytes.push_back((unsigned char)v);
                if ((int)crcBytes.size() == (data32 ? 4 : 2)) {
                    bool good;
                    if (data32) {
                        uint32_t crc = crc32z(data.data(), data.size());
                        crc = ~crc32z(&dataEnd, 1, crc);
                        uint32_t got = crcBytes[0] | (crcBytes[1] << 8) | (crcBytes[2] << 16) | ((uint32_t)crcBytes[3] << 24);
                        good = crc == got;
                    } else {
                        uint16_t crc = crc16x(data.data(), data.size());
                        crc = crc16x(&dataEnd, 1, crc);
                        good = crc == (uint16_t)((crcBytes[0] << 8) | crcBytes[1]);
                    }
                    if (!good) {
                        in = IN_HUNT;
                        dataError();
                        return;
                    }
                    bool more = dataEnd == ZCRCG || dataEnd == ZCRCQ;
                    in = more ? IN_DATA : IN_HUNT;
                    std::vector<unsigned char> d;
                    d.swap(data);
                    subpacket(d, dataEnd);
                }
                return;
            }
        }
    }
    // ZDLE decoding: -1 = need more, 0..255 a byte, 0x100 + c a frame end ZCRCE..ZCRCW
    int unesc(unsigned char c) {
        if (dle) {
            dle = false;
            switch (c) {
                case ZCRCE: case ZCRCG: case ZCRCQ: case ZCRCW: return 0x100 + c;
                case ZRUB0: return 0x7F;
                case ZRUB1: return 0xFF;
                case ZDLE: dle = true; return -1;  // CANs (counted above)
                default:
                    if ((c & 0x60) == 0x40) return c ^ 0x40;
                    return -1;  // invalid: drop
            }
        }
        if (c == ZDLE) {
            dle = true;
            return -1;
        }
        if (c == 0x11 || c == 0x13 || c == 0x91 || c == 0x93) return -1;  // XON/XOFF noise
        return c;
    }
    void expectData(int forHeader) {
        afterHeader = forHeader;
        in = IN_DATA;
        data.clear();
        dle = false;
    }
    void badHeader() {
        ++st.errors;
        st.message = "Header CRC error";
        if (!sending && (state == R_DATA || state == R_WAITDATA)) hexHeader(ZRPOS, (uint32_t)pos);
        else if (!sending && state == R_INIT) sendZrinit();
    }
    void dataError() {
        ++st.errors;
        st.message = "Data CRC error";
        if (!sending) {
            hexHeader(ZRPOS, (uint32_t)pos);
            state = R_WAITDATA;
        }
    }
    static uint32_t get4(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

    // ---- a header arrived
    void header(int type, const unsigned char* p) {
        uint32_t arg = get4(p);
        tries = 0;
        if (sending) senderHeader(type, arg, p);
        else receiverHeader(type, arg, p);
    }

    // ================================================================ receiving
    void receiverHeader(int type, uint32_t arg, const unsigned char* p) {
        switch (type) {
            case ZRQINIT: sendZrinit(); state = R_INIT; break;
            case ZSINIT: expectData(ZSINIT); break;
            case ZFILE:
                st.message.clear();
                fileFlags = p[3];  // ZF0: conversion / management (ZCRESUM = resume)
                expectData(ZFILE);
                break;
            case ZDATA:
                if (!f) {
                    hexHeader(ZRPOS, 0);
                    return;
                }
                if (arg != (uint32_t)pos) {  // not where we are: ask again
                    ++st.errors;
                    hexHeader(ZRPOS, (uint32_t)pos);
                    state = R_WAITDATA;
                    return;
                }
                state = R_DATA;
                expectData(ZDATA);
                break;
            case ZEOF:
                if (!f || arg != (uint32_t)pos) return;  // data still on its way
                std::fclose(f);
                f = nullptr;
                received.push_back(st.path);
                ++st.filesDone;
                st.message = "Received " + st.file;
                sendZrinit();
                state = R_INIT;
                break;
            case ZFIN:
                hexHeader(ZFIN, 0);
                finish(true, st.filesDone ? "Transfer complete" : "No files received");
                break;
            case ZFREECNT: hexHeader(ZACK, 0); break;
            case ZCHALLENGE: hexHeader(ZACK, arg); break;
            case ZCOMMAND:  // never run remote commands
                hexHeader(ZCOMPL, 1);
                break;
            case ZCAN:
            case ZABORT:
                if (f) std::fclose(f);
                f = nullptr;
                hexHeader(ZFIN, 0);
                finish(false, "Aborted by the remote");
                break;
            default: break;
        }
    }
    unsigned char fileFlags = 0;
    std::string lastRemote;

    void subpacket(const std::vector<unsigned char>& d, unsigned char end) {
        if (sending) return;
        idle = 0;
        switch (afterHeader) {
            case ZSINIT:
                hexHeader(ZACK, 1);
                break;
            case ZFILE: openRx(d); break;
            case ZDATA:
                if (state != R_DATA) return;
                if (f && !d.empty()) std::fwrite(d.data(), 1, d.size(), f);
                pos += d.size();
                st.bytes = pos;
                st.block = (int)d.size();
                if (end == ZCRCW || end == ZCRCQ) hexHeader(ZACK, (uint32_t)pos);
                break;
            default: break;
        }
    }
    void openRx(const std::vector<unsigned char>& d) {
        std::string name((const char*)d.data(), strnlen((const char*)d.data(), d.size()));
        if (f && xferSafeName(name) == lastRemote) {  // the same ZFILE again (our ZRPOS was lost)
            hexHeader(ZRPOS, (uint32_t)pos);
            state = R_WAITDATA;
            return;
        }
        if (f) {
            std::fclose(f);
            f = nullptr;
        }
        lastRemote = xferSafeName(name);
        std::string info;
        if (name.size() + 1 < d.size()) info.assign((const char*)d.data() + name.size() + 1);
        uint64_t size = std::strtoull(info.c_str(), nullptr, 10);
        std::string safe = xferSafeName(name);
        std::string path = xferJoin(dir, safe);
        uint64_t have = 0;
        bool exists = xferExists(path, &have);
        pos = 0;
        if (exists && (resume || fileFlags == ZCRESUM) && have > 0 && size > 0 && have < size) {
            f = xferOpen(path, "ab");
            pos = have;
            st.message = "Resuming at " + std::to_string(have);
        } else if (exists && size > 0 && have == size && (resume || fileFlags == ZCRESUM)) {
            // already complete: skip it
            st.message = "Already have " + safe;
            hexHeader(ZSKIP, 0);
            state = R_INIT;
            return;
        } else {
            if (exists && !overwrite) path = uniquePath(dir, safe);
            f = xferOpen(path, "wb");
        }
        if (!f) {
            hexHeader(ZSKIP, 0);  // can't write it
            st.message = "Can't create " + path;
            ++st.errors;
            return;
        }
        st.path = path;
        st.file = xferBaseName(path);
        st.total = size;
        st.start = pos;
        st.bytes = pos;
        hexHeader(ZRPOS, (uint32_t)pos);
        state = R_WAITDATA;
    }

    // ================================================================ sending
    void senderHeader(int type, uint32_t arg, const unsigned char* p) {
        switch (type) {
            case ZRINIT: {
                unsigned char flags = p[3];
                use32 = (flags & CANFC32) != 0;
                escCtl = (flags & ESCCTL) != 0;
                int buf = p[0] | (p[1] << 8);
                rxStream = buf == 0 && (flags & CANOVIO);
                if (buf > 0) blockLen = std::clamp(buf, 32, 1024);
                st.check = use32 ? "CRC-32" : "CRC-16";
                if (state == S_EOF || state == S_INIT || state == S_WAITPOS) {
                    if (state == S_EOF) {
                        ++st.filesDone;
                        if (f) std::fclose(f);
                        f = nullptr;
                    }
                    if (state == S_WAITPOS) {  // didn't get our ZFILE
                        sendZfile();
                        return;
                    }
                    nextFile();
                }
                break;
            }
            case ZRPOS:
                if (!f) return;
                if (state == S_DATA || state == S_EOF || state == S_WAITACK) {
                    ++st.errors;
                    st.message = "Error: resending from " + std::to_string(arg);
                    goodRun = 0;
                    blockLen = std::max(256, blockLen / 2);
                } else if (arg > 0) st.message = "Resuming at " + std::to_string(arg);
                pos = arg;
                pendingValid = false;
                st.start = state == S_WAITPOS ? arg : st.start;
                std::fseek(f, (long)arg, SEEK_SET);
                st.bytes = pos;
                binHeader(ZDATA, (uint32_t)pos);
                sinceAck = 0;
                if (rxStream) state = S_DATA;
                else {
                    state = S_WAITACK;
                    sendDataPacket();
                }
                break;
            case ZACK:
                if (state == S_WAITACK) {
                    pendingValid = false;
                    if (pendingEnd == ZCRCE) {
                        state = S_EOF;
                        binHeader(ZEOF, (uint32_t)pos);
                    } else sendDataPacket();
                }
                if (state == S_DATA && ++goodRun > 32 && blockLen < 1024) {
                    blockLen *= 2;
                    goodRun = 0;
                }
                break;
            case ZSKIP:
                if (f) std::fclose(f);
                f = nullptr;
                st.message = "Skipped " + st.file;
                state = S_EOF;  // the receiver sends ZRINIT next
                nextFile();
                break;
            case ZCRC: {  // the receiver wants the file's CRC (to check a partial file)
                uint32_t crc = 0xFFFFFFFFu;
                if (f) {
                    std::fseek(f, 0, SEEK_SET);
                    unsigned char buf[8192];
                    size_t n;
                    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) crc = crc32z(buf, n, crc);
                    std::fseek(f, 0, SEEK_SET);
                }
                hexHeader(ZCRC, ~crc);
                break;
            }
            case ZFIN:
                if (state == S_FIN) {
                    out("OO");
                    finish(true, "Transfer complete");
                }
                break;
            case ZNAK:
                if (state == S_WAITPOS) sendZfile();
                else if (state == S_EOF) binHeader(ZEOF, (uint32_t)pos);
                break;
            case ZCAN:
            case ZABORT: finish(false, "Aborted by the remote"); break;
            case ZFERR: finish(false, "The remote could not write the file"); break;
            default: break;
        }
    }
    void nextFile() {
        if (f) {
            std::fclose(f);
            f = nullptr;
        }
        while (fileIx < files.size()) {
            st.path = files[fileIx++];
            st.file = xferBaseName(st.path);
            f = xferOpen(st.path, "rb");
            if (f) break;
            ++st.errors;
            st.message = "Can't open " + st.path;
        }
        if (!f) {
            state = S_FIN;
            tries = 0;
            hexHeader(ZFIN, 0);
            return;
        }
        uint64_t sz = 0;
        xferExists(st.path, &sz);
        st.total = sz;
        st.bytes = 0;
        st.start = 0;
        pos = 0;
        sendZfile();
    }
    void sendZfile() {
        state = S_WAITPOS;
        // ZF0 = ZCBIN (binary); ZF1 = 0
        binHeader(ZFILE, (uint32_t)1 << 24);
        uint64_t left = 0;
        int nleft = 0;
        for (size_t i = fileIx; i < files.size(); ++i) {
            uint64_t s = 0;
            if (xferExists(files[i], &s)) left += s;
            ++nleft;
        }
        char info[128];
        std::snprintf(info, sizeof info, "%llu %llo 100644 0 %d %llu", (unsigned long long)st.total,
                      (unsigned long long)fileMtime(st.path), nleft + 1, (unsigned long long)(left + st.total));
        std::vector<unsigned char> d(st.file.begin(), st.file.end());
        d.push_back(0);
        d.insert(d.end(), info, info + std::strlen(info));
        d.push_back(0);
        dataPacket(d.data(), d.size(), ZCRCW);
    }
    void sendDataPacket() {  // ZCRCW mode: one packet, then wait for its ACK
        if (state == S_WAITACK && tries > 0 && pendingValid) {  // timed out: the same packet again
            dataPacket(pending.data(), pending.size(), ZCRCW);
            return;
        }
        unsigned char buf[1024];
        size_t want = (size_t)std::min(blockLen, 1024);
        size_t n = f ? std::fread(buf, 1, want, f) : 0;
        pending.assign(buf, buf + n);
        pendingValid = true;
        pendingEnd = n < want ? ZCRCE : ZCRCW;  // ZCRCE here only marks "the last one"
        dataPacket(buf, n, ZCRCW);
        pos += n;
        st.bytes = pos;
        state = S_WAITACK;
    }
    bool pendingValid = false;
};

// ==================================================================== Kermit
const unsigned char KSOH = 1;
inline char tochar(int x) { return (char)(x + 32); }
inline int unchar(unsigned char c) { return (int)c - 32; }
inline unsigned char ctl(unsigned char c) { return c ^ 64; }

class Kermit : public Transfer {
public:
    explicit Kermit(bool snd) {
        proto = XP_KERMIT;
        sending = snd;
    }
    ~Kermit() override {
        if (f) std::fclose(f);
    }
    void start() override {
        st.filesTotal = (int)files.size();
        if (sending) {
            if (files.empty()) {
                finish(false, "No files to send");
                return;
            }
            seq = 0;
            sendPacket('S', initParams(), 1);
            state = K_SINIT;
        } else {
            state = K_RINIT;
            nakTimer = 0;
        }
    }
    void feed(const char* d, size_t n) override {
        for (size_t i = 0; i < n && !done; ++i) byte((unsigned char)d[i]);
    }
    void tick(int ms) override {
        if (done) return;
        idle += ms;
        int limit = (timeoutSecs > 0 ? timeoutSecs : 7) * 1000;
        if (idle < limit) return;
        idle = 0;
        if (++tries > 12) {
            sendPacket('E', "Too many retries", checkType);
            finish(false, "Too many retries");
            return;
        }
        ++st.errors;
        if (sending) resendLast();
        else nak(expectSeq);
    }
    void cancel() override {
        if (done) return;
        sendPacket('E', "Cancelled by user", checkType);
        finish(false, "Cancelled");
    }

private:
    enum { K_SINIT, K_SFILE, K_SATTR, K_SDATA, K_SEOF, K_SBREAK, K_RINIT, K_RFILE, K_RDATA } state = K_RINIT;
    int seq = 0, expectSeq = 0, idle = 0, tries = 0, nakTimer = 0;
    int checkType = 1, wantCheck = 3, timeoutSecs = 7;
    int maxData = 90;            // data chars per packet (negotiated)
    unsigned char qctl = '#', qbin = 0, rept = 0, eol = '\r';
    bool peerAttrs = false;
    std::string lastPkt;         // for retransmission
    std::string lastAck;         // receiving: our last ACK (a repeated packet gets it again)
    FILE* f = nullptr;
    size_t fileIx = 0;
    std::string pktBuf;
    bool inPkt = false;
    std::string pendingData;     // encoded chars not yet sent (sending)
    bool eofRead = false;

    // ---- packets
    static void check1(std::string& o, const std::string& body) {
        unsigned s = 0;
        for (unsigned char c : body) s += c;
        o += tochar((int)((s + ((s & 192) >> 6)) & 63));
    }
    static uint16_t kcrc(const std::string& body) {
        uint16_t crc = 0;
        for (unsigned char c : body) {
            crc = (uint16_t)((crc >> 4) ^ (((crc ^ c) & 15) * 0x1081));
            crc = (uint16_t)((crc >> 4) ^ (((crc ^ (c >> 4)) & 15) * 0x1081));
        }
        return crc;
    }
    static std::string checkFor(const std::string& body, int type) {
        std::string o;
        if (type == 1) check1(o, body);
        else if (type == 2) {
            unsigned s = 0;
            for (unsigned char c : body) s += c;
            s &= 07777;
            o += tochar((int)((s >> 6) & 63));
            o += tochar((int)(s & 63));
        } else {
            uint16_t c = kcrc(body);
            o += tochar((c >> 12) & 0x0F);
            o += tochar((c >> 6) & 0x3F);
            o += tochar(c & 0x3F);
        }
        return o;
    }
    void sendPacket(char type, const std::string& data, int ctype, int s = -1) {
        if (s < 0) s = seq;
        int clen = ctype == 3 ? 3 : ctype;
        std::string body;
        int len = 2 + (int)data.size() + clen;  // SEQ TYPE DATA CHECK
        if (len <= 94) {
            body += tochar(len);
            body += tochar(s & 63);
            body += type;
            body += data;
        } else {  // long packet
            int x = (int)data.size() + clen;
            std::string h;
            h += tochar(0);
            h += tochar(s & 63);
            h += type;
            h += tochar(x / 95);
            h += tochar(x % 95);
            std::string hc;
            check1(hc, h);
            body = h + hc + data;
        }
        std::string o;
        o += (char)KSOH;
        o += body;
        o += checkFor(body, ctype);
        o += (char)eol;
        if (type != 'Y' && type != 'N') lastPkt = o;
        if (type == 'Y') lastAck = o;
        if (send) send(o);
    }
    void resendLast() {
        if (!lastPkt.empty() && send) send(lastPkt);
    }
    void ack(int s, const std::string& data = "") { sendPacket('Y', data, checkType, s); }
    void nak(int s) { sendPacket('N', "", checkType, s); }

    std::string initParams() const {
        std::string p;
        p += tochar(94);                 // MAXL
        p += tochar(timeoutSecs);        // TIME
        p += tochar(0);                  // NPAD
        p += (char)ctl(0);               // PADC
        p += tochar('\r');               // EOL
        p += '#';                        // QCTL
        p += 'Y';                        // QBIN: will do 8th-bit prefixing if asked
        p += (char)('0' + wantCheck);    // CHKT
        p += '~';                        // REPT
        p += tochar(2 | 8);              // CAPAS: long packets, attributes
        p += tochar(1);                  // WINDO
        p += tochar(4000 / 95);          // MAXLX1
        p += tochar(4000 % 95);          // MAXLX2
        return p;
    }
    // the other side's Send-Init (or its ACK): agree on the settings
    void takeParams(const std::string& d, bool weAreSender) {
        auto at = [&](size_t i, int def) { return i < d.size() ? (unsigned char)d[i] : def; };
        int maxl = d.size() > 0 ? unchar(at(0, 0)) : 80;
        int time = d.size() > 1 ? unchar(at(1, 0)) : 7;
        if (time > 0) timeoutSecs = std::clamp(time, 2, 30);
        unsigned char peol = d.size() > 4 ? (unsigned char)unchar(at(4, 0)) : '\r';
        eol = peol ? peol : '\r';
        qctl = d.size() > 5 ? at(5, '#') : '#';
        unsigned char pq = d.size() > 6 ? at(6, 'N') : 'N';
        // 8th-bit prefix: used when one side asks with a character and the other says Y
        if ((pq >= 33 && pq <= 62) || (pq >= 96 && pq <= 126)) qbin = pq;
        else qbin = 0;
        int pc = d.size() > 7 ? at(7, '1') - '0' : 1;
        if (pc < 1 || pc > 3) pc = 1;
        checkType = weAreSender ? (pc == wantCheck ? wantCheck : 1) : pc;
        unsigned char pr = d.size() > 8 ? at(8, ' ') : ' ';
        rept = pr == '~' ? '~' : 0;
        int capas = d.size() > 9 ? unchar(at(9, ' ')) : 0;
        size_t i = 9;
        while (i < d.size() && (unchar((unsigned char)d[i]) & 1)) ++i;  // more CAPAS bytes
        bool longp = (capas & 2) != 0;
        peerAttrs = (capas & 8) != 0;
        int maxlx = 0;
        if (longp && i + 3 < d.size() + 1) {
            int x1 = i + 2 < d.size() ? unchar((unsigned char)d[i + 2]) : 0;
            int x2 = i + 3 < d.size() ? unchar((unsigned char)d[i + 3]) : 0;
            maxlx = x1 * 95 + x2;
            if (maxlx == 0) maxlx = 500;
        }
        int clen = checkType == 3 ? 3 : checkType;
        int lim = longp ? std::min(maxlx, 4000) : std::min(maxl, 94);
        maxData = std::max(10, lim - 2 - clen - (longp ? 4 : 0) - 4);
        st.check = checkType == 3 ? "CRC-16" : checkType == 2 ? "Checksum-12" : "Checksum-6";
        st.block = maxData;
    }

    // ---- data encoding
    void encodeByte(std::string& o, unsigned char b) const {
        if (qbin && (b & 0x80)) {
            o += (char)qbin;
            b &= 0x7F;
        }
        unsigned char a = b & 0x7F;
        if (a < 32 || a == 127) {
            o += (char)qctl;
            b = ctl(b);
        } else if (a == qctl || (qbin && a == qbin) || (rept && a == rept)) {
            o += (char)qctl;
        }
        o += (char)b;
    }
    std::string decode(const std::string& d) const {
        std::string o;
        for (size_t i = 0; i < d.size(); ++i) {
            unsigned char c = (unsigned char)d[i];
            int count = 1;
            if (rept && c == rept && i + 1 < d.size()) {
                count = unchar((unsigned char)d[++i]);
                if (i + 1 >= d.size()) break;
                c = (unsigned char)d[++i];
            }
            unsigned char hi = 0;
            if (qbin && c == qbin && i + 1 < d.size()) {
                hi = 0x80;
                c = (unsigned char)d[++i];
            }
            if (c == qctl && i + 1 < d.size()) {
                c = (unsigned char)d[++i];
                unsigned char a = c & 0x7F;
                if ((a >= 0x3F && a <= 0x5F)) c = ctl(c);
            }
            c |= hi;
            o.append((size_t)std::max(1, count), (char)c);
        }
        return o;
    }

    // ---- input
    void byte(unsigned char c) {
        if (c == KSOH) {
            inPkt = true;
            pktBuf.clear();
            return;
        }
        if (!inPkt) return;
        if (c == '\r' || c == '\n') {
            if (!pktBuf.empty()) {
                // a CR ends the packet if we have its declared length; else it's noise
            }
        }
        pktBuf += (char)c;
        // complete?
        if (pktBuf.size() < 2) return;
        int len = unchar((unsigned char)pktBuf[0]);
        size_t total;
        if (len == 0) {  // long packet: LEN SEQ TYPE X1 X2 HCHECK
            if (pktBuf.size() < 6) return;
            int x = unchar((unsigned char)pktBuf[3]) * 95 + unchar((unsigned char)pktBuf[4]);
            total = 6 + (size_t)x;
        } else {
            if (len < 3) {
                inPkt = false;
                return;
            }
            total = 1 + (size_t)len;
        }
        if (pktBuf.size() < total) return;
        inPkt = false;
        packet(pktBuf.substr(0, total));
    }
    void packet(const std::string& p) {
        idle = 0;
        int len = unchar((unsigned char)p[0]);
        int s = unchar((unsigned char)p[1]);
        char type = p[2];
        // which block check? Send-Init and its ACK (and a NAK before agreement) use type 1
        int ct = checkType;
        bool initPkt = type == 'S' || (sending && state == K_SINIT);
        if (initPkt) ct = 1;
        int clen = ct == 3 ? 3 : ct;
        std::string body, data, chk;
        if (len == 0) {
            std::string h = p.substr(0, 5), hc;
            check1(hc, h);
            if (hc[0] != p[5]) {
                bad(s);
                return;
            }
            size_t dl = p.size() - 6 - clen;
            data = p.substr(6, dl);
            body = p.substr(0, 6 + dl);
            chk = p.substr(6 + dl);
        } else {
            if ((int)p.size() < 3 + clen) {
                bad(s);
                return;
            }
            data = p.substr(3, p.size() - 3 - clen);
            body = p.substr(0, p.size() - clen);
            chk = p.substr(p.size() - clen);
        }
        if (checkFor(body, ct) != chk) {
            bad(s);
            return;
        }
        tries = 0;
        if (type == 'E') {
            if (f) std::fclose(f);
            f = nullptr;
            finish(false, "Remote error: " + data);
            return;
        }
        if (sending) senderPacket(type, s, data);
        else receiverPacket(type, s, data);
    }
    void bad(int s) {
        ++st.errors;
        st.message = "Packet error";
        if (!sending) nak(expectSeq);
        else resendLast();
        (void)s;
    }

    // ================================================================ receiving
    void receiverPacket(char type, int s, const std::string& data) {
        if (s == ((expectSeq + 63) & 63) && state != K_RINIT) {  // a repeat of the last one
            if (!lastAck.empty() && send) send(lastAck);
            return;
        }
        if (s != expectSeq) {
            nak(expectSeq);
            return;
        }
        switch (type) {
            case 'S':
                takeParams(data, false);
                {
                    // our answer: our parameters, with the check type they asked for
                    std::string p = initParams();
                    p[7] = (char)('0' + checkType);
                    if (qbin) p[6] = 'Y';
                    int saved = checkType;
                    checkType = 1;
                    ack(s, p);
                    checkType = saved;
                }
                state = K_RFILE;
                break;
            case 'F': {
                std::string name = decode(data);
                std::string safe = xferSafeName(name);
                st.path = overwrite ? xferJoin(dir, safe) : uniquePath(dir, safe);
                st.file = xferBaseName(st.path);
                st.bytes = 0;
                st.total = 0;
                f = xferOpen(st.path, "wb");
                if (!f) {
                    sendPacket('E', "Can't create file", checkType, s);
                    finish(false, "Can't create " + st.path);
                    return;
                }
                ack(s, st.file);
                state = K_RDATA;
                break;
            }
            case 'A': {  // attributes: '1' = exact length
                for (size_t i = 0; i + 1 < data.size();) {
                    char tag = data[i];
                    int l = unchar((unsigned char)data[i + 1]);
                    std::string v = data.substr(i + 2, std::max(0, l));
                    if (tag == '1') st.total = std::strtoull(v.c_str(), nullptr, 10);
                    else if (tag == '!' && !st.total) st.total = std::strtoull(v.c_str(), nullptr, 10) * 1024;
                    i += 2 + (size_t)std::max(0, l);
                }
                ack(s, "Y");
                break;
            }
            case 'D': {
                std::string d = decode(data);
                if (f) std::fwrite(d.data(), 1, d.size(), f);
                st.bytes += d.size();
                ack(s);
                break;
            }
            case 'Z':
                if (f) {
                    std::fclose(f);
                    f = nullptr;
                    if (data == "D") {
                        std::remove(st.path.c_str());
                    } else {
                        received.push_back(st.path);
                        ++st.filesDone;
                    }
                }
                ack(s);
                state = K_RFILE;
                break;
            case 'B':
                ack(s);
                finish(true, st.filesDone ? "Transfer complete" : "No files received");
                return;
            case 'X':  // text to the screen: accept and ignore
                ack(s);
                break;
            default:
                ack(s);
                break;
        }
        expectSeq = (expectSeq + 1) & 63;
    }

    // ================================================================ sending
    void senderPacket(char type, int s, const std::string& data) {
        if (type == 'N') {
            // a NAK for the next packet means the current one got through
            if (s == ((seq + 1) & 63)) type = 'Y';
            else {
                ++st.errors;
                resendLast();
                return;
            }
        }
        if (type != 'Y' || s != seq) return;
        switch (state) {
            case K_SINIT:
                takeParams(data, true);
                seq = (seq + 1) & 63;
                startFile();
                break;
            case K_SFILE:
                seq = (seq + 1) & 63;
                if (peerAttrs) {
                    state = K_SATTR;
                    std::string sz = std::to_string(st.total);
                    std::string a;
                    a += '1';
                    a += tochar((int)sz.size());
                    a += sz;
                    sendPacket('A', a, checkType);
                } else sendData();
                break;
            case K_SATTR:
                seq = (seq + 1) & 63;
                if (!data.empty() && data[0] == 'N') {  // refused: skip the file
                    if (f) std::fclose(f);
                    f = nullptr;
                    state = K_SEOF;
                    sendPacket('Z', "D", checkType);
                    return;
                }
                sendData();
                break;
            case K_SDATA:
                seq = (seq + 1) & 63;
                if (!data.empty() && (data[0] == 'X' || data[0] == 'Z')) {  // interrupt
                    state = K_SEOF;
                    sendPacket('Z', "D", checkType);
                    return;
                }
                sendData();
                break;
            case K_SEOF:
                seq = (seq + 1) & 63;
                ++st.filesDone;
                startFile();
                break;
            case K_SBREAK:
                finish(true, "Transfer complete");
                break;
            default: break;
        }
    }
    void startFile() {
        if (f) {
            std::fclose(f);
            f = nullptr;
        }
        while (fileIx < files.size()) {
            st.path = files[fileIx++];
            f = xferOpen(st.path, "rb");
            if (f) break;
            ++st.errors;
        }
        if (!f) {
            state = K_SBREAK;
            sendPacket('B', "", checkType);
            return;
        }
        st.file = xferBaseName(st.path);
        uint64_t sz = 0;
        xferExists(st.path, &sz);
        st.total = sz;
        st.bytes = 0;
        eofRead = false;
        pendingData.clear();
        std::string n;
        for (unsigned char c : st.file) encodeByte(n, c);
        state = K_SFILE;
        sendPacket('F', n, checkType);
    }
    void sendData() {
        // fill a packet with encoded data
        std::string out;
        while ((int)out.size() < maxData) {
            if (pendingData.empty()) {
                if (eofRead) break;
                unsigned char buf[2048];
                size_t n = f ? std::fread(buf, 1, sizeof buf, f) : 0;
                if (n == 0) {
                    eofRead = true;
                    break;
                }
                std::string enc;
                for (size_t i = 0; i < n;) {
                    size_t j = i;
                    while (rept && j < n && buf[j] == buf[i] && j - i < 94) ++j;
                    size_t run = rept ? j - i : 1;
                    if (rept && run > 3) {
                        enc += (char)rept;
                        enc += tochar((int)run);
                        encodeByte(enc, buf[i]);
                        i += run;
                    } else {
                        encodeByte(enc, buf[i]);
                        ++i;
                    }
                }
                pendingData = enc;
            }
            // take whole encoded units (never split a prefix from its character)
            size_t room = (size_t)maxData - out.size();
            size_t take = 0;
            while (take < pendingData.size()) {
                size_t u = unitLen(pendingData, take);
                if (take + u > room) break;
                take += u;
            }
            if (take == 0) break;
            out += pendingData.substr(0, take);
            pendingData.erase(0, take);
        }
        if (out.empty()) {
            state = K_SEOF;
            if (f) std::fclose(f);
            f = nullptr;
            st.bytes = st.total;
            sendPacket('Z', "", checkType);
            return;
        }
        state = K_SDATA;
        st.bytes = std::min<uint64_t>(st.total, st.bytes + countBytes(out));
        sendPacket('D', out, checkType);
    }
    size_t unitLen(const std::string& s, size_t i) const {
        size_t k = i;
        if (rept && (unsigned char)s[k] == rept && k + 2 < s.size() + 1) k += 2;
        if (qbin && k < s.size() && (unsigned char)s[k] == qbin) ++k;
        if (k < s.size() && (unsigned char)s[k] == qctl) ++k;
        return k + 1 - i;
    }
    size_t countBytes(const std::string& enc) const {
        size_t n = 0;
        for (size_t i = 0; i < enc.size();) {
            size_t u = unitLen(enc, i);
            if (rept && (unsigned char)enc[i] == rept && i + 1 < enc.size()) n += (size_t)unchar((unsigned char)enc[i + 1]);
            else ++n;
            i += u;
        }
        return n;
    }
};

// ==================================================================== ASCII upload
class AsciiSend : public Transfer {
public:
    AsciiSend() {
        proto = XP_ASCII;
        sending = true;
    }
    ~AsciiSend() override {
        if (f) std::fclose(f);
    }
    void start() override {
        st.filesTotal = (int)files.size();
        if (files.empty()) {
            finish(false, "No file to send");
            return;
        }
        st.path = files[0];
        st.file = xferBaseName(st.path);
        xferExists(st.path, &st.total);
        f = xferOpen(st.path, "rb");
        if (!f) finish(false, "Can't open " + st.path);
        st.check = "None";
    }
    void feed(const char*, size_t) override {}
    void tick(int ms) override {
        if (wait > 0) wait -= ms;
    }
    bool wantsPump() const override { return !done && wait <= 0; }
    void pump() override {
        if (done || wait > 0 || !f) return;
        std::string out;
        for (int i = 0; i < 4096; ++i) {
            int c = std::fgetc(f);
            if (c == EOF) {
                if (!out.empty() && send) send(out);
                std::fclose(f);
                f = nullptr;
                ++st.filesDone;
                finish(true, "Upload complete");
                return;
            }
            ++st.bytes;
            if (c == '\n') {
                if (prevCr) {
                    prevCr = false;
                    continue;
                }
                c = '\r';
            }
            prevCr = c == '\r';
            if (c == 0x1A) continue;
            out += (char)c;
            if (c == '\r' && asciiLineDelay > 0) {
                wait = asciiLineDelay;
                break;
            }
            if (asciiCharDelay > 0) {
                wait = asciiCharDelay;
                break;
            }
        }
        if (!out.empty() && send) send(out);
    }

private:
    FILE* f = nullptr;
    int wait = 0;
    bool prevCr = false;
};

}  // namespace

std::unique_ptr<Transfer> makeTransfer(int proto, bool sending) {
    std::unique_ptr<Transfer> t;
    switch (proto) {
        case XP_ZMODEM: t.reset(new Zmodem(sending)); break;
        case XP_KERMIT: t.reset(new Kermit(sending)); break;
        case XP_ASCII:
            if (sending) t.reset(new AsciiSend());
            break;
        default:
            if (proto < 0 || proto >= XP_COUNT) break;
            if (sending) t.reset(new XYSend(proto));
            else t.reset(new XYRecv(proto));
            break;
    }
    if (t) t->proto = proto;
    return t;
}

int ZAutoDetect::feed(unsigned char c) {
    // "**" ZDLE "B0" then '0' (ZRQINIT) or '1' (ZRINIT): a rolling window of the last bytes
    std::memmove(buf, buf + 1, 6);
    buf[6] = (char)c;
    static const char pat[6] = {'*', '*', 0x18, 'B', '0', '0'};
    if (std::memcmp(buf + 1, pat, 5) != 0) return 0;
    if (c == '0') return 1;
    if (c == '1') return 2;
    return 0;
}
