#include "grammar.h"
#include <algorithm>
#include <cwctype>
#include <set>
#include "util.h"

namespace {

struct Tok {
    int start, len;
    bool word;
    std::string lw;  // lower-case UTF-8 of the token
};

bool isLetter(char32_t c) { return c < 0x10000 ? iswalpha((wint_t)c) != 0 : true; }
bool isDigit(char32_t c) { return c >= U'0' && c <= U'9'; }
bool isWordCh(char32_t c) { return isLetter(c) || isDigit(c); }
bool isUpper(char32_t c) { return c < 0x10000 && iswupper((wint_t)c); }
bool isLower(char32_t c) { return c < 0x10000 && iswlower((wint_t)c); }

std::string lowerUtf8(const std::u32string& s) {
    std::u32string l = s;
    for (auto& c : l)
        if (c < 0x10000) c = (char32_t)towlower((wint_t)c);
    for (auto& c : l)
        if (c == 0x2019) c = U'\'';
    return toUtf8(l);
}

std::vector<Tok> tokenize(const std::u32string& t) {
    std::vector<Tok> v;
    int n = (int)t.size();
    for (int i = 0; i < n;) {
        char32_t c = t[i];
        if (c == U' ' || c == U'\t' || c == 0xA0) { ++i; continue; }
        if (isWordCh(c)) {
            int s = i;
            while (i < n) {
                char32_t d = t[i];
                if (isWordCh(d)) { ++i; continue; }
                // apostrophe or hyphen inside a word; decimal point inside a number
                if ((d == U'\'' || d == 0x2019 || d == U'-') && i + 1 < n && isWordCh(t[i + 1]) && i > s) { ++i; continue; }
                if ((d == U'.' || d == U',') && i + 1 < n && isDigit(t[i + 1]) && isDigit(t[i - 1])) { ++i; continue; }
                break;
            }
            v.push_back({s, i - s, true, lowerUtf8(t.substr(s, i - s))});
        } else {
            v.push_back({i, 1, false, lowerUtf8(t.substr(i, 1))});
            ++i;
        }
    }
    return v;
}

const std::set<std::string> kAbbrev = {"mr", "mrs", "ms", "dr", "prof", "st", "jr", "sr", "vs", "etc", "e.g", "i.e",
                                       "no", "fig", "inc", "ltd", "co", "corp", "dept", "approx", "jan", "feb", "mar",
                                       "apr", "jun", "jul", "aug", "sep", "sept", "oct", "nov", "dec", "mt", "ft",
                                       "a.m", "p.m", "u.s", "u.k", "gen", "col", "lt", "sgt", "rev", "vol", "pp", "ca"};

const std::set<std::string> kBe = {"is", "are", "was", "were", "be", "been", "being", "am", "'s", "isn't", "aren't",
                                   "wasn't", "weren't"};
const std::set<std::string> kIrregularPP = {
    "done", "made", "given", "taken", "written", "seen", "known", "shown", "found", "held", "kept", "left", "built",
    "sent", "told", "brought", "thought", "caught", "taught", "bought", "chosen", "driven", "eaten", "fallen",
    "forgotten", "forgiven", "gotten", "hidden", "ridden", "risen", "spoken", "stolen", "sworn", "torn", "worn",
    "woken", "beaten", "bitten", "broken", "frozen", "proven", "shaken", "begun", "sung", "rung", "drunk", "paid",
    "said", "sold", "hit", "put", "set", "cut", "read", "led", "fed", "met", "lost", "won", "spent", "understood",
    "drawn", "grown", "thrown", "blown", "flown", "sewn", "sown", "hung", "struck", "bound", "ground", "seized",
    "felt", "heard", "laid", "meant", "shot", "split", "spread", "withdrawn", "undertaken", "overcome", "forbidden"};
// adjectives ending in -ed that usually aren't passive after "be"
const std::set<std::string> kEdAdj = {"interested", "tired", "excited", "bored", "pleased", "concerned", "worried",
                                      "married", "supposed", "used", "related", "involved", "located", "based",
                                      "qualified", "experienced", "detailed", "advanced", "talented", "dedicated",
                                      "limited", "required", "needed", "scared", "surprised", "satisfied",
                                      "disappointed", "confused", "embarrassed", "amazed", "annoyed", "prepared",
                                      "allowed", "determined", "committed", "engaged", "united", "naked", "crooked",
                                      "beloved", "wicked", "rugged", "ragged", "learned", "aged", "blessed"};

struct Phrase {
    const char* words;  // space separated, lower case
    const char* sugg;   // "" = rephrase, "-" = delete
    GramCat cat;
    const char* rule;
    int level;          // minimum strictness
};

const Phrase kPhrases[] = {
    // commonly confused / ungrammatical
    {"could of", "could have", GC_GRAMMAR, "Could of", 0},
    {"should of", "should have", GC_GRAMMAR, "Should of", 0},
    {"would of", "would have", GC_GRAMMAR, "Would of", 0},
    {"must of", "must have", GC_GRAMMAR, "Must of", 0},
    {"might of", "might have", GC_GRAMMAR, "Might of", 0},
    {"more then", "more than", GC_GRAMMAR, "Than/then", 0},
    {"less then", "less than", GC_GRAMMAR, "Than/then", 0},
    {"better then", "better than", GC_GRAMMAR, "Than/then", 0},
    {"worse then", "worse than", GC_GRAMMAR, "Than/then", 0},
    {"rather then", "rather than", GC_GRAMMAR, "Than/then", 0},
    {"other then", "other than", GC_GRAMMAR, "Than/then", 0},
    {"greater then", "greater than", GC_GRAMMAR, "Than/then", 0},
    {"fewer then", "fewer than", GC_GRAMMAR, "Than/then", 0},
    {"larger then", "larger than", GC_GRAMMAR, "Than/then", 0},
    {"smaller then", "smaller than", GC_GRAMMAR, "Than/then", 0},
    {"higher then", "higher than", GC_GRAMMAR, "Than/then", 0},
    {"lower then", "lower than", GC_GRAMMAR, "Than/then", 0},
    {"its a", "it's a", GC_GRAMMAR, "Its/it's", 0},
    {"its the", "it's the", GC_GRAMMAR, "Its/it's", 0},
    {"its not", "it's not", GC_GRAMMAR, "Its/it's", 0},
    {"its been", "it's been", GC_GRAMMAR, "Its/it's", 0},
    {"its going", "it's going", GC_GRAMMAR, "Its/it's", 0},
    {"its time", "it's time", GC_GRAMMAR, "Its/it's", 0},
    {"it's own", "its own", GC_GRAMMAR, "Its/it's", 0},
    {"your welcome", "you're welcome", GC_GRAMMAR, "Your/you're", 0},
    {"your going", "you're going", GC_GRAMMAR, "Your/you're", 0},
    {"the affect", "the effect", GC_USAGE, "Affect/effect", 0},
    {"an affect", "an effect", GC_USAGE, "Affect/effect", 0},
    {"alot", "a lot", GC_USAGE, "Alot", 0},
    {"irregardless", "regardless", GC_USAGE, "Nonstandard word", 0},
    {"could care less", "couldn't care less", GC_USAGE, "Idiom", 0},
    {"for all intensive purposes", "for all intents and purposes", GC_USAGE, "Idiom", 0},
    {"one in the same", "one and the same", GC_USAGE, "Idiom", 0},
    {"case in point", "", GC_USAGE, "Idiom", 2},
    {"suppose to", "supposed to", GC_GRAMMAR, "Supposed to", 0},
    {"use to", "used to", GC_GRAMMAR, "Used to", 1},
    {"between you and i", "between you and me", GC_GRAMMAR, "Pronoun case", 0},
    {"me and him", "he and I", GC_GRAMMAR, "Pronoun case", 1},
    {"loose weight", "lose weight", GC_USAGE, "Lose/loose", 0},
    {"per say", "per se", GC_USAGE, "Idiom", 0},
    {"would of had", "would have had", GC_GRAMMAR, "Would of", 0},
    // wordy
    {"in order to", "to", GC_USAGE, "Wordy phrase", 1},
    {"due to the fact that", "because", GC_USAGE, "Wordy phrase", 1},
    {"owing to the fact that", "because", GC_USAGE, "Wordy phrase", 1},
    {"in spite of the fact that", "although", GC_USAGE, "Wordy phrase", 1},
    {"despite the fact that", "although", GC_USAGE, "Wordy phrase", 1},
    {"at this point in time", "now", GC_USAGE, "Wordy phrase", 1},
    {"at the present time", "now", GC_USAGE, "Wordy phrase", 1},
    {"at this time", "now", GC_USAGE, "Wordy phrase", 2},
    {"in the event that", "if", GC_USAGE, "Wordy phrase", 1},
    {"in the near future", "soon", GC_USAGE, "Wordy phrase", 1},
    {"a large number of", "many", GC_USAGE, "Wordy phrase", 1},
    {"a great deal of", "much", GC_USAGE, "Wordy phrase", 2},
    {"the majority of", "most", GC_USAGE, "Wordy phrase", 1},
    {"for the purpose of", "for", GC_USAGE, "Wordy phrase", 1},
    {"with regard to", "about", GC_USAGE, "Wordy phrase", 1},
    {"with respect to", "about", GC_USAGE, "Wordy phrase", 2},
    {"in regard to", "about", GC_USAGE, "Wordy phrase", 1},
    {"in close proximity to", "near", GC_USAGE, "Wordy phrase", 1},
    {"in close proximity", "near", GC_USAGE, "Wordy phrase", 1},
    {"prior to", "before", GC_USAGE, "Wordy phrase", 1},
    {"subsequent to", "after", GC_USAGE, "Wordy phrase", 1},
    {"has the ability to", "can", GC_USAGE, "Wordy phrase", 1},
    {"is able to", "can", GC_USAGE, "Wordy phrase", 2},
    {"are able to", "can", GC_USAGE, "Wordy phrase", 2},
    {"it is important to note that", "-", GC_USAGE, "Wordy phrase", 1},
    {"it should be noted that", "-", GC_USAGE, "Wordy phrase", 1},
    {"the reason why is because", "because", GC_USAGE, "Wordy phrase", 1},
    {"the reason is because", "because", GC_USAGE, "Wordy phrase", 1},
    {"whether or not", "whether", GC_USAGE, "Wordy phrase", 2},
    {"in terms of", "", GC_USAGE, "Wordy phrase", 2},
    {"on a daily basis", "daily", GC_USAGE, "Wordy phrase", 1},
    {"on a regular basis", "regularly", GC_USAGE, "Wordy phrase", 1},
    {"at all times", "always", GC_USAGE, "Wordy phrase", 2},
    {"in the process of", "-", GC_USAGE, "Wordy phrase", 1},
    {"until such time as", "until", GC_USAGE, "Wordy phrase", 1},
    {"in light of the fact that", "because", GC_USAGE, "Wordy phrase", 1},
    {"make a decision", "decide", GC_USAGE, "Wordy phrase", 2},
    {"come to a conclusion", "conclude", GC_USAGE, "Wordy phrase", 2},
    {"take into consideration", "consider", GC_USAGE, "Wordy phrase", 2},
    // redundant
    {"each and every", "each", GC_USAGE, "Redundancy", 1},
    {"first and foremost", "first", GC_USAGE, "Redundancy", 1},
    {"basic fundamentals", "fundamentals", GC_USAGE, "Redundancy", 1},
    {"end result", "result", GC_USAGE, "Redundancy", 1},
    {"final outcome", "outcome", GC_USAGE, "Redundancy", 1},
    {"past history", "history", GC_USAGE, "Redundancy", 1},
    {"free gift", "gift", GC_USAGE, "Redundancy", 1},
    {"advance planning", "planning", GC_USAGE, "Redundancy", 1},
    {"future plans", "plans", GC_USAGE, "Redundancy", 1},
    {"completely eliminate", "eliminate", GC_USAGE, "Redundancy", 1},
    {"completely finished", "finished", GC_USAGE, "Redundancy", 1},
    {"very unique", "unique", GC_USAGE, "Redundancy", 1},
    {"absolutely essential", "essential", GC_USAGE, "Redundancy", 1},
    {"close proximity", "proximity", GC_USAGE, "Redundancy", 1},
    {"repeat again", "repeat", GC_USAGE, "Redundancy", 1},
    {"return back", "return", GC_USAGE, "Redundancy", 1},
    {"revert back", "revert", GC_USAGE, "Redundancy", 1},
    {"refer back", "refer", GC_USAGE, "Redundancy", 1},
    {"join together", "join", GC_USAGE, "Redundancy", 1},
    {"merge together", "merge", GC_USAGE, "Redundancy", 1},
    {"collaborate together", "collaborate", GC_USAGE, "Redundancy", 1},
    {"true facts", "facts", GC_USAGE, "Redundancy", 1},
    {"unexpected surprise", "surprise", GC_USAGE, "Redundancy", 1},
    {"added bonus", "bonus", GC_USAGE, "Redundancy", 1},
    {"various different", "various", GC_USAGE, "Redundancy", 1},
    {"null and void", "void", GC_USAGE, "Redundancy", 2},
    {"atm machine", "ATM", GC_USAGE, "Redundancy", 1},
    {"pin number", "PIN", GC_USAGE, "Redundancy", 1},
    // inflated words (strict)
    {"utilize", "use", GC_USAGE, "Inflated word", 2},
    {"utilizes", "uses", GC_USAGE, "Inflated word", 2},
    {"utilized", "used", GC_USAGE, "Inflated word", 2},
    {"utilization", "use", GC_USAGE, "Inflated word", 2},
    {"commence", "begin", GC_USAGE, "Inflated word", 2},
    {"commenced", "began", GC_USAGE, "Inflated word", 2},
    {"facilitate", "help", GC_USAGE, "Inflated word", 2},
    {"endeavor", "try", GC_USAGE, "Inflated word", 2},
    {"ascertain", "find out", GC_USAGE, "Inflated word", 2},
    {"terminate", "end", GC_USAGE, "Inflated word", 2},
    {"approximately", "about", GC_USAGE, "Inflated word", 2},
    {"numerous", "many", GC_USAGE, "Inflated word", 2},
    {"in excess of", "more than", GC_USAGE, "Inflated word", 2},
    {"leverage", "use", GC_USAGE, "Jargon", 2},
    {"synergy", "", GC_USAGE, "Jargon", 2},
    // cliches
    {"at the end of the day", "", GC_STYLE, "Cliche", 1},
    {"think outside the box", "", GC_STYLE, "Cliche", 1},
    {"low hanging fruit", "", GC_STYLE, "Cliche", 1},
    {"low-hanging fruit", "", GC_STYLE, "Cliche", 1},
    {"touch base", "", GC_STYLE, "Cliche", 1},
    {"in a nutshell", "", GC_STYLE, "Cliche", 1},
    {"few and far between", "", GC_STYLE, "Cliche", 1},
    {"last but not least", "", GC_STYLE, "Cliche", 1},
    {"tip of the iceberg", "", GC_STYLE, "Cliche", 1},
    {"par for the course", "", GC_STYLE, "Cliche", 1},
    {"avoid like the plague", "", GC_STYLE, "Cliche", 1},
    {"needless to say", "-", GC_STYLE, "Cliche", 1},
    {"at the end of the day", "", GC_STYLE, "Cliche", 1},
    {"paradigm shift", "", GC_STYLE, "Cliche", 1},
    {"moving forward", "", GC_STYLE, "Cliche", 2},
    {"going forward", "", GC_STYLE, "Cliche", 2},
    {"circle back", "", GC_STYLE, "Cliche", 1},
    {"it goes without saying", "-", GC_STYLE, "Cliche", 1},
    {"easier said than done", "", GC_STYLE, "Cliche", 1},
    {"all walks of life", "", GC_STYLE, "Cliche", 1},
    {"in this day and age", "today", GC_STYLE, "Cliche", 1},
    // vague intensifiers (strict)
    {"very", "", GC_STYLE, "Vague adverb", 2},
    {"really", "", GC_STYLE, "Vague adverb", 2},
    {"quite", "", GC_STYLE, "Vague adverb", 2},
    {"extremely", "", GC_STYLE, "Vague adverb", 2},
    {"basically", "-", GC_STYLE, "Vague adverb", 2},
    {"actually", "-", GC_STYLE, "Vague adverb", 2},
    {"literally", "", GC_STYLE, "Vague adverb", 2},
    {"kind of", "", GC_STYLE, "Vague adverb", 2},
    {"sort of", "", GC_STYLE, "Vague adverb", 2},
};

struct PhraseC {
    std::vector<std::string> w;
    const Phrase* p;
};
const std::vector<PhraseC>& phrases() {
    static std::vector<PhraseC> v;
    if (v.empty()) {
        for (const Phrase& p : kPhrases) {
            PhraseC c;
            c.p = &p;
            std::string s = p.words, cur;
            for (char ch : s) {
                if (ch == ' ') {
                    if (!cur.empty()) c.w.push_back(cur);
                    cur.clear();
                } else cur += ch;
            }
            if (!cur.empty()) c.w.push_back(cur);
            v.push_back(c);
        }
    }
    return v;
}


bool startsVowelSound(const std::string& w) {
    if (w.empty()) return false;
    static const char* anWords[] = {"hour", "honest", "honor", "honour", "heir", "herb", "homage", nullptr};
    static const char* aWords[] = {"one", "once", "uni", "use", "usu", "uti", "eu", "ewe", "uk", "ur", "uga", "ubi",
                                   "uro", "ufo", "uran", "util", nullptr};
    for (int i = 0; anWords[i]; ++i)
        if (w.rfind(anWords[i], 0) == 0) return true;
    for (int i = 0; aWords[i]; ++i)
        if (w.rfind(aWords[i], 0) == 0) return false;
    char c = w[0];
    if (c >= '0' && c <= '9') return c == '8' || w.rfind("11", 0) == 0 || w.rfind("18", 0) == 0;
    return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u';
}

bool allUpperWord(const std::u32string& w) {
    int letters = 0;
    for (char32_t c : w) {
        if (isLetter(c)) {
            ++letters;
            if (!isUpper(c)) return false;
        }
    }
    return letters >= 2;
}

bool isPastParticiple(const std::string& w) {
    if (kEdAdj.count(w)) return false;
    if (kIrregularPP.count(w)) return true;
    return w.size() > 4 && w.compare(w.size() - 2, 2, "ed") == 0;
}

}  // namespace

