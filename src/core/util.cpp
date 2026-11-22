#include "util.h"
#include "vgafont.h"
#include <cwctype>

std::string toUtf8(const std::u32string& s) {
    std::string o;
    for (char32_t c : s) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) {
            o += (char)(0xC0 | (c >> 6));
            o += (char)(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            o += (char)(0xE0 | (c >> 12));
            o += (char)(0x80 | ((c >> 6) & 0x3F));
            o += (char)(0x80 | (c & 0x3F));
        } else {
            o += (char)(0xF0 | (c >> 18));
            o += (char)(0x80 | ((c >> 12) & 0x3F));
            o += (char)(0x80 | ((c >> 6) & 0x3F));
            o += (char)(0x80 | (c & 0x3F));
        }
    }
    return o;
}

std::u32string fromUtf8(const std::string& s, bool* valid) {
    std::u32string o;
    bool ok = true;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        char32_t cp;
        int n;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; n = 2; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; n = 3; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; n = 4; }
        else { ok = false; o += 0xFFFD; ++i; continue; }
        if (i + n > s.size()) { ok = false; o += 0xFFFD; break; }
        bool bad = false;
        for (int k = 1; k < n; ++k) {
            unsigned char cc = (unsigned char)s[i + k];
            if ((cc & 0xC0) != 0x80) { bad = true; break; }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (bad) { ok = false; o += 0xFFFD; ++i; continue; }
        o += cp;
        i += n;
    }
    if (valid) *valid = ok;
    return o;
}

std::wstring toW(const std::u32string& s) {
    std::wstring w;
    for (char32_t c : s) {
        if (c >= 0x10000) {
            c -= 0x10000;
            w += (wchar_t)(0xD800 + (c >> 10));
            w += (wchar_t)(0xDC00 + (c & 0x3FF));
        } else w += (wchar_t)c;
    }
    return w;
}

std::u32string fromW(const std::wstring& w) {
    std::u32string s;
    for (size_t i = 0; i < w.size(); ++i) {
        char32_t c = (unsigned short)w[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < w.size()) {
            char32_t d = (unsigned short)w[i + 1];
            if (d >= 0xDC00 && d < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
                ++i;
            }
        }
        s += c;
    }
    return s;
}

std::string wToUtf8(const std::wstring& w) { return toUtf8(fromW(w)); }
std::wstring utf8ToW(const std::string& s) { return toW(fromUtf8(s)); }

static const char32_t cp1252hi[32] = {0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
                                      0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
                                      0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                      0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178};

std::u32string fromCodepage(const std::string& s, unsigned cp) {
    std::u32string o;
    o.reserve(s.size());
    for (unsigned char c : s) {
        if (cp == 437) {
            if (c == '\r' || c == '\n' || c == '\t' || c == '\f') o += c;
            else if (c == 0x1A) continue;  // DOS EOF
            else o += cp437_to_uni[c];
        } else {
            if (c >= 0x80 && c < 0xA0) o += cp1252hi[c - 0x80];
            else o += c;
        }
    }
    return o;
}

int uniToCp1252(char32_t c) {
    if (c < 0x80 || (c >= 0xA0 && c < 0x100)) return (int)c;
    for (int i = 0; i < 32; ++i)
        if (cp1252hi[i] == c && c != 0xFFFD) return 0x80 + i;
    return -1;
}

std::wstring lowerW(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

std::wstring extOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return L"";
    return lowerW(path.substr(dot));
}

std::wstring fileNameOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring dirOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : path.substr(0, slash);
}

std::u32string U(const char* a) {
    std::u32string s;
    while (*a) s += (char32_t)(unsigned char)*a++;
    return s;
}

std::u32string itou(long long v) { return U(std::to_string(v).c_str()); }
