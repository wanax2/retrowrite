// qaia.cpp - Q&A's Intelligent Assistant: plain-English questions about a forms database
#include "qaia.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

namespace qa {

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> v;
    std::string cur;
    for (char c : s) {
        if (c == ' ' || c == '\t') {
            if (!cur.empty()) v.push_back(cur);
            cur.clear();
        } else cur += c;
    }
    if (!cur.empty()) v.push_back(cur);
    return v;
}
bool isNumberTok(const std::string& t) {
    double d;
    return numberOf(t, d);
}
// mm/dd/yy -> yyyymmdd for comparing; 0 if not a date
long dateKey(const std::string& s) {
    int m, d, y;
    if (std::sscanf(s.c_str(), "%d/%d/%d", &m, &d, &y) != 3) return 0;
    if (y < 100) y += y < 50 ? 2000 : 1900;
    if (m < 1 || m > 12 || d < 1 || d > 31) return 0;
    return y * 10000L + m * 100 + d;
}
const std::set<std::string>& stopwords() {
    static const std::set<std::string> s = {
        "show", "me", "list", "find", "get", "give", "display", "print", "tell", "who", "whom", "which", "what", "whose", "where",
        "when", "is", "are", "was", "were", "be", "the", "a", "an", "of", "in", "on", "at", "to", "from", "for", "with", "and",
        "or", "all", "any", "every", "each", "forms", "form", "records", "record", "people", "person", "customers", "customer",
        "clients", "client", "companies", "company", "that", "than", "they", "them", "their", "there", "those", "these", "this",
        "do", "does", "did", "have", "has", "had", "please", "i", "you", "my", "your", "it", "its", "by", "order", "sorted",
        "sort", "ordered", "can", "could", "would", "will", "want", "need", "like", "see", "know", "about", "live", "lives",
        "living", "located", "based", "s", "'s", "we", "our", "us", "also", "only", "just", "then", "as", "into", "up", "out",
        "file", "database", "entries", "entry", "names"};
    return s;
}
struct StateName {
    const char* name;
    const char* ab;
};
const StateName kStates[] = {
    {"alabama", "AL"}, {"alaska", "AK"}, {"arizona", "AZ"}, {"arkansas", "AR"}, {"california", "CA"}, {"colorado", "CO"},
    {"connecticut", "CT"}, {"delaware", "DE"}, {"florida", "FL"}, {"georgia", "GA"}, {"hawaii", "HI"}, {"idaho", "ID"},
    {"illinois", "IL"}, {"indiana", "IN"}, {"iowa", "IA"}, {"kansas", "KS"}, {"kentucky", "KY"}, {"louisiana", "LA"},
    {"maine", "ME"}, {"maryland", "MD"}, {"massachusetts", "MA"}, {"michigan", "MI"}, {"minnesota", "MN"},
    {"mississippi", "MS"}, {"missouri", "MO"}, {"montana", "MT"}, {"nebraska", "NE"}, {"nevada", "NV"},
    {"new hampshire", "NH"}, {"new jersey", "NJ"}, {"new mexico", "NM"}, {"new york", "NY"}, {"north carolina", "NC"},
    {"north dakota", "ND"}, {"ohio", "OH"}, {"oklahoma", "OK"}, {"oregon", "OR"}, {"pennsylvania", "PA"},
    {"rhode island", "RI"}, {"south carolina", "SC"}, {"south dakota", "SD"}, {"tennessee", "TN"}, {"texas", "TX"},
    {"utah", "UT"}, {"vermont", "VT"}, {"virginia", "VA"}, {"washington", "WA"}, {"west virginia", "WV"},
    {"wisconsin", "WI"}, {"wyoming", "WY"}};

}  // namespace

bool numberOf(const std::string& s0, double& out) {
    std::string s;
    for (char c : trim(s0))
        if (c != '$' && c != ',') s += c;
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == 0 && (std::isdigit((unsigned char)s[0]) || s[0] == '-' || s[0] == '.' || s[0] == '+');
}
std::string stateAbbrev(const std::string& n) {
    for (auto& s : kStates)
        if (n == s.name) return s.ab;
    return "";
}

