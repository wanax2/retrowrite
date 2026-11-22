// qaia.h - Q&A's Intelligent Assistant (no UI): questions in plain English about a forms
// database (fc::Db, the PFS-style forms of apps/fc/core) become a request - which fields to show,
// conditions, a sort, a count or total - that is said back in Q&A's words before it runs:
//
//   "Show me the names and cities of the customers in Ohio who owe more than 500, by name"
//   -> Shall I do the following?  Create a report showing the Name and City from the forms on
//      which State is OH and Balance is greater than 500, sorted by Name.
//
// It knows the field names (and their plurals), synonyms the user teaches it ("owe" -> Balance),
// the values in the file (Ohio, Boston, Smith ...), state names, numbers with "more than / less
// than / at least / between ... and", "how many", "total", "average", "highest", "lowest",
// "sorted by / in order of / alphabetically", and says which words it didn't understand.
#pragma once
#include <map>
#include <string>
#include <vector>
#include "fcdb.h"

namespace qa {

struct Cond {
    int field = -1;
    std::string op;            // "=", ">", "<", ">=", "<=", "<>", "between", "contains"
    std::string value, value2;
};

enum Agg { AG_NONE, AG_COUNT, AG_SUM, AG_AVG, AG_MAX, AG_MIN };

struct Request {
    std::vector<int> show;     // fields to show (empty: all of them)
    std::vector<Cond> conds;
    int sortField = -1;
    bool sortDesc = false;
    int agg = AG_NONE, aggField = -1;
    std::vector<std::string> unknown;   // words it didn't understand
    std::string restate;       // "Create a report showing ..."
    bool ok = false;           // something to do
};

struct Answer {
    std::vector<int> rows;     // matching records (sorted)
    std::string summary;       // "There are 3 forms" / "The total Balance is 4,410.75"
};

class Assistant {
public:
    std::map<std::string, std::string> synonyms;   // lower-case word -> field name
    void teach(const std::string& word, const std::string& field);
    void defaultSynonyms(const fc::Db& db);         // a few common ones that fit the file's fields
    Request ask(const fc::Db& db, const std::string& question) const;
    Answer run(const fc::Db& db, const Request& r) const;
    // as a .TXT file of word=Field lines beside the database
    bool save(const std::string& path) const;
    bool load(const std::string& path);
};

bool numberOf(const std::string& s, double& out);   // "$1,250.50" -> 1250.5
std::string stateAbbrev(const std::string& lowerName);   // "ohio" -> "OH", "" if not a state

}  // namespace qa
