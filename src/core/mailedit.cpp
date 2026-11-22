// mailedit.cpp - see mailedit.h.
#include "mailedit.h"
#include <cstdio>

namespace mail {

static std::u32string trim(const std::u32string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == U' ' || s[a] == U'\t')) ++a;
    while (b > a && (s[b - 1] == U' ' || s[b - 1] == U'\t')) --b;
    return s.substr(a, b - a);
}
static std::u32string lower(std::u32string s) {
    for (auto& c : s)
        if (c >= U'A' && c <= U'Z') c += 32;
    return s;
}
static bool startsWith(const std::u32string& s, const std::u32string& p) { return s.compare(0, p.size(), p) == 0; }

int quoteStart(const std::vector<std::u32string>& lines) {
    int n = (int)lines.size();
    for (int i = 0; i < n; ++i) {
        std::u32string t = trim(lines[i]), l = lower(t);
        if (t.empty()) continue;
        if (t[0] == U'>') return i;
        if (l.find(U"original message") != std::u32string::npos && t.find(U"---") != std::u32string::npos) return i;
        if (t.size() >= 10 && t.find_first_not_of(U'_') == std::u32string::npos) return i;
        if (startsWith(l, U"from:")) {
            for (int j = i + 1; j < n && j <= i + 6; ++j) {
                std::u32string lj = lower(trim(lines[j]));
                if (startsWith(lj, U"sent:") || startsWith(lj, U"date:")) return i;
            }
        }
        if (startsWith(l, U"on ") && l.size() > 10 && l.compare(l.size() - 6, 6, U"wrote:") == 0) return i;
    }
    return -1;
}

static void putUtf8(std::string& o, char32_t c) {
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) {
        o += (char)(0xC0 | (c >> 6));
        o += (char)(0x80 | (c & 63));
    } else if (c < 0x10000) {
        o += (char)(0xE0 | (c >> 12));
        o += (char)(0x80 | ((c >> 6) & 63));
        o += (char)(0x80 | (c & 63));
    } else {
        o += (char)(0xF0 | (c >> 18));
        o += (char)(0x80 | ((c >> 12) & 63));
        o += (char)(0x80 | ((c >> 6) & 63));
        o += (char)(0x80 | (c & 63));
    }
}
static void esc(std::string& o, char32_t c) {
    switch (c) {
        case U'<': o += "&lt;"; break;
        case U'>': o += "&gt;"; break;
        case U'&': o += "&amp;"; break;
        case U'"': o += "&quot;"; break;
        case U'\t': o += "&nbsp;&nbsp;&nbsp;&nbsp;"; break;
        default: putUtf8(o, c);
    }
}

// what kind of list item a paragraph is, and where its text starts
enum { L_NONE, L_BULLET, L_NUMBER };
static int listKind(const std::u32string& t, size_t& start) {
    size_t a = 0;
    while (a < t.size() && t[a] == U' ') ++a;
    if (a + 1 < t.size() && (t[a] == U'-' || t[a] == U'*' || t[a] == 0x2022) && t[a + 1] == U' ') {
        start = a + 2;
        return L_BULLET;
    }
    size_t d = a;
    while (d < t.size() && t[d] >= U'0' && t[d] <= U'9') ++d;
    if (d > a && d - a <= 3 && d + 1 < t.size() && (t[d] == U'.' || t[d] == U')') && t[d + 1] == U' ') {
        start = d + 2;
        return L_NUMBER;
    }
    return L_NONE;
}

static bool urlAt(const std::u32string& t, size_t i, size_t& end) {
    auto at = [&](const char32_t* p) { return t.compare(i, std::char_traits<char32_t>::length(p), p) == 0; };
    if (i > 0 && t[i - 1] != U' ' && t[i - 1] != U'(' && t[i - 1] != U'<' && t[i - 1] != U'"') return false;
    if (!(at(U"http://") || at(U"https://") || at(U"www."))) return false;
    end = i;
    while (end < t.size() && t[end] != U' ' && t[end] != U'\t' && t[end] != U'>' && t[end] != U'"' && t[end] != U')') ++end;
    while (end > i && (t[end - 1] == U'.' || t[end - 1] == U',' || t[end - 1] == U';' || t[end - 1] == U':')) --end;
    return end > i + 4;
}

