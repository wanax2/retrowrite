// grammar.h - rule-based grammar, usage and style checker with readability statistics
// (an original checker in the spirit of the 1980s DOS grammar checkers)
#pragma once
#include <string>
#include <vector>

enum GramCat { GC_GRAMMAR = 0, GC_PUNCT, GC_USAGE, GC_STYLE };

struct GrammarIssue {
    int p = 0, start = 0, len = 0;   // paragraph, offset, length (UTF-32 units)
    GramCat cat = GC_STYLE;
    std::u32string rule;             // short rule name, e.g. "Wordy phrase"
    std::u32string message;          // explanation
    std::u32string suggestion;       // replacement text ("" = none; "\x7f" = delete)
};

struct GrammarStats {
    int paragraphs = 0, sentences = 0, words = 0, syllables = 0, letters = 0;
    int complexWords = 0;            // 3+ syllables
    int passive = 0, longSentences = 0, longest = 0;
    int issues[4] = {0, 0, 0, 0};    // by category
    double wordsPerSentence() const { return sentences ? (double)words / sentences : 0; }
    double syllablesPerWord() const { return words ? (double)syllables / words : 0; }
    double lettersPerWord() const { return words ? (double)letters / words : 0; }
    double fleschEase() const;       // 0-100, higher = easier
    double fleschKincaid() const;    // US grade level
    double fog() const;              // Gunning fog index
};

enum GramStrict { GS_CASUAL = 0, GS_STANDARD = 1, GS_STRICT = 2 };

struct GrammarOptions {
    GramStrict strictness = GS_STANDARD;
    int longSentence = 30;           // words
    std::vector<std::u32string> ignoredRules;
};

std::vector<GrammarIssue> grammarCheck(const std::vector<std::u32string>& paras, const GrammarOptions& opt,
                                       GrammarStats& stats);
const char* gramCatName(GramCat c);
int countSyllables(const std::u32string& word);
