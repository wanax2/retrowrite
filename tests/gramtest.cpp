#include <cstdio>
#include "grammar.h"
#include "util.h"
int main() {
    std::vector<std::u32string> paras = {
        U("this is a example of of a sentence ,with problems.The report was written by the committee in order to"),
        U("explain the the results. Its a nice day and i could of gone more then once. An unique idea, an hour, a hour."),
        U("Due to the fact that the end result was very unique, we should make a decision at this point in time."),
        U("Dr. Smith arrived at 3.5 p.m. and met Mr. Jones (who was late. He said \"hello."),
        U("The quick brown fox jumps over the lazy dog. Pathology slides were reviewed carefully by the team."),
    };
    for (int lvl = 0; lvl < 3; ++lvl) {
        GrammarOptions o;
        o.strictness = (GramStrict)lvl;
        GrammarStats st;
        auto v = grammarCheck(paras, o, st);
        printf("== level %d: %d issues\n", lvl, (int)v.size());
        if (lvl == 2)
            for (auto& g : v)
                printf("  p%d @%d+%d [%s] %s: %s -> '%s'\n", g.p, g.start, g.len, gramCatName(g.cat), toUtf8(g.rule).c_str(),
                       toUtf8(paras[g.p].substr(g.start, g.len)).c_str(), toUtf8(g.suggestion).c_str());
        if (lvl == 1)
            printf("  paras %d sent %d words %d syl %d passive %d flesch %.1f fk %.1f fog %.1f\n", st.paragraphs, st.sentences,
                   st.words, st.syllables, st.passive, st.fleschEase(), st.fleschKincaid(), st.fog());
    }
    const char* ws[] = {"table", "jumped", "wanted", "media", "nation", "beautiful", "the", "readability", "simple"};
    for (auto w : ws) printf("%s=%d ", w, countSyllables(U(w)));
    printf("\n");
}
