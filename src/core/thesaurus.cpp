#include "thesaurus.h"
#include <algorithm>
#include <cstring>
#include <unordered_map>
#include "third_party/miniz.h"
#include "util.h"

namespace {
bool gLoaded = false, gOk = false;
std::string gText;                     // decompressed headword section
std::vector<uint32_t> gLines;          // offsets of each headword line
std::unordered_map<std::string, std::string> gExc;

void load() {
    if (gLoaded) return;
    gLoaded = true;
    std::string blob;
    if (!thesLoadBlob(blob) || blob.size() < 12 || blob.compare(0, 4, "RWTH") != 0) return;
    uint32_t rawLen, compLen;
    memcpy(&rawLen, blob.data() + 4, 4);
    memcpy(&compLen, blob.data() + 8, 4);
    if (compLen + 12 > blob.size()) return;
    std::string raw(rawLen, '\0');
    mz_ulong n = rawLen;
    if (mz_uncompress((unsigned char*)&raw[0], &n, (const unsigned char*)blob.data() + 12, compLen) != MZ_OK) return;
    raw.resize(n);
    size_t sep = raw.find('\0');
    if (sep == std::string::npos) return;
    gText = raw.substr(0, sep);
    std::string exc = raw.substr(sep + 1);
    size_t p = 0;
    while (p < gText.size()) {
        gLines.push_back((uint32_t)p);
        size_t e = gText.find('\n', p);
        if (e == std::string::npos) break;
        p = e + 1;
    }
    p = 0;
    while (p < exc.size()) {
        size_t e = exc.find('\n', p);
        if (e == std::string::npos) e = exc.size();
        std::string line = exc.substr(p, e - p);
        size_t t = line.find('\t');
        if (t != std::string::npos) gExc.emplace(line.substr(0, t), line.substr(t + 1));
        p = e + 1;
    }
    gOk = !gLines.empty();
}

std::string keyAt(size_t i) {
    size_t a = gLines[i];
    size_t t = gText.find('\t', a);
    return gText.substr(a, t - a);
}

// returns the definition part of the line for an exact headword, or empty
bool findExact(const std::string& w, std::string& def) {
    size_t lo = 0, hi = gLines.size();
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (keyAt(mid) < w) lo = mid + 1;
        else hi = mid;
    }
    if (lo >= gLines.size() || keyAt(lo) != w) return false;
    size_t a = gLines[lo];
    size_t t = gText.find('\t', a), e = gText.find('\n', a);
    def = gText.substr(t + 1, e - t - 1);
    return true;
}

std::string lowerAscii(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

std::vector<std::u32string> splitWords(const std::string& s) {
    std::vector<std::u32string> v;
    size_t p = 0;
    while (p <= s.size()) {
        size_t e = s.find(',', p);
        if (e == std::string::npos) e = s.size();
        if (e > p) v.push_back(fromUtf8(s.substr(p, e - p)));
        p = e + 1;
    }
    return v;
}

bool parse(const std::string& w, const std::string& def, ThesEntry& out) {
    out = ThesEntry{};
    out.head = fromUtf8(w);
    size_t p = 0;
    while (p < def.size()) {
        size_t e = def.find('\x1f', p);
        if (e == std::string::npos) e = def.size();
        std::string part = def.substr(p, e - p);
        p = e + 1;
        if (part.empty()) continue;
        ThesGroup g;
        g.pos = part[0];
        std::string body = part.substr(1), ants;
        size_t bang = body.find('!');
        if (bang != std::string::npos) {
            ants = body.substr(bang + 1);
            body = body.substr(0, bang);
        }
        size_t q = 0;
        while (q < body.size()) {
            size_t f = body.find('|', q);
            if (f == std::string::npos) f = body.size();
            auto ws = splitWords(body.substr(q, f - q));
            if (!ws.empty()) g.senses.push_back(ws);
            q = f + 1;
        }
        g.antonyms = splitWords(ants);
        if (!g.senses.empty() || !g.antonyms.empty()) out.groups.push_back(std::move(g));
    }
    return !out.groups.empty();
}

bool endsWith(const std::string& s, const char* suf) {
    size_t n = strlen(suf);
    return s.size() > n && s.compare(s.size() - n, n, suf) == 0;
}
}  // namespace

bool thesAvailable() {
    load();
    return gOk;
}

bool thesIsHead(const std::u32string& word) {
    load();
    if (!gOk) return false;
    std::string def;
    return findExact(lowerAscii(toUtf8(word)), def);
}

bool thesLookup(const std::u32string& word, ThesEntry& out) {
    load();
    if (!gOk) return false;
    std::string w = lowerAscii(toUtf8(word));
    while (!w.empty() && (w.back() == ' ' || w.back() == '.' || w.back() == ',')) w.pop_back();
    if (w.size() > 2 && w.compare(w.size() - 2, 2, "'s") == 0) w.resize(w.size() - 2);
    std::string def;
    if (findExact(w, def)) return parse(w, def, out);
    auto it = gExc.find(w);
    if (it != gExc.end() && findExact(it->second, def)) return parse(it->second, def, out);
    // WordNet "morphy" suffix rules (noun, verb, adjective)
    static const char* rules[][2] = {{"ses", "s"}, {"xes", "x"}, {"zes", "z"}, {"ches", "ch"}, {"shes", "sh"},
                                      {"men", "man"}, {"ies", "y"}, {"es", "e"}, {"es", ""},  {"ed", "e"},
                                      {"ed", ""},     {"ing", "e"}, {"ing", ""}, {"er", ""},  {"est", ""},
                                      {"er", "e"},    {"est", "e"}, {"s", ""},   {"ly", ""}};
    for (auto& r : rules) {
        if (!endsWith(w, r[0])) continue;
        std::string base = w.substr(0, w.size() - strlen(r[0])) + r[1];
        if (base.size() < 2) continue;
        if (findExact(base, def)) return parse(base, def, out);
        // doubled final consonant: "running" -> "run", "bigger" -> "big"
        if (r[1][0] == 0 && base.size() >= 3 && base[base.size() - 1] == base[base.size() - 2]) {
            std::string b2 = base.substr(0, base.size() - 1);
            if (findExact(b2, def)) return parse(b2, def, out);
        }
    }
    return false;
}

const char* thesPosName(char pos) {
    switch (pos) {
        case 'n': return "n";
        case 'v': return "v";
        case 'a': return "a";
        case 'r': return "adv";
        default: return "?";
    }
}
