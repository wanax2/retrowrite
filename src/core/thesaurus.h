// thesaurus.h - WordNet 3.0 based thesaurus (data embedded as a resource)
#pragma once
#include <string>
#include <vector>

struct ThesGroup {
    char pos = 'n';  // n v a r
    std::vector<std::vector<std::u32string>> senses;
    std::vector<std::u32string> antonyms;
};

struct ThesEntry {
    std::u32string head;  // the dictionary form that was found
    std::vector<ThesGroup> groups;
};

bool thesAvailable();
// looks up a word (any case, inflected forms allowed); false if not found
bool thesLookup(const std::u32string& word, ThesEntry& out);
// true if the word is itself a headword (shown with a bullet)
bool thesIsHead(const std::u32string& word);
const char* thesPosName(char pos);  // "noun", "verb", ...

// provided by the host: the raw RWTH blob (main.cpp loads it from a resource)
bool thesLoadBlob(std::string& out);