const char* gramCatName(GramCat c) {
    switch (c) {
        case GC_GRAMMAR: return "Grammar";
        case GC_PUNCT: return "Punctuation";
        case GC_USAGE: return "Usage";
        default: return "Style";
    }
}

int countSyllables(const std::u32string& word) {
    std::string w;
    for (char32_t c : word) {
        if (c < 0x80 && isalpha((int)c)) w += (char)tolower((int)c);
    }
    if (w.empty()) return 0;
    if (w.size() <= 3) return 1;
    auto vowel = [](char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y'; };
    int n = 0;
    bool prev = false;
    for (size_t i = 0; i < w.size(); ++i) {
        bool v = vowel(w[i]);
        if (v && !prev) ++n;
        prev = v;
    }
    // silent final e (but not "-le" after a consonant: "table")
    if (w.back() == 'e' && !(w.size() > 2 && w[w.size() - 2] == 'l' && !vowel(w[w.size() - 3]))) --n;
    // -ed endings are usually silent unless after t/d: "jumped" (1) vs "wanted" (2)
    if (w.size() > 3 && w.compare(w.size() - 2, 2, "ed") == 0) {
        char c = w[w.size() - 3];
        if (c != 't' && c != 'd') --n;
    }
    // vowel pairs that split: "ia", "io" in "-tion" no; "ia" in "media" yes
    for (size_t i = 0; i + 1 < w.size(); ++i)
        if ((w[i] == 'i' && (w[i + 1] == 'a' || w[i + 1] == 'o') && !(i > 0 && (w[i - 1] == 't' || w[i - 1] == 's' || w[i - 1] == 'c'))))
            ++n;
    return std::max(1, n);
}

double GrammarStats::fleschEase() const {
    if (!words || !sentences) return 0;
    return 206.835 - 1.015 * wordsPerSentence() - 84.6 * syllablesPerWord();
}
double GrammarStats::fleschKincaid() const {
    if (!words || !sentences) return 0;
    return 0.39 * wordsPerSentence() + 11.8 * syllablesPerWord() - 15.59;
}
double GrammarStats::fog() const {
    if (!words || !sentences) return 0;
    return 0.4 * (wordsPerSentence() + 100.0 * complexWords / words);
}

std::vector<GrammarIssue> grammarCheck(const std::vector<std::u32string>& paras, const GrammarOptions& opt,
                                       GrammarStats& st) {
    std::vector<GrammarIssue> out;
    st = GrammarStats{};
    const int level = opt.strictness;
    auto ignored = [&](const char* rule) {
        std::u32string r = U(rule);
        for (auto& x : opt.ignoredRules)
            if (x == r) return true;
        return false;
    };
    auto add = [&](int p, int s, int l, GramCat c, const char* rule, std::u32string msg, std::u32string sugg) {
        if (ignored(rule)) return;
        GrammarIssue g;
        g.p = p;
        g.start = s;
        g.len = l;
        g.cat = c;
        g.rule = U(rule);
        g.message = std::move(msg);
        g.suggestion = std::move(sugg);
        out.push_back(std::move(g));
    };

    for (int p = 0; p < (int)paras.size(); ++p) {
        const std::u32string& t = paras[p];
        if (t.empty()) continue;
        std::vector<Tok> tk = tokenize(t);
        bool anyWord = false;
        for (auto& x : tk) anyWord = anyWord || x.word;
        if (!anyWord) continue;
        ++st.paragraphs;
        size_t firstIssue = out.size();

        // ---------------- punctuation on raw text
        int n = (int)t.size();
        int lead = 0;
        while (lead < n && (t[lead] == U' ' || t[lead] == U'\t')) ++lead;
        for (int i = lead; i + 1 < n; ++i) {
            if (t[i] == U' ' && t[i + 1] == U' ') {
                int j = i;
                while (j < n && t[j] == U' ') ++j;
                // two spaces after a full stop was the typewriter rule - only flag in strict mode
                bool afterStop = i > 0 && (t[i - 1] == U'.' || t[i - 1] == U'?' || t[i - 1] == U'!' || t[i - 1] == U':');
                if (j < n && (!afterStop || level >= GS_STRICT))
                    add(p, i, j - i, GC_PUNCT, "Extra spaces", U("Use a single space here."), U(" "));
                i = j - 1;
            }
        }
        for (int i = lead + 1; i < n; ++i) {
            char32_t c = t[i];
            if ((c == U',' || c == U';' || c == U'.' || c == U'!' || c == U'?' || c == U':') && t[i - 1] == U' ') {
                int j = i - 1;
                while (j > lead && t[j - 1] == U' ') --j;
                if (j > lead && !(c == U'.' && i + 1 < n && t[i + 1] == U'.'))
                    add(p, j, i - j + 1, GC_PUNCT, "Space before punctuation", U("Remove the space before '") +
                        std::u32string(1, c) + U("'."), std::u32string(1, c));
            }
            if ((c == U',' || c == U';') && i + 1 < n && isLetter(t[i + 1]) && i > 0 && isLetter(t[i - 1]))
                add(p, i, 2, GC_PUNCT, "Missing space", U("Add a space after '") + std::u32string(1, c) + U("'."),
                    std::u32string(1, c) + U(" ") + std::u32string(1, t[i + 1]));
            if ((c == U'.' || c == U'!' || c == U'?') && i + 1 < n && isUpper(t[i + 1]) && i > 0 && isLower(t[i - 1]) &&
                !(i + 2 < n && t[i + 2] == U'.'))
                add(p, i, 2, GC_PUNCT, "Missing space", U("Add a space after the end of the sentence."),
                    std::u32string(1, c) + U(" ") + std::u32string(1, t[i + 1]));
        }
        int paren = 0, dq = 0;
        int firstOpen = -1;
        for (int i = 0; i < n; ++i) {
            if (t[i] == U'(') { if (paren == 0) firstOpen = i; ++paren; }
            else if (t[i] == U')') --paren;
            else if (t[i] == U'"') ++dq;
        }
        if (paren > 0) add(p, firstOpen, 1, GC_PUNCT, "Unbalanced parentheses", U("This '(' is never closed."), U(""));
        if (paren < 0) {
            for (int i = 0; i < n; ++i)
                if (t[i] == U')') { add(p, i, 1, GC_PUNCT, "Unbalanced parentheses", U("This ')' has no matching '('."), U("")); break; }
        }
        if (dq % 2) {
            for (int i = n - 1; i >= 0; --i)
                if (t[i] == U'"') { add(p, i, 1, GC_PUNCT, "Unbalanced quotes", U("Quotation marks don't pair up in this paragraph."), U("")); break; }
        }

        // ---------------- sentences
        std::vector<std::pair<int, int>> sents;  // token ranges [a,b)
        int sa = 0;
        for (int i = 0; i < (int)tk.size(); ++i) {
            if (tk[i].word) continue;
            const std::string& c = tk[i].lw;
            if (c != "." && c != "!" && c != "?") continue;
            if (c == "." && i > 0 && tk[i - 1].word) {
                const std::string& prevw = tk[i - 1].lw;
                if (kAbbrev.count(prevw)) continue;
                // dotted abbreviations: "p.m.", "U.S.", "e.g."
                if (tk[i - 1].len == 1 && ((i >= 2 && tk[i - 2].lw == ".") ||
                                           (i + 2 < (int)tk.size() && tk[i + 1].word && tk[i + 1].len == 1 &&
                                            tk[i + 2].lw == ".")))
                    continue;
                if (prevw.size() == 1 && tk[i - 1].len == 1 && isUpper(t[tk[i - 1].start])) continue;  // initials
            }
            // swallow closing quotes/brackets and repeated marks
            int j = i + 1;
            while (j < (int)tk.size() && !tk[j].word &&
                   (tk[j].lw == "\"" || tk[j].lw == ")" || tk[j].lw == "'" || tk[j].lw == "." || tk[j].lw == "!" ||
                    tk[j].lw == "?"))
                ++j;
            sents.push_back({sa, j});
            sa = j;
            i = j - 1;
        }
        if (sa < (int)tk.size()) sents.push_back({sa, (int)tk.size()});

        for (auto& sr : sents) {
            std::vector<int> wi;  // indices of word tokens
            for (int i = sr.first; i < sr.second; ++i)
                if (tk[i].word) wi.push_back(i);
            if (wi.empty()) continue;
            ++st.sentences;
            int nw = (int)wi.size();
            st.words += nw;
            st.longest = std::max(st.longest, nw);
            for (int k : wi) {
                std::u32string w = t.substr(tk[k].start, tk[k].len);
                int sy = countSyllables(w);
                st.syllables += sy;
                if (sy >= 3 && !isUpper(w[0])) ++st.complexWords;
                for (char32_t c : w)
                    if (isLetter(c)) ++st.letters;
            }
            const Tok& first = tk[wi[0]];
            // capital letter at the start of a sentence
            {
                char32_t c0 = t[first.start];
                bool mixed = false;
                for (int q = 1; q < first.len; ++q)
                    if (isUpper(t[first.start + q])) mixed = true;
                if (isLower(c0) && !mixed && first.lw != "e.g" && first.lw != "i.e" && first.lw != "etc") {
                    std::u32string w = t.substr(first.start, first.len);
                    w[0] = (char32_t)towupper((wint_t)w[0]);
                    add(p, first.start, first.len, GC_PUNCT, "Capitalization",
                        U("A sentence should begin with a capital letter."), w);
                }
            }
            // sentence opener style
            if (level >= GS_STRICT && (first.lw == "and" || first.lw == "but" || first.lw == "so" || first.lw == "or"))
                add(p, first.start, first.len, GC_STYLE, "Informal opening",
                    U("Starting a sentence with '") + t.substr(first.start, first.len) + U("' is informal."), U(""));
            // long sentence
            if (level >= GS_STANDARD && nw > opt.longSentence) {
                ++st.longSentences;
                add(p, first.start, first.len, GC_STYLE, "Long sentence",
                    U("This sentence has ") + itou(nw) + U(" words. Consider breaking it up."), U(""));
            }
            // passive voice: form of "be" (+ optional adverb) + past participle
            bool passive = false;
            for (int k = 0; k + 1 < nw; ++k) {
                if (!kBe.count(tk[wi[k]].lw)) continue;
                int m = k + 1;
                const std::string& nx = tk[wi[m]].lw;
                if (nx.size() > 3 && nx.compare(nx.size() - 2, 2, "ly") == 0 && m + 1 < nw) ++m;
                if (wi[m] - wi[k] > (m - k)) continue;  // punctuation between
                if (isPastParticiple(tk[wi[m]].lw)) {
                    passive = true;
                    if (level >= GS_STANDARD) {
                        int s = tk[wi[k]].start, e = tk[wi[m]].start + tk[wi[m]].len;
                        add(p, s, e - s, GC_STYLE, "Passive voice",
                            U("Passive voice: '") + t.substr(s, e - s) + U("'. Active voice is usually clearer."), U(""));
                    }
                    break;
                }
            }
            if (passive) ++st.passive;

            for (int k = 0; k < nw; ++k) {
                const Tok& a = tk[wi[k]];
                // repeated word
                if (k + 1 < nw && wi[k + 1] == wi[k] + 1) {
                    const Tok& b = tk[wi[k + 1]];
                    if (a.lw == b.lw && a.lw != "had" && a.lw != "that" && !isDigit(t[a.start])) {
                        int s = a.start, e = b.start + b.len;
                        add(p, s, e - s, GC_GRAMMAR, "Repeated word", U("The word '") + t.substr(b.start, b.len) +
                            U("' is repeated."), t.substr(a.start, a.len));
                    }
                }
                // a / an
                if ((a.lw == "a" || a.lw == "an") && k + 1 < nw && wi[k + 1] == wi[k] + 1) {
                    const Tok& b = tk[wi[k + 1]];
                    std::u32string bw = t.substr(b.start, b.len);
                    if (!allUpperWord(bw) && isLetter(bw[0])) {
                        bool vowel = startsVowelSound(b.lw);
                        bool isA = a.lw == "a";
                        if (isA == vowel) {
                            std::u32string fix = isA ? U("an") : U("a");
                            if (isUpper(t[a.start])) fix[0] = (char32_t)towupper((wint_t)fix[0]);
                            add(p, a.start, a.len, GC_GRAMMAR, "A/an",
                                U("Use '") + fix + U("' before '") + bw + U("'."), fix);
                        }
                    }
                }
                // lone lower-case "i"
                if (a.lw == "i" && t[a.start] == U'i')
                    add(p, a.start, 1, GC_PUNCT, "Capitalization", U("The pronoun 'I' is always capitalized."), U("I"));
                // phrase lists
                for (const PhraseC& ph : phrases()) {
                    if (ph.p->level > level) continue;
                    int m = (int)ph.w.size();
                    if (k + m > nw) continue;
                    bool ok = true;
                    for (int q = 0; q < m && ok; ++q) {
                        if (tk[wi[k + q]].lw != ph.w[q]) ok = false;
                        if (q && wi[k + q] != wi[k + q - 1] + 1) ok = false;  // no punctuation inside
                    }
                    if (!ok) continue;
                    int s = a.start, e = tk[wi[k + m - 1]].start + tk[wi[k + m - 1]].len;
                    std::u32string found = t.substr(s, e - s);
                    std::u32string sugg = U(ph.p->sugg), msg;
                    if (sugg == U("-")) {
                        msg = U("'") + found + U("' adds nothing; consider deleting it.");
                        sugg = U("\x7f");
                    } else if (sugg.empty()) {
                        msg = U("'") + found + U("': ") +
                              U(ph.p->cat == GC_STYLE ? "consider a fresher or more precise wording."
                                                      : "consider rephrasing.");
                    } else {
                        msg = U("'") + found + U("' -> '") + sugg + U("'");
                        if (isUpper(t[s]) && !isUpper(sugg[0])) sugg[0] = (char32_t)towupper((wint_t)sugg[0]);
                    }
                    add(p, s, e - s, ph.p->cat, ph.p->rule, msg, sugg);
                }
            }
        }
        // keep issues in text order; drop a phrase match that sits inside a longer one
        std::stable_sort(out.begin() + firstIssue, out.end(), [](const GrammarIssue& x, const GrammarIssue& y) {
            return x.start < y.start || (x.start == y.start && x.len > y.len);
        });
        auto sentenceLevel = [](const GrammarIssue& x) {
            return x.rule == U("Long sentence") || x.rule == U("Passive voice") || x.rule == U("Informal opening") ||
                   x.rule == U("Capitalization");
        };
        std::vector<GrammarIssue> keep;
        for (size_t i = firstIssue; i < out.size(); ++i) {
            bool drop = false;
            for (const GrammarIssue& k : keep) {
                if (sentenceLevel(k) || sentenceLevel(out[i])) continue;
                if (out[i].start >= k.start && out[i].start + out[i].len <= k.start + k.len) drop = true;
            }
            if (!drop) keep.push_back(out[i]);
        }
        out.resize(firstIssue);
        out.insert(out.end(), keep.begin(), keep.end());
    }
    for (auto& g : out) st.issues[g.cat]++;
    return out;
}