void Assistant::teach(const std::string& word, const std::string& field) {
    std::string w = lower(trim(word));
    if (w.empty()) return;
    if (field.empty()) synonyms.erase(w);
    else synonyms[w] = field;
}
void Assistant::defaultSynonyms(const fc::Db& db) {
    struct S {
        const char* field;
        std::vector<const char*> words;
    };
    static const S defs[] = {
        {"balance", {"owe", "owes", "owed", "owing", "debt", "debts", "outstanding"}},
        {"city", {"cities", "town", "towns"}},
        {"state", {"states"}},
        {"phone", {"telephone", "number", "numbers", "phones"}},
        {"zip", {"zipcode", "zip code", "postal"}},
        {"sales", {"sold", "sell", "revenue"}},
        {"name", {"called", "named"}},
    };
    for (auto& d : defs) {
        int f = db.field(d.field);
        if (f < 0) continue;
        for (const char* w : d.words)
            if (!synonyms.count(w)) synonyms[w] = db.fields[f].name;
    }
}
bool Assistant::save(const std::string& path) const {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    for (auto& kv : synonyms) std::fprintf(f, "%s=%s\r\n", kv.first.c_str(), kv.second.c_str());
    return std::fclose(f) == 0;
}
bool Assistant::load(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[512];
    while (std::fgets(buf, sizeof buf, f)) {
        std::string l = buf;
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
        size_t eq = l.find('=');
        if (eq != std::string::npos) synonyms[lower(trim(l.substr(0, eq)))] = trim(l.substr(eq + 1));
    }
    std::fclose(f);
    return true;
}

