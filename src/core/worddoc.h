// worddoc.h - reading Word 97-2003 binary documents (.doc); see worddoc.cpp. Saving a .doc writes
// RTF (as WordPad did): every Word since 6.0 opens it as a document.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct WordChar {
    char32_t c;
    uint8_t attr;   // A_BOLD | A_UNDER | A_ITALIC (doc.h values)
};
struct WordPara {
    std::vector<WordChar> text;
    uint8_t align = 0;        // AL_LEFT, AL_CENTER, AL_RIGHT, AL_JUSTIFY
    bool pageBefore = false;
};

bool isWordDoc(const std::string& raw);   // an OLE2 compound file (Word, Excel ... all start alike)
bool loadWordDoc(const std::string& raw, std::vector<WordPara>& out, std::string& err);
