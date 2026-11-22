// spell.cpp - Windows 8+ spell checking API (ISpellChecker)
#include <windows.h>
#include <initguid.h>
#include <objbase.h>
#include <spellcheck.h>
#include "app.h"
#include "util.h"

static ISpellChecker* gChecker = nullptr;
static bool gTried = false;

static ISpellChecker* checker() {
    if (gTried) return gChecker;
    gTried = true;
    ISpellCheckerFactory* f = nullptr;
    if (FAILED(CoCreateInstance(CLSID_SpellCheckerFactory, nullptr, CLSCTX_INPROC_SERVER, IID_ISpellCheckerFactory,
                                (void**)&f)) || !f)
        return nullptr;
    wchar_t loc[LOCALE_NAME_MAX_LENGTH] = L"en-US";
    GetUserDefaultLocaleName(loc, LOCALE_NAME_MAX_LENGTH);
    BOOL ok = FALSE;
    if (FAILED(f->IsSupported(loc, &ok)) || !ok) wcscpy(loc, L"en-US");
    f->CreateSpellChecker(loc, &gChecker);
    f->Release();
    return gChecker;
}

bool spellAvailable() { return checker() != nullptr; }

std::vector<SpellErr> spellCheck(const std::u32string& text) {
    std::vector<SpellErr> out;
    ISpellChecker* c = checker();
    if (!c || text.empty()) return out;
    // the API works on UTF-16; map offsets back to UTF-32
    std::wstring w;
    std::vector<int> w2u;  // utf16 index -> utf32 index
    for (size_t i = 0; i < text.size(); ++i) {
        char32_t ch = text[i];
        if (ch == U'\t') ch = U' ';
        std::wstring part = toW(std::u32string(1, ch));
        for (wchar_t wc : part) {
            w += wc;
            w2u.push_back((int)i);
        }
    }
    w2u.push_back((int)text.size());
    IEnumSpellingError* en = nullptr;
    if (FAILED(c->Check(w.c_str(), &en)) || !en) return out;
    ISpellingError* e = nullptr;
    while (en->Next(&e) == S_OK && e) {
        ULONG s = 0, l = 0;
        CORRECTIVE_ACTION act = CORRECTIVE_ACTION_NONE;
        e->get_StartIndex(&s);
        e->get_Length(&l);
        e->get_CorrectiveAction(&act);
        // repeated words ("the the") come back as DELETE; only report real misspellings
        if (act != CORRECTIVE_ACTION_DELETE && s < w2u.size() && s + l < w2u.size()) {
            int a = w2u[s], b = w2u[s + l];
            out.push_back(SpellErr{a, b - a});
        }
        e->Release();
        e = nullptr;
    }
    en->Release();
    return out;
}

std::vector<std::u32string> spellSuggest(const std::u32string& word) {
    std::vector<std::u32string> out;
    ISpellChecker* c = checker();
    if (!c || word.empty()) return out;
    IEnumString* en = nullptr;
    std::wstring w = toW(word);
    HRESULT hr = c->Suggest(w.c_str(), &en);
    if (hr != S_OK || !en) {  // S_FALSE = word is spelled correctly
        if (en) en->Release();
        return out;
    }
    LPOLESTR s = nullptr;
    ULONG got = 0;
    while (en->Next(1, &s, &got) == S_OK && got == 1) {
        out.push_back(fromW(s));
        CoTaskMemFree(s);
        if (out.size() >= 40) break;
    }
    en->Release();
    return out;
}

void spellIgnore(const std::u32string& word) {
    if (ISpellChecker* c = checker()) c->Ignore(toW(word).c_str());
}

void spellAdd(const std::u32string& word) {
    if (ISpellChecker* c = checker()) c->Add(toW(word).c_str());
}
