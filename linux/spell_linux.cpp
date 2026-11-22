// spell_linux.cpp - spelling with Hunspell, in place of the Windows spell checker (shell/spell.cpp).
// The dictionary is the system's (/usr/share/hunspell) for the user's language, else en_US.
// Words added with "Add" are kept in personal.dic next to the settings.
#include <cstdio>
#include <string>
#include <vector>

#include "winlin.h"
#include "winlin_int.h"
#include "app.h"
#include "util.h"

#ifdef RW_HUNSPELL
#include <hunspell/hunspell.h>
#include <sys/stat.h>

static Hunhandle* gHun = nullptr;
static bool gTried = false, gUtf8 = true;

static std::string personalPath() {
    wchar_t dir[MAX_PATH] = L"";
    SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, dir);
    return rwUnixPath(std::wstring(dir) + L"\\RetroWrite\\personal.dic");
}
// a word in the dictionary's encoding; false when it cannot be written in it
static bool encode(const std::u32string& w, std::string& out) {
    out.clear();
    if (gUtf8) {
        out = toUtf8(w);
        return true;
    }
    for (char32_t c : w) {
        if (c == 0x2019) c = U'\'';
        if (c > 255) return false;
        out += (char)c;
    }
    return true;
}
static std::u32string decode(const char* s) {
    if (gUtf8) return fromUtf8(s);
    std::u32string o;
    for (; *s; ++s) o += (char32_t)(unsigned char)*s;
    return o;
}
static Hunhandle* checker() {
    if (gTried) return gHun;
    gTried = true;
    wchar_t loc[LOCALE_NAME_MAX_LENGTH] = L"en-US";
    GetUserDefaultLocaleName(loc, LOCALE_NAME_MAX_LENGTH);
    std::string lang = rwU8(loc);
    for (char& c : lang)
        if (c == '-') c = '_';
    struct stat st;
    for (const std::string& name : {lang, std::string("en_US"), std::string("en_GB")})
        for (const char* dir : {"/usr/share/hunspell/", "/usr/share/myspell/dicts/", "/usr/share/myspell/"}) {
            std::string aff = dir + name + ".aff", dic = dir + name + ".dic";
            if (stat(aff.c_str(), &st) != 0 || stat(dic.c_str(), &st) != 0) continue;
            gHun = Hunspell_create(aff.c_str(), dic.c_str());
            if (!gHun) continue;
            const char* enc = Hunspell_get_dic_encoding(gHun);
            gUtf8 = enc && (!strcasecmp(enc, "UTF-8") || !strcasecmp(enc, "UTF8"));
            if (FILE* f = fopen(personalPath().c_str(), "r")) {  // the user's own words, one a line (UTF-8)
                char line[512];
                while (fgets(line, sizeof line, f)) {
                    std::string w = line;
                    while (!w.empty() && (w.back() == '\n' || w.back() == '\r' || w.back() == ' ')) w.pop_back();
                    std::string e;
                    if (!w.empty() && encode(fromUtf8(w), e)) Hunspell_add(gHun, e.c_str());
                }
                fclose(f);
            }
            return gHun;
        }
    return nullptr;
}
static bool wordChar(char32_t c) { return c == U'\'' || c == 0x2019 || (c > 127 ? c != 0x2013 && c != 0x2014 && c != 0x2026 && c != 0xA0 && !(c >= 0x2000 && c <= 0x206F) : isalpha((int)c) != 0); }

bool spellAvailable() { return checker() != nullptr; }

std::vector<SpellErr> spellCheck(const std::u32string& text) {
    std::vector<SpellErr> out;
    Hunhandle* h = checker();
    if (!h) return out;
    size_t i = 0, n = text.size();
    while (i < n) {
        while (i < n && (!wordChar(text[i]) || text[i] == U'\'' || text[i] == 0x2019)) ++i;
        size_t a = i;
        while (i < n && wordChar(text[i])) ++i;
        size_t b = i;
        while (b > a && (text[b - 1] == U'\'' || text[b - 1] == 0x2019)) --b;  // a closing quote is not part of the word
        if (b <= a) continue;
        // a word next to a digit ("3rd", "A4") or inside an address is left alone
        if ((a > 0 && (isdigit((int)(text[a - 1] & 127)) && text[a - 1] < 128)) || (b < n && text[b] < 128 && (isdigit((int)text[b]) || text[b] == U'@'))) continue;
        std::string enc;
        if (!encode(text.substr(a, b - a), enc)) continue;
        if (!Hunspell_spell(h, enc.c_str())) out.push_back(SpellErr{(int)a, (int)(b - a)});
    }
    return out;
}
std::vector<std::u32string> spellSuggest(const std::u32string& word) {
    std::vector<std::u32string> out;
    Hunhandle* h = checker();
    std::string enc;
    if (!h || word.empty() || !encode(word, enc)) return out;
    char** list = nullptr;
    int n = Hunspell_suggest(h, &list, enc.c_str());
    for (int i = 0; i < n && i < 40; ++i) out.push_back(decode(list[i]));
    if (list) Hunspell_free_list(h, &list, n);
    return out;
}
void spellIgnore(const std::u32string& word) {
    std::string enc;
    if (Hunhandle* h = checker())
        if (encode(word, enc)) Hunspell_add(h, enc.c_str());
}
void spellAdd(const std::u32string& word) {
    spellIgnore(word);
    if (!checker()) return;
    std::string p = personalPath();
    if (FILE* f = fopen(p.c_str(), "a")) {
        fprintf(f, "%s\n", toUtf8(word).c_str());
        fclose(f);
    }
}
#else  // built without Hunspell: no spelling
bool spellAvailable() { return false; }
std::vector<SpellErr> spellCheck(const std::u32string&) { return {}; }
std::vector<std::u32string> spellSuggest(const std::u32string&) { return {}; }
void spellIgnore(const std::u32string&) {}
void spellAdd(const std::u32string&) {}
#endif
