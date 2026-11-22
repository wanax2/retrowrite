#include "Zip.h"
#include <QtEndian>
#include <cstring>

// ---------------------------------------------------------------- CRC-32

quint32 crc32(const QByteArray& data) {
    static quint32 table[256];
    static bool init = false;
    if (!init) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    quint32 c = 0xFFFFFFFFu;
    for (unsigned char b : data) c = table[(c ^ b) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

// ---------------------------------------------------------------- writer

static void put16(QByteArray& a, quint16 v) { a.append(char(v & 0xFF)); a.append(char(v >> 8)); }
static void put32(QByteArray& a, quint32 v) { put16(a, quint16(v & 0xFFFF)); put16(a, quint16(v >> 16)); }

void ZipWriter::add(const QString& name, const QByteArray& data) {
    Entry e{name.toUtf8(), crc32(data), quint32(data.size()), quint32(m_out.size())};
    put32(m_out, 0x04034b50);
    put16(m_out, 20);          // version needed
    put16(m_out, 0x0800);      // UTF-8 names
    put16(m_out, 0);           // stored
    put16(m_out, 0); put16(m_out, 0x21);  // time, date (1980-01-01)
    put32(m_out, e.crc);
    put32(m_out, e.size);
    put32(m_out, e.size);
    put16(m_out, quint16(e.name.size()));
    put16(m_out, 0);
    m_out.append(e.name);
    m_out.append(data);
    m_entries.append(e);
}

QByteArray ZipWriter::finish() {
    quint32 cdStart = quint32(m_out.size());
    for (const Entry& e : m_entries) {
        put32(m_out, 0x02014b50);
        put16(m_out, 20); put16(m_out, 20);
        put16(m_out, 0x0800); put16(m_out, 0);
        put16(m_out, 0); put16(m_out, 0x21);
        put32(m_out, e.crc); put32(m_out, e.size); put32(m_out, e.size);
        put16(m_out, quint16(e.name.size()));
        put16(m_out, 0); put16(m_out, 0); put16(m_out, 0); put16(m_out, 0);
        put32(m_out, 0);
        put32(m_out, e.offset);
        m_out.append(e.name);
    }
    quint32 cdSize = quint32(m_out.size()) - cdStart;
    put32(m_out, 0x06054b50);
    put16(m_out, 0); put16(m_out, 0);
    put16(m_out, quint16(m_entries.size())); put16(m_out, quint16(m_entries.size()));
    put32(m_out, cdSize); put32(m_out, cdStart);
    put16(m_out, 0);
    return m_out;
}

// ---------------------------------------------------------------- reader

static quint16 get16(const QByteArray& a, qsizetype p) {
    return quint16(uchar(a[p])) | quint16(uchar(a[p + 1])) << 8;
}
static quint32 get32(const QByteArray& a, qsizetype p) {
    return quint32(get16(a, p)) | quint32(get16(a, p + 2)) << 16;
}

bool ZipReader::open(const QByteArray& zipData) {
    m_data = zipData;
    m_entries.clear();
    const qsizetype n = m_data.size();
    if (n < 22) return false;
    qsizetype eocd = -1;
    for (qsizetype p = n - 22; p >= 0 && p >= n - 22 - 65535; --p)
        if (get32(m_data, p) == 0x06054b50) { eocd = p; break; }
    if (eocd < 0) return false;
    quint16 count = get16(m_data, eocd + 10);
    qsizetype p = get32(m_data, eocd + 16);
    for (int i = 0; i < count; ++i) {
        if (p + 46 > n || get32(m_data, p) != 0x02014b50) return false;
        Entry e;
        e.method = get16(m_data, p + 10);
        e.csize = get32(m_data, p + 20);
        e.usize = get32(m_data, p + 24);
        quint16 nl = get16(m_data, p + 28), xl = get16(m_data, p + 30), cl = get16(m_data, p + 32);
        e.localOffset = get32(m_data, p + 42);
        QString name = QString::fromUtf8(m_data.mid(p + 46, nl));
        m_entries.insert(name, e);
        p += 46 + nl + xl + cl;
    }
    return true;
}

QByteArray ZipReader::read(const QString& name, bool* ok) const {
    if (ok) *ok = false;
    auto it = m_entries.find(name);
    if (it == m_entries.end()) return {};
    const Entry& e = *it;
    qsizetype lp = e.localOffset;
    if (lp + 30 > m_data.size() || get32(m_data, lp) != 0x04034b50) return {};
    qsizetype start = lp + 30 + get16(m_data, lp + 26) + get16(m_data, lp + 28);
    QByteArray comp = m_data.mid(start, e.csize);
    if (e.method == 0) { if (ok) *ok = true; return comp; }
    if (e.method != 8) return {};
    QByteArray out;
    if (!inflateRaw(comp, out, e.usize)) return {};
    if (ok) *ok = true;
    return out;
}

// ---------------------------------------------------------------- inflate (RFC 1951)

namespace {
struct Bits {
    const uchar* in; qsizetype len; qsizetype pos = 0;
    quint32 buf = 0; int cnt = 0; bool err = false;
    int need(int n) {
        quint32 v = buf;
        while (cnt < n) {
            if (pos >= len) { err = true; return 0; }
            v |= quint32(in[pos++]) << cnt;
            cnt += 8;
        }
        buf = v >> n;
        cnt -= n;
        return int(v & ((1u << n) - 1));
    }
};

struct Huffman { short count[16]; short symbol[320]; };

int build(Huffman& h, const short* length, int n) {
    std::memset(h.count, 0, sizeof h.count);
    for (int s = 0; s < n; ++s) h.count[length[s]]++;
    if (h.count[0] == n) return 0;
    int left = 1;
    for (int len = 1; len < 16; ++len) { left <<= 1; left -= h.count[len]; if (left < 0) return left; }
    short offs[16]; offs[1] = 0;
    for (int len = 1; len < 15; ++len) offs[len + 1] = offs[len] + h.count[len];
    for (int s = 0; s < n; ++s) if (length[s]) h.symbol[offs[length[s]]++] = short(s);
    return left;
}

int decode(Bits& b, const Huffman& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; ++len) {
        code |= b.need(1);
        if (b.err) return -1;
        int count = h.count[len];
        if (code - count < first) return h.symbol[index + (code - first)];
        index += count; first += count; first <<= 1; code <<= 1;
    }
    return -1;
}

const short kLBase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
const short kLExt[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
const short kDBase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
const short kDExt[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

bool codes(Bits& b, QByteArray& out, const Huffman& lc, const Huffman& dc) {
    for (;;) {
        int sym = decode(b, lc);
        if (sym < 0) return false;
        if (sym < 256) out.append(char(sym));
        else if (sym == 256) return true;
        else {
            sym -= 257;
            if (sym >= 29) return false;
            int len = kLBase[sym] + b.need(kLExt[sym]);
            int ds = decode(b, dc);
            if (ds < 0 || ds >= 30) return false;
            int dist = kDBase[ds] + b.need(kDExt[ds]);
            if (b.err || dist > out.size()) return false;
            qsizetype from = out.size() - dist;
            for (int i = 0; i < len; ++i) out.append(out[from + i]);
        }
    }
}
} // namespace

bool inflateRaw(const QByteArray& in, QByteArray& out, qsizetype expectedSize) {
    Bits b{reinterpret_cast<const uchar*>(in.constData()), in.size()};
    out.clear();
    if (expectedSize > 0) out.reserve(expectedSize);
    int last;
    do {
        last = b.need(1);
        int type = b.need(2);
        if (b.err) return false;
        if (type == 0) {
            b.buf = 0; b.cnt = 0;
            if (b.pos + 4 > b.len) return false;
            quint16 len = quint16(b.in[b.pos] | (b.in[b.pos + 1] << 8));
            b.pos += 4;
            if (b.pos + len > b.len) return false;
            out.append(reinterpret_cast<const char*>(b.in + b.pos), len);
            b.pos += len;
        } else if (type == 1) {
            static Huffman fl, fd;
            static bool made = false;
            if (!made) {
                short l[288];
                int s = 0;
                for (; s < 144; ++s) l[s] = 8;
                for (; s < 256; ++s) l[s] = 9;
                for (; s < 280; ++s) l[s] = 7;
                for (; s < 288; ++s) l[s] = 8;
                build(fl, l, 288);
                for (s = 0; s < 30; ++s) l[s] = 5;
                build(fd, l, 30);
                made = true;
            }
            if (!codes(b, out, fl, fd)) return false;
        } else if (type == 2) {
            static const short order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            int nlen = b.need(5) + 257, ndist = b.need(5) + 1, ncode = b.need(4) + 4;
            if (b.err || nlen > 286 || ndist > 30) return false;
            short lengths[320] = {0};
            for (int i = 0; i < ncode; ++i) lengths[order[i]] = short(b.need(3));
            Huffman lc, dc;
            if (build(lc, lengths, 19) != 0) return false;
            int idx = 0;
            while (idx < nlen + ndist) {
                int sym = decode(b, lc);
                if (sym < 0) return false;
                if (sym < 16) lengths[idx++] = short(sym);
                else {
                    int len = 0, rep;
                    if (sym == 16) { if (idx == 0) return false; len = lengths[idx - 1]; rep = 3 + b.need(2); }
                    else if (sym == 17) rep = 3 + b.need(3);
                    else rep = 11 + b.need(7);
                    if (idx + rep > nlen + ndist) return false;
                    while (rep--) lengths[idx++] = short(len);
                }
            }
            if (lengths[256] == 0) return false;
            int err = build(lc, lengths, nlen);
            if (err < 0 || (err > 0 && nlen - lc.count[0] != 1)) return false;
            err = build(dc, lengths + nlen, ndist);
            if (err < 0 || (err > 0 && ndist - dc.count[0] != 1)) return false;
            if (!codes(b, out, lc, dc)) return false;
        } else return false;
    } while (!last);
    return true;
}
