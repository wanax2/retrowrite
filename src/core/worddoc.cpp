// worddoc.cpp - reading Word 97-2003 binary documents (.doc): the compound file (OLE2 structured
// storage) that holds them, the File Information Block, the piece table that puts the text
// together, and the formatting RetroWrite keeps - bold, italic and underline from the character
// runs (CHPX), alignment from the paragraph runs (PAPX). Fields show their result; table cells
// become paragraphs. No Windows dependencies (tests/test_worddoc.cpp reads files LibreOffice wrote).
#include "worddoc.h"
#include <algorithm>
#include <cstring>

namespace {

uint16_t u16(const std::string& s, size_t o) { return o + 2 <= s.size() ? (uint16_t)((uint8_t)s[o] | ((uint8_t)s[o + 1] << 8)) : 0; }
uint32_t u32(const std::string& s, size_t o) {
    return o + 4 <= s.size() ? (uint32_t)((uint8_t)s[o] | ((uint8_t)s[o + 1] << 8) | ((uint8_t)s[o + 2] << 16) | ((uint32_t)(uint8_t)s[o + 3] << 24)) : 0;
}

const uint32_t ENDOFCHAIN = 0xFFFFFFFE, FREESECT = 0xFFFFFFFF;

// ---------------------------------------------------------------- the compound file
struct Cfb {
    const std::string& f;
    size_t sec = 512, mini = 64;
    uint32_t cutoff = 4096;
    std::vector<uint32_t> fat, minifat;
    std::string ministream;
    struct Entry {
        std::u16string name;
        int type = 0;
        uint32_t start = 0;
        uint64_t size = 0;
    };
    std::vector<Entry> dir;
    explicit Cfb(const std::string& file) : f(file) {}