Request Assistant::ask(const fc::Db& db, const std::string& q0) const {
    Request R;
    // tokens: punctuation separates words, but numbers keep their . , $ and quotes keep phrases
    std::vector<std::string> raw;
    {
        std::string cur;
        for (size_t i = 0; i < q0.size(); ++i) {
            char c = q0[i];
            if (c == '"') {
                if (!cur.empty()) raw.push_back(cur);
                cur.clear();
                size_t e = q0.find('"', i + 1);
                if (e == std::string::npos) e = q0.size();
                raw.push_back("\"" + q0.substr(i + 1, e - i - 1));
                i = e;
                continue;
            }
            bool keep = std::isalnum((unsigned char)c) || c == '\'' || c == '/' || c == '-' || c == '<' || c == '>' || c == '=' ||
                        ((c == '.' || c == ',' || c == '$') && i + 1 < q0.size() && std::isdigit((unsigned char)q0[i + 1]));
            if (keep) cur += c;
            else {
                if (!cur.empty()) raw.push_back(cur);
                cur.clear();
            }
        }
        if (!cur.empty()) raw.push_back(cur);
    }
    std::vector<std::string> t;
    for (auto& r : raw) {
        std::string l = lower(r);
        if (l.size() > 2 && l.compare(l.size() - 2, 2, "'s") == 0) l.resize(l.size() - 2);
        t.push_back(l);
    }
    int n = (int)t.size();
    std::vector<bool> used(n, false);
    std::vector<int> mention(n, -1);   // field mentioned at this token
    int nf = (int)db.fields.size();

    // which fields hold numbers
    std::vector<bool> numeric(nf, false);
    for (int f = 0; f < nf; ++f) {
        int nums = 0, vals = 0;
        for (auto& rec : db.recs) {
            if (f >= (int)rec.size() || trim(rec[f]).empty()) continue;
            ++vals;
            double d;
            if (numberOf(rec[f], d)) ++nums;
        }
        numeric[f] = vals > 0 && nums * 2 > vals;
    }
    // 1. field names (several words, plurals) and synonyms
    for (int i = 0; i < n; ++i) {
        if (used[i]) continue;
        for (int f = 0; f < nf; ++f) {
            std::vector<std::string> fw = words(lower(db.fields[f].name));
            if (fw.empty() || i + (int)fw.size() > n) continue;
            bool ok = true;
            for (size_t k = 0; k < fw.size() && ok; ++k) {
                const std::string& tok = t[i + k];
                bool last = k + 1 == fw.size();
                ok = tok == fw[k] || (last && (tok == fw[k] + "s" || tok == fw[k] + "es" ||
                                               (fw[k].size() > 1 && fw[k].back() == 'y' && tok == fw[k].substr(0, fw[k].size() - 1) + "ies")));
            }
            if (ok) {
                for (size_t k = 0; k < fw.size(); ++k) used[i + k] = true;
                mention[i] = f;
                break;
            }
        }
        if (!used[i]) {
            auto it = synonyms.find(t[i]);
            if (it != synonyms.end()) {
                int f = db.field(it->second);
                if (f >= 0) {
                    used[i] = true;
                    mention[i] = f;
                }
            }
        }
    }
    std::vector<bool> fieldUsedForCond(nf, false), fieldShown(nf, false);
    auto nearestField = [&](int at, bool wantNumeric, int before, int after) {
        for (int d = 1; d <= std::max(before, after); ++d) {
            if (d <= before && at - d >= 0 && mention[at - d] >= 0 && (!wantNumeric || numeric[mention[at - d]])) return at - d;
            if (d <= after && at + d < n && mention[at + d] >= 0 && (!wantNumeric || numeric[mention[at + d]])) return at + d;
        }
        return -1;
    };
    auto firstNumeric = [&]() {
        for (int f = 0; f < nf; ++f)
            if (numeric[f]) return f;
        return -1;
    };
    // 2. comparisons with numbers
    struct Phrase {
        std::vector<const char*> w;
        const char* op;
    };
    static const Phrase phrases[] = {
        {{"more", "than"}, ">"}, {{"greater", "than"}, ">"}, {{"higher", "than"}, ">"}, {{"bigger", "than"}, ">"},
        {{"larger", "than"}, ">"}, {{"over"}, ">"}, {{"above"}, ">"}, {{"exceeding"}, ">"}, {{">"}, ">"},
        {{"at", "least"}, ">="}, {{">="}, ">="}, {{"less", "than"}, "<"}, {{"fewer", "than"}, "<"}, {{"lower", "than"}, "<"},
        {{"smaller", "than"}, "<"}, {{"under"}, "<"}, {{"below"}, "<"}, {{"<"}, "<"}, {{"at", "most"}, "<="}, {{"<="}, "<="},
        {{"no", "more", "than"}, "<="}, {{"equal", "to"}, "="}, {{"exactly"}, "="}, {{"="}, "="}, {{"between"}, "between"},
        {{"before"}, "<"}, {{"after"}, ">"}, {{"since"}, ">="}};
    for (int i = 0; i < n; ++i) {
        if (used[i]) continue;
        for (const Phrase& p : phrases) {
            int len = (int)p.w.size();
            if (i + len >= n) continue;
            bool ok = true;
            for (int k = 0; k < len && ok; ++k) ok = !used[i + k] && t[i + k] == p.w[k];
            if (!ok) continue;
            int v = i + len;
            while (v < n && (t[v] == "$" || t[v] == "the")) ++v;
            if (v >= n || (!isNumberTok(t[v]) && !dateKey(t[v]))) continue;
            Cond c;
            c.op = p.op;
            c.value = raw[v];
            int last = v;
            if (c.op == "between") {
                if (v + 2 < n && t[v + 1] == "and" && (isNumberTok(t[v + 2]) || dateKey(t[v + 2]))) {
                    c.value2 = raw[v + 2];
                    last = v + 2;
                } else continue;
            }
            int m = nearestField(i, !dateKey(t[v]), 5, 3);
            c.field = m >= 0 ? mention[m] : firstNumeric();
            if (c.field < 0) continue;
            if (m >= 0) {
                used[m] = true;
                mention[m] = -2 - mention[m];
            }
            fieldUsedForCond[c.field] = true;
            for (int k = i; k <= last; ++k) used[k] = true;
            R.conds.push_back(c);
            break;
        }
    }
    // a number right after a field: "zip 02110"
    for (int i = 0; i + 1 < n; ++i)
        if (mention[i] >= 0 && !used[i + 1] && isNumberTok(t[i + 1])) {
            R.conds.push_back({mention[i], "=", raw[i + 1], ""});
            fieldUsedForCond[mention[i]] = true;
            used[i + 1] = true;
            mention[i] = -2 - mention[i];
        }
    // 3. sorting
    for (int i = 0; i < n; ++i) {
        bool byWord = (t[i] == "by" || (t[i] == "of" && i > 1 && t[i - 1] == "order" && t[i - 2] == "in"));
        if (!byWord) continue;
        int m = -1;
        for (int k = i + 1; k < n && k <= i + 2; ++k)
            if (mention[k] >= 0) {
                m = k;
                break;
            }
        if (m < 0) continue;
        R.sortField = mention[m];
        used[i] = true;
        if (i > 0 && (t[i - 1] == "sorted" || t[i - 1] == "sort" || t[i - 1] == "ordered" || t[i - 1] == "order")) used[i - 1] = true;
        mention[m] = -2 - mention[m];   // consumed by the sort (not a column by itself)
    }
    for (int i = 0; i < n; ++i) {
        if (t[i] == "alphabetically" || t[i] == "alphabetical") {
            used[i] = true;
            if (R.sortField < 0) {
                for (int k = 0; k < n; ++k)
                    if (mention[k] >= 0 && !numeric[mention[k]]) {
                        R.sortField = mention[k];
                        break;
                    }
                if (R.sortField < 0) R.sortField = db.field("name") >= 0 ? db.field("name") : 0;
            }
        }
        if (t[i] == "descending" || t[i] == "reverse" || t[i] == "decreasing") {
            R.sortDesc = true;
            used[i] = true;
        }
        if (t[i] == "ascending" || t[i] == "increasing") used[i] = true;
    }
    // 4. counts, totals, averages, highest, lowest
    for (int i = 0; i < n; ++i) {
        if (used[i]) continue;
        int agg = AG_NONE;
        if (t[i] == "how" && i + 1 < n && (t[i + 1] == "many" || t[i + 1] == "much")) {
            agg = t[i + 1] == "many" ? AG_COUNT : AG_SUM;
            used[i + 1] = true;
        } else if (t[i] == "count" || (t[i] == "number" && i + 1 < n && t[i + 1] == "of")) agg = AG_COUNT;
        else if (t[i] == "total" || t[i] == "sum") agg = AG_SUM;
        else if (t[i] == "average" || t[i] == "mean") agg = AG_AVG;
        else if (t[i] == "highest" || t[i] == "largest" || t[i] == "biggest" || t[i] == "most" || t[i] == "maximum" || t[i] == "max" ||
                 t[i] == "top")
            agg = AG_MAX;
        else if (t[i] == "lowest" || t[i] == "smallest" || t[i] == "least" || t[i] == "minimum" || t[i] == "min" || t[i] == "fewest")
            agg = AG_MIN;
        if (agg == AG_NONE) continue;
        used[i] = true;
        R.agg = agg;
        if (agg != AG_COUNT) {
            int m = -1;
            for (int d = 1; d <= 4 && m < 0; ++d) {
                if (i + d < n && mention[i + d] >= 0 && numeric[mention[i + d]]) m = i + d;
                else if (i - d >= 0 && mention[i - d] >= 0 && numeric[mention[i - d]]) m = i - d;
            }
            R.aggField = m >= 0 ? mention[m] : firstNumeric();
            if (m >= 0) mention[m] = -2 - mention[m];
            if (R.aggField < 0) R.agg = AG_COUNT;
        }
    }
    // 5. values in the file: "Ohio", "Boston", "Smith & Daughters"
    std::vector<std::vector<std::string>> vals(nf);
    for (int f = 0; f < nf; ++f) {
        std::set<std::string> s;
        for (auto& rec : db.recs)
            if (f < (int)rec.size() && !trim(rec[f]).empty()) s.insert(lower(trim(rec[f])));
        vals[f].assign(s.begin(), s.end());
    }
    const auto& stop = stopwords();
    for (int len = 4; len >= 1; --len)
        for (int i = 0; i + len <= n; ++i) {
            bool free = true, content = false;
            for (int k = 0; k < len; ++k) {
                if (used[i + k]) free = false;
                if (!stop.count(t[i + k]) && t[i + k].size() > 1) content = true;
            }
            if (!free || !content) continue;
            std::string phrase;
            for (int k = 0; k < len; ++k) phrase += (k ? " " : "") + t[i + k];
            if (!phrase.empty() && phrase[0] == '"') phrase = phrase.substr(1);
            std::string ab = stateAbbrev(phrase);
            std::string want = ab.empty() ? phrase : lower(ab);
            // the fields holding this value; prefer one named just before ("city of Boston")
            std::vector<int> hits;
            for (int f = 0; f < nf; ++f)
                if (std::find(vals[f].begin(), vals[f].end(), want) != vals[f].end()) hits.push_back(f);
            bool contains = false;
            if (hits.empty() && raw[i].size() > 1 && raw[i][0] == '"') {
                // a quoted phrase that is part of a value
                for (int f = 0; f < nf; ++f)
                    for (auto& v : vals[f])
                        if (v.find(want) != std::string::npos) {
                            hits.push_back(f);
                            contains = true;
                            break;
                        }
            }
            if (hits.empty()) continue;
            int f = hits[0];
            int near = nearestField(i, false, 3, 0);
            if (near >= 0) {
                int nfld = mention[near] >= 0 ? mention[near] : -2 - mention[near];
                if (std::find(hits.begin(), hits.end(), nfld) != hits.end()) {
                    f = nfld;
                    if (mention[near] >= 0) mention[near] = -2 - mention[near];
                    used[near] = true;
                }
            }
            // the value as written in the file
            std::string shown = want;
            for (auto& rec : db.recs)
                if (f < (int)rec.size() && lower(trim(rec[f])) == want) {
                    shown = trim(rec[f]);
                    break;
                }
            if (contains) shown = phrase;
            R.conds.push_back({f, contains ? "contains" : "=", shown, ""});
            fieldUsedForCond[f] = true;
            for (int k = 0; k < len; ++k) used[i + k] = true;
        }
    // 6. the columns: fields named and not used up by a condition or the sort
    for (int i = 0; i < n; ++i)
        if (mention[i] >= 0 && !fieldShown[mention[i]]) {
            fieldShown[mention[i]] = true;
            R.show.push_back(mention[i]);
        }
    // "who" questions show the name too
    if (!R.show.empty() || R.agg == AG_MAX || R.agg == AG_MIN)
        for (int i = 0; i < n; ++i)
            if (t[i] == "who" || t[i] == "whose") {
                int nm = db.field("name");
                if (nm < 0) nm = db.field("company");
                if (nm >= 0 && std::find(R.show.begin(), R.show.end(), nm) == R.show.end()) R.show.insert(R.show.begin(), nm);
            }
    // 7. words it doesn't know
    for (int i = 0; i < n; ++i)
        if (!used[i] && mention[i] == -1 && !stop.count(t[i]) && !isNumberTok(t[i]) && t[i].size() > 1 &&
            t[i] != "how" && t[i] != "many" && t[i] != "much")
            R.unknown.push_back(raw[i]);

    // the restatement
    auto fname = [&](int f) { return db.fields[f].name; };
    auto list = [&](const std::vector<int>& v) {
        std::string s;
        for (size_t k = 0; k < v.size(); ++k) s += (k ? (k + 1 == v.size() ? " and " : ", ") : "") + fname(v[k]);
        return s;
    };
    std::string where;
    for (size_t k = 0; k < R.conds.size(); ++k) {
        const Cond& c = R.conds[k];
        std::string w = fname(c.field) + " ";
        if (c.op == "=") w += "is " + c.value;
        else if (c.op == ">") w += "is greater than " + c.value;
        else if (c.op == "<") w += "is less than " + c.value;
        else if (c.op == ">=") w += "is at least " + c.value;
        else if (c.op == "<=") w += "is at most " + c.value;
        else if (c.op == "between") w += "is between " + c.value + " and " + c.value2;
        else if (c.op == "contains") w += "contains \"" + c.value + "\"";
        else w += c.op + " " + c.value;
        where += (k ? " and " : "") + w;
    }
    std::string from = R.conds.empty() ? "from all the forms" : "from the forms on which " + where;
    switch (R.agg) {
        case AG_COUNT: R.restate = "Count the forms" + std::string(R.conds.empty() ? "" : " on which " + where) + "."; break;
        case AG_SUM: R.restate = "Calculate the total " + fname(R.aggField) + " " + from + "."; break;
        case AG_AVG: R.restate = "Calculate the average " + fname(R.aggField) + " " + from + "."; break;
        case AG_MAX:
        case AG_MIN:
            R.restate = "Find the " + std::string(R.agg == AG_MAX ? "highest " : "lowest ") + fname(R.aggField) + " " + from +
                        (R.show.empty() ? "" : " and show " + list(R.show)) + ".";
            break;
        default:
            R.restate = "Create a report showing " + (R.show.empty() ? std::string("all the fields") : "the " + list(R.show)) + " " + from;
            if (R.sortField >= 0) R.restate += ", sorted by " + fname(R.sortField) + (R.sortDesc ? " in descending order" : "");
            R.restate += ".";
    }
    R.ok = !R.conds.empty() || !R.show.empty() || R.agg != AG_NONE || R.sortField >= 0;
    return R;
}