// *bold*, **bold**, _italic_: the marks out of text, the attributes into at (not inside links)
static void markdownMarks(std::u32string& text, std::vector<uint8_t>& at) {
    auto isWordCh = [](char32_t c) { return (c >= U'0' && c <= U'9') || (c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') || c >= 0xC0; };
    std::vector<bool> inUrl(text.size(), false);
    for (size_t i = 0; i < text.size(); ++i) {
        size_t end;
        if (urlAt(text, i, end)) {
            for (size_t k = i; k < end; ++k) inUrl[k] = true;
            i = end;
        }
    }
    for (size_t i = 0; i < text.size(); ++i) {
        char32_t m = text[i];
        if ((m != U'*' && m != U'_') || inUrl[i]) continue;
        size_t ml = (m == U'*' && i + 1 < text.size() && text[i + 1] == U'*') ? 2 : 1;
        // an opening mark: at the start or after a non-word character, before a non-space
        if (i > 0 && isWordCh(text[i - 1])) continue;
        size_t s0 = i + ml;
        if (s0 >= text.size() || text[s0] == U' ' || text[s0] == m) continue;
        // its closing mark in the same paragraph: after a non-space, before a non-word character
        size_t j = s0;
        for (; j < text.size(); ++j) {
            if (text[j] != m || inUrl[j]) continue;
            if (ml == 2 && !(j + 1 < text.size() && text[j + 1] == U'*')) continue;
            if (text[j - 1] == U' ') continue;
            size_t after = j + ml;
            if (after < text.size() && isWordCh(text[after])) continue;
            break;
        }
        if (j >= text.size()) continue;
        uint8_t add = m == U'_' ? A_ITALIC : A_BOLD;
        for (size_t k = s0; k < j; ++k) at[k] |= add;
        text.erase(j, ml);
        at.erase(at.begin() + j, at.begin() + j + ml);
        inUrl.erase(inUrl.begin() + j, inUrl.begin() + j + ml);
        text.erase(i, ml);
        at.erase(at.begin() + i, at.begin() + i + ml);
        inUrl.erase(inUrl.begin() + i, inUrl.begin() + i + ml);
        i = j - ml - 1;  // on after the closing mark
    }
}

std::string toHtml(const std::vector<Para>& paras, bool markdown) {
    std::string o;
    int list = L_NONE;
    auto closeList = [&]() {
        if (list == L_BULLET) o += "</ul>\r\n";
        if (list == L_NUMBER) o += "</ol>\r\n";
        list = L_NONE;
    };
    for (const Para& P : paras) {
        std::u32string text;
        std::vector<uint8_t> at;
        for (const Ch& c : P.t) {
            if (isSpecialChar(c.c)) continue;
            text += (char32_t)c.c;
            at.push_back((uint8_t)(c.a & A_FORMAT));
        }
        if (markdown) markdownMarks(text, at);
        size_t start = 0;
        int k = listKind(text, start);
        if (k != list) {
            closeList();
            if (k == L_BULLET) o += "<ul style=\"margin-top:0;margin-bottom:0\">\r\n";
            if (k == L_NUMBER) o += "<ol style=\"margin-top:0;margin-bottom:0\">\r\n";
            list = k;
        }
        const char* align = P.align == AL_CENTER ? " align=\"center\"" : P.align == AL_RIGHT ? " align=\"right\"" : "";
        o += k ? "<li>" : std::string("<p style=\"margin:0\"") + align + ">";
        if (start >= text.size() && !k) o += "&nbsp;";
        uint8_t cur = 0;
        auto setAttr = [&](uint8_t a) {
            if (a == cur) return;
            // close what is open (innermost first), open the new set
            if (cur & A_UNDER) o += "</u>";
            if (cur & A_ITALIC) o += "</i>";
            if (cur & A_BOLD) o += "</b>";
            if (a & A_BOLD) o += "<b>";
            if (a & A_ITALIC) o += "<i>";
            if (a & A_UNDER) o += "<u>";
            cur = a;
        };
        for (size_t i = start; i < text.size();) {
            size_t end;
            if (urlAt(text, i, end)) {
                setAttr(at[i]);
                std::u32string u = text.substr(i, end - i);
                std::string href;
                if (u.compare(0, 4, U"www.") == 0) href = "http://";
                for (char32_t c : u) esc(href, c);
                o += "<a href=\"" + href + "\">";
                for (char32_t c : u) esc(o, c);
                o += "</a>";
                i = end;
                continue;
            }
            setAttr(at[i]);
            // runs of spaces keep their width
            if (text[i] == U' ' && (i == start || (i + 1 < text.size() && text[i + 1] == U' '))) o += "&nbsp;";
            else esc(o, text[i]);
            ++i;
        }
        setAttr(0);
        o += k ? "</li>\r\n" : "</p>\r\n";
    }
    closeList();
    return o;
}

std::u32string senderOf(const std::vector<std::u32string>& lines, int quote) {
    if (quote < 0) return U"";
    for (int i = quote; i < (int)lines.size() && i < quote + 8; ++i) {
        std::u32string t = trim(lines[i]), l = lower(t);
        if (!t.empty() && t[0] == U'>') {
            t = trim(t.substr(1));
            l = lower(t);
        }
        std::u32string who;
        if (startsWith(l, U"from:")) who = trim(t.substr(5));
        else if (startsWith(l, U"on ") && l.size() > 10 && l.compare(l.size() - 6, 6, U"wrote:") == 0) {
            // "On Mon, Oct 19, 2026 at 9:12 AM Bob Smith <bob@x.org> wrote:": the name before the address
            std::u32string body = trim(t.substr(3, t.size() - 9));
            size_t lt = body.rfind(U'<');
            std::u32string head = lt == std::u32string::npos ? body : trim(body.substr(0, lt));
            // after the last time / date part: the words that start with a capital and aren't AM / PM
            size_t sp = head.size();
            std::u32string name;
            while (sp > 0) {
                size_t a = head.rfind(U' ', sp - 1);
                size_t st = a == std::u32string::npos ? 0 : a + 1;
                std::u32string w = head.substr(st, sp - st);
                if (w.empty() || !(w[0] >= U'A' && w[0] <= U'Z') || w == U"AM" || w == U"PM" || w.back() == U',') break;
                name = name.empty() ? w : w + U" " + name;
                if (a == std::u32string::npos) break;
                sp = a;
            }
            who = name.empty() && lt != std::u32string::npos ? body.substr(lt) : name;
        }
        if (!who.empty()) return who;
    }
    return U"";
}

std::u32string firstName(const std::u32string& who0) {
    std::u32string who = trim(who0);
    size_t lt = who.find(U'<');
    if (lt != std::u32string::npos && lt > 0) who = trim(who.substr(0, lt));
    if (!who.empty() && who.front() == U'"' && who.back() == U'"' && who.size() > 1) who = trim(who.substr(1, who.size() - 2));
    if (!who.empty() && who.front() == U'<') who = who.substr(1, who.find(U'>') == std::u32string::npos ? std::u32string::npos : who.find(U'>') - 1);
    size_t at = who.find(U'@');
    if (at != std::u32string::npos) {  // an address: its first part, "bob.smith" -> Bob
        who = who.substr(0, at);
        size_t d = who.find_first_of(U"._");
        if (d != std::u32string::npos) who = who.substr(0, d);
        if (!who.empty() && who[0] >= U'a' && who[0] <= U'z') who[0] -= 32;
        return who;
    }
    size_t comma = who.find(U',');
    if (comma != std::u32string::npos) {  // "Smith, Bob"
        std::u32string after = trim(who.substr(comma + 1));
        size_t sp = after.find(U' ');
        return sp == std::u32string::npos ? after : after.substr(0, sp);
    }
    size_t sp = who.find(U' ');
    return sp == std::u32string::npos ? who : who.substr(0, sp);
}

std::u32string fillTemplate(const std::u32string& t, const std::map<std::u32string, std::u32string>& fields, int* cursor) {
    std::u32string out;
    if (cursor) *cursor = -1;
    for (size_t i = 0; i < t.size();) {
        if (t[i] == U'{') {
            size_t e = t.find(U'}', i);
            if (e != std::u32string::npos && e - i < 20) {
                std::u32string key = lower(t.substr(i + 1, e - i - 1));
                if (key == U"cursor") {
                    if (cursor) *cursor = (int)out.size();
                    i = e + 1;
                    continue;
                }
                auto it = fields.find(key);
                if (it != fields.end()) {
                    out += it->second;
                    i = e + 1;
                    continue;
                }
            }
        }
        out += t[i++];
    }
    return out;
}

std::string cfHtml(const std::string& fragment) {
    const std::string pre = "<html><body>\r\n<!--StartFragment-->", post = "<!--EndFragment-->\r\n</body></html>";
    char head[200];
    const char* fmt = "Version:0.9\r\nStartHTML:%010d\r\nEndHTML:%010d\r\nStartFragment:%010d\r\nEndFragment:%010d\r\n";
    int headLen = std::snprintf(head, sizeof head, fmt, 0, 0, 0, 0);
    int startHtml = headLen, startFrag = startHtml + (int)pre.size(), endFrag = startFrag + (int)fragment.size(),
        endHtml = endFrag + (int)post.size();
    std::snprintf(head, sizeof head, fmt, startHtml, endHtml, startFrag, endFrag);
    return std::string(head) + pre + fragment + post;
}

}  // namespace mail