    std::string chain(uint32_t start, uint64_t size, bool useMini) {
        std::string out;
        const std::vector<uint32_t>& t = useMini ? minifat : fat;
        size_t ss = useMini ? mini : sec;
        uint32_t s = start;
        size_t guard = 0;
        while (s != ENDOFCHAIN && s != FREESECT && s < t.size() && guard++ < t.size() + 1) {
            if (useMini) {
                size_t o = (size_t)s * ss;
                if (o + ss > ministream.size()) break;
                out.append(ministream, o, ss);
            } else {
                size_t o = (size_t)(s + 1) * ss;
                if (o >= f.size()) break;
                out.append(f, o, std::min(ss, f.size() - o));
            }
            if (size != (uint64_t)-1 && out.size() >= size) break;
            s = t[s];
        }
        if (size != (uint64_t)-1 && out.size() > size) out.resize((size_t)size);
        return out;
    }
    bool open(std::string& err) {
        if (f.size() < 512 || memcmp(f.data(), "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8) != 0) {
            err = "not a compound file";
            return false;
        }
        sec = (size_t)1 << u16(f, 0x1E);
        mini = (size_t)1 << u16(f, 0x20);
        if (sec < 128 || sec > 65536 || mini < 16 || mini > sec) {
            err = "bad sector size";
            return false;
        }
        uint32_t nFat = u32(f, 0x2C), dirStart = u32(f, 0x30), miniStart = u32(f, 0x3C), nMini = u32(f, 0x40);
        uint32_t difat = u32(f, 0x44), nDifat = u32(f, 0x48);
        cutoff = u32(f, 0x38);
        // the FAT sectors: 109 in the header, the rest in the DIFAT chain
        std::vector<uint32_t> fatSecs;
        for (int i = 0; i < 109 && fatSecs.size() < nFat; ++i) fatSecs.push_back(u32(f, 0x4C + i * 4));
        size_t per = sec / 4 - 1;
        for (uint32_t k = 0; k < nDifat && difat != ENDOFCHAIN && difat != FREESECT && fatSecs.size() < nFat; ++k) {
            size_t o = (size_t)(difat + 1) * sec;
            if (o + sec > f.size()) break;
            for (size_t i = 0; i < per && fatSecs.size() < nFat; ++i) fatSecs.push_back(u32(f, o + i * 4));
            difat = u32(f, o + per * 4);
        }
        for (uint32_t fs : fatSecs) {
            size_t o = (size_t)(fs + 1) * sec;
            if (o + sec > f.size()) break;
            for (size_t i = 0; i < sec / 4; ++i) fat.push_back(u32(f, o + i * 4));
        }
        // the directory
        std::string d = chain(dirStart, (uint64_t)-1, false);
        for (size_t o = 0; o + 128 <= d.size(); o += 128) {
            Entry e;
            int nl = std::min<int>(u16(d, o + 64), 64);
            for (int i = 0; i + 1 < nl / 2 * 2 && i < 62; i += 2) {
                char16_t c = (char16_t)u16(d, o + i);
                if (!c) break;
                e.name += c;
            }
            e.type = (uint8_t)d[o + 66];
            e.start = u32(d, o + 116);
            e.size = u32(d, o + 120);
            dir.push_back(e);
        }
        if (dir.empty() || dir[0].type != 5) {
            err = "no root entry";
            return false;
        }
        // the mini stream (kept by the root entry) and its FAT
        if (nMini && miniStart != ENDOFCHAIN) {
            std::string mf = chain(miniStart, (uint64_t)-1, false);
            for (size_t i = 0; i + 4 <= mf.size(); i += 4) minifat.push_back(u32(mf, i));
        }
        ministream = chain(dir[0].start, dir[0].size, false);
        return true;
    }
    bool stream(const std::u16string& name, std::string& out) {
        for (const Entry& e : dir)
            if (e.type == 2 && e.name == name) {
                out = chain(e.start, e.size, e.size < cutoff);
                return true;
            }
        return false;
    }
};

// ---------------------------------------------------------------- sprms
int sprmSize(const std::string& g, size_t at) {  // the operand size of the sprm at g[at]
    uint16_t sprm = u16(g, at);
    switch ((sprm >> 13) & 7) {
        case 0: case 1: return 1;
        case 2: case 4: case 5: return 2;
        case 3: return 4;
        case 7: return 3;
        case 6:
            if (sprm == 0xD608 || sprm == 0xD606) return u16(g, at + 2) + 1;  // sprmTDefTable: a 2-byte size, one too many
            return 1 + (uint8_t)(at + 2 < g.size() ? g[at + 2] : 0);
    }
    return 1;
}
bool boolOp(uint8_t v, bool base) { return v == 1 ? true : v == 0 ? false : v == 0x81 ? !base : v == 0x80 ? base : v != 0; }

struct Run {
    uint32_t fc0, fc1;
    uint8_t attr;
    int align;  // -1: not set
};

// the runs of character (or paragraph) properties from a PlcfBte and its FKPs
void readRuns(const std::string& wd, const std::string& tbl, uint32_t fcPlc, uint32_t lcbPlc, bool para, std::vector<Run>& out) {
    if (!lcbPlc || (size_t)fcPlc + lcbPlc > tbl.size()) return;
    int n = (int)((lcbPlc - 4) / 8);
    for (int i = 0; i < n; ++i) {
        uint32_t pn = u32(tbl, fcPlc + 4 * (n + 1) + 4 * i) & 0x3FFFFF;
        size_t page = (size_t)pn * 512;
        if (page + 512 > wd.size()) continue;
        int crun = (uint8_t)wd[page + 511];
        for (int r = 0; r < crun; ++r) {
            uint32_t a = u32(wd, page + 4 * r), b = u32(wd, page + 4 * (r + 1));
            Run run{a, b, 0, -1};
            if (!para) {
                int bo = (uint8_t)wd[page + 4 * (crun + 1) + r] * 2;
                if (bo) {
                    int cb = (uint8_t)wd[page + bo];
                    std::string g = wd.substr(page + bo + 1, cb);
                    for (size_t k = 0; k + 2 <= g.size();) {
                        uint16_t sprm = u16(g, k);
                        uint8_t v = k + 2 < g.size() ? (uint8_t)g[k + 2] : 0;
                        if (sprm == 0x0835 && boolOp(v, false)) run.attr |= 1;        // sprmCFBold
                        if (sprm == 0x0836 && boolOp(v, false)) run.attr |= 4;        // sprmCFItalic
                        if (sprm == 0x2A3E && v != 0) run.attr |= 2;                  // sprmCKul
                        k += 2 + sprmSize(g, k);
                    }
                }
            } else {
                int bo = (uint8_t)wd[page + 4 * (crun + 1) + r * 13] * 2;
                if (bo) {
                    int cb = (uint8_t)wd[page + bo];
                    size_t start = page + bo + 1, len;
                    if (cb == 0) {
                        cb = (uint8_t)wd[page + bo + 1];
                        start = page + bo + 2;
                        len = (size_t)cb * 2;
                    } else len = (size_t)cb * 2 - 1;
                    std::string g = wd.substr(start, len);
                    for (size_t k = 2; k + 2 <= g.size();) {  // after the style index
                        uint16_t sprm = u16(g, k);
                        if (sprm == 0x2403 || sprm == 0x2461) {                        // sprmPJc80 / sprmPJc
                            int jc = k + 2 < g.size() ? (uint8_t)g[k + 2] : 0;
                            run.align = jc == 1 ? 1 : jc == 2 ? 2 : (jc == 3 || jc == 4 || jc == 5) ? 3 : 0;
                        }
                        k += 2 + sprmSize(g, k);
                    }
                }
            }
            out.push_back(run);
        }
    }
    std::sort(out.begin(), out.end(), [](const Run& x, const Run& y) { return x.fc0 < y.fc0; });
}
const Run* runAt(const std::vector<Run>& v, uint32_t fc) {
    auto it = std::upper_bound(v.begin(), v.end(), fc, [](uint32_t f, const Run& r) { return f < r.fc0; });
    if (it == v.begin()) return nullptr;
    --it;
    return fc < it->fc1 ? &*it : nullptr;
}

const char16_t kCp1252[32] = {0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                              0x2039, 0x0152, 0x8D, 0x017D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                              0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178};

}  // namespace

bool isWordDoc(const std::string& raw) {
    return raw.size() >= 512 && memcmp(raw.data(), "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8) == 0;
}

bool loadWordDoc(const std::string& raw, std::vector<WordPara>& out, std::string& err) {
    Cfb cfb(raw);
    if (!cfb.open(err)) return false;
    std::string wd;
    if (!cfb.stream(u"WordDocument", wd)) {
        err = "this compound file is not a Word document";
        return false;
    }
    if (wd.size() < 0x1AA || u16(wd, 0) != 0xA5EC) {
        err = "not a Word document";
        return false;
    }
    uint16_t nFib = u16(wd, 2), flags = u16(wd, 0x0A);
    if (nFib < 0x00C1) {
        err = "a Word 6 / 95 document (only Word 97 and later are read)";
        return false;
    }
    if (flags & 0x0100) {
        err = "the document is encrypted (password protected)";
        return false;
    }
    std::string tbl;
    if (!cfb.stream((flags & 0x0200) ? u"1Table" : u"0Table", tbl)) {
        err = "the document has no table stream";
        return false;
    }
    // the FIB: its variable parts, to find ccpText and the fc/lcb pairs
    size_t o = 32;
    uint16_t csw = u16(wd, o);
    o += 2 + csw * 2;
    uint16_t cslw = u16(wd, o);
    size_t rgLw = o + 2;
    o += 2 + cslw * 4;
    size_t rgFcLcb = o + 2;
    uint32_t ccpText = u32(wd, rgLw + 3 * 4);
    auto pair = [&](int i, uint32_t& fc, uint32_t& lcb) {
        fc = u32(wd, rgFcLcb + i * 8);
        lcb = u32(wd, rgFcLcb + i * 8 + 4);
    };
    uint32_t fcClx, lcbClx, fcChp, lcbChp, fcPap, lcbPap;
    pair(33, fcClx, lcbClx);
    pair(12, fcChp, lcbChp);
    pair(13, fcPap, lcbPap);
    if (!lcbClx || (size_t)fcClx + lcbClx > tbl.size()) {
        err = "the document's piece table is missing";
        return false;
    }
    // the Clx: skip the Prcs, then the PlcPcd
    size_t c = fcClx, end = fcClx + lcbClx;
    while (c < end && (uint8_t)tbl[c] == 1) c += 3 + u16(tbl, c + 1);
    if (c >= end || (uint8_t)tbl[c] != 2) {
        err = "bad piece table";
        return false;
    }
    uint32_t lcb = u32(tbl, c + 1);
    size_t plc = c + 5;
    int n = (int)((lcb - 4) / 12);
    std::vector<Run> chp, pap;
    readRuns(wd, tbl, fcChp, lcbChp, false, chp);
    readRuns(wd, tbl, fcPap, lcbPap, true, pap);
    // the characters, with the file offset each came from
    struct C {
        char16_t ch;
        uint32_t fc;
    };
    std::vector<C> text;
    for (int i = 0; i < n; ++i) {
        uint32_t cp0 = u32(tbl, plc + 4 * i), cp1 = u32(tbl, plc + 4 * (i + 1));
        if (cp0 >= ccpText) break;
        cp1 = std::min(cp1, ccpText);
        size_t pcd = plc + 4 * (n + 1) + 8 * i;
        uint32_t fc = u32(tbl, pcd + 2);
        bool compressed = (fc & 0x40000000) != 0;
        fc &= 0x3FFFFFFF;
        if (compressed) fc /= 2;
        for (uint32_t cp = cp0; cp < cp1; ++cp) {
            uint32_t at = compressed ? fc + (cp - cp0) : fc + 2 * (cp - cp0);
            char16_t ch;
            if (compressed) {
                if (at >= wd.size()) break;
                uint8_t b = (uint8_t)wd[at];
                ch = b >= 0x80 && b < 0xA0 ? kCp1252[b - 0x80] : b;
            } else {
                if (at + 2 > wd.size()) break;
                ch = (char16_t)u16(wd, at);
            }
            text.push_back({ch, at});
        }
    }
    // paragraphs: \r ends one; fields show their result
    out.clear();
    out.emplace_back();
    int field = 0;           // nesting
    std::vector<bool> inCode;
    for (const C& x : text) {
        char16_t ch = x.ch;
        if (ch == 0x13) {
            inCode.push_back(true);
            ++field;
            continue;
        }
        if (ch == 0x14) {
            if (!inCode.empty()) inCode.back() = false;
            continue;
        }
        if (ch == 0x15) {
            if (!inCode.empty()) inCode.pop_back();
            --field;
            continue;
        }
        if (!inCode.empty() && inCode.back()) continue;
        WordPara& p = out.back();
        if (ch == 0x0D || ch == 0x07 || ch == 0x0B || ch == 0x0C) {
            if (const Run* r = runAt(pap, x.fc))
                if (r->align >= 0) p.align = r->align;
            out.emplace_back();
            if (ch == 0x0C) out.back().pageBefore = true;
            continue;
        }
        if (ch == 0x09) {
            p.text.push_back({U'\t', 0});
            continue;
        }
        if (ch == 0x1E) ch = u'-';
        if (ch < 0x20 || ch == 0x1F) continue;   // pictures, footnote marks, soft hyphens
        if (ch >= 0xF000 && ch <= 0xF0FF) continue;  // symbol-font characters
        uint8_t a = 0;
        if (const Run* r = runAt(chp, x.fc)) a = r->attr;
        p.text.push_back({(char32_t)ch, a});
    }
    // Word ends the main text with a paragraph mark: no empty paragraph after it
    if (out.size() > 1 && out.back().text.empty() && !out.back().pageBefore) out.pop_back();
    // surrogate pairs back together
    for (WordPara& p : out) {
        std::vector<WordChar> t;
        for (size_t i = 0; i < p.text.size(); ++i) {
            char32_t c0 = p.text[i].c;
            if (c0 >= 0xD800 && c0 < 0xDC00 && i + 1 < p.text.size() && p.text[i + 1].c >= 0xDC00 && p.text[i + 1].c < 0xE000) {
                t.push_back({0x10000 + ((c0 - 0xD800) << 10) + (p.text[i + 1].c - 0xDC00), p.text[i].attr});
                ++i;
            } else t.push_back(p.text[i]);
        }
        p.text = std::move(t);
    }
    return true;
}