Answer Assistant::run(const fc::Db& db, const Request& r) const {
    Answer a;
    auto cmp = [](const std::string& x0, const std::string& y0) {
        std::string x = trim(x0), y = trim(y0);
        double dx, dy;
        if (numberOf(x, dx) && numberOf(y, dy)) return dx < dy ? -1 : dx > dy ? 1 : 0;
        long kx = dateKey(x), ky = dateKey(y);
        if (kx && ky) return kx < ky ? -1 : kx > ky ? 1 : 0;
        std::string lx = lower(x), ly = lower(y);
        return lx < ly ? -1 : lx > ly ? 1 : 0;
    };
    for (int i = 0; i < (int)db.recs.size(); ++i) {
        bool ok = true;
        for (const Cond& c : r.conds) {
            const std::string& v = c.field < (int)db.recs[i].size() ? db.recs[i][c.field] : "";
            if (trim(v).empty()) {
                ok = false;
                break;
            }
            int k = cmp(v, c.value);
            if (c.op == "=") ok = k == 0;
            else if (c.op == ">") ok = k > 0;
            else if (c.op == "<") ok = k < 0;
            else if (c.op == ">=") ok = k >= 0;
            else if (c.op == "<=") ok = k <= 0;
            else if (c.op == "<>") ok = k != 0;
            else if (c.op == "between") ok = k >= 0 && cmp(v, c.value2) <= 0;
            else if (c.op == "contains") ok = lower(v).find(lower(c.value)) != std::string::npos;
            if (!ok) break;
        }
        if (ok) a.rows.push_back(i);
    }
    int sf = r.sortField;
    bool desc = r.sortDesc;
    if (r.agg == AG_MAX || r.agg == AG_MIN) {
        sf = r.aggField;
        desc = r.agg == AG_MAX;
    }
    if (sf >= 0)
        std::stable_sort(a.rows.begin(), a.rows.end(), [&](int x, int y) {
            int k = cmp(db.recs[x][sf], db.recs[y][sf]);
            return desc ? k > 0 : k < 0;
        });
    char b[96];
    switch (r.agg) {
        case AG_COUNT:
            std::snprintf(b, sizeof b, "There %s %d form%s.", a.rows.size() == 1 ? "is" : "are", (int)a.rows.size(), a.rows.size() == 1 ? "" : "s");
            a.summary = b;
            break;
        case AG_SUM:
        case AG_AVG: {
            double s = 0;
            int nvals = 0;
            for (int i : a.rows) {
                double d;
                if (numberOf(db.recs[i][r.aggField], d)) {
                    s += d;
                    ++nvals;
                }
            }
            if (r.agg == AG_AVG) s = nvals ? s / nvals : 0;
            std::snprintf(b, sizeof b, "%.2f", s);
            std::string num = b;
            size_t dot = num.find('.');
            for (int k = (int)dot - 3; k > (num[0] == '-' ? 1 : 0); k -= 3) num.insert(k, ",");
            a.summary = std::string(r.agg == AG_SUM ? "The total " : "The average ") + db.fields[r.aggField].name + " is " + num + " (" +
                        std::to_string(nvals) + " form" + (nvals == 1 ? "" : "s") + ").";
            break;
        }
        case AG_MAX:
        case AG_MIN:
            if (!a.rows.empty()) {
                // the record(s) with the extreme value
                std::string best = trim(db.recs[a.rows[0]][r.aggField]);
                std::vector<int> keep;
                for (int i : a.rows)
                    if (cmp(db.recs[i][r.aggField], best) == 0) keep.push_back(i);
                a.rows = keep;
                a.summary = std::string(r.agg == AG_MAX ? "The highest " : "The lowest ") + db.fields[r.aggField].name + " is " + best + ".";
            } else a.summary = "No forms match.";
            break;
        default:
            a.summary = std::to_string(a.rows.size()) + " form" + (a.rows.size() == 1 ? "" : "s") + " found.";
    }
    return a;
}

}  // namespace qa
