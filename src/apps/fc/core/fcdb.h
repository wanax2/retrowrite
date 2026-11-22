// fcdb.h - First Choice's forms database (no UI): a database is a FORM - a screen of text where
// every "Label:" starts a field whose value area runs to the next label - and the records
// typed into it. Searches are typed into the same form, PFS style:
//   Smith        the whole field is Smith (any case)      ..ton..   contains "ton"
//   Sm..         starts with Sm       ..th   ends with th   /Smith   not Smith
//   >100  <100  >=  <=                  100->200  a range (numbers, dates or text)
// Saved as a text file (.FOL).
#pragma once
#include <string>
#include <vector>

namespace fc {

struct Field {
    std::string name;
    int line = 0, col = 0;   // where the value starts on the form
    int width = 10;
};

class Db {
public:
    std::vector<std::string> form;               // the form's lines (labels and other text)
    std::vector<Field> fields;
    std::vector<std::vector<std::string>> recs;  // one value per field
    std::string path;
    bool dirty = false;

    bool setForm(const std::vector<std::string>& lines, std::string& err);  // keeps the values of fields kept by name
    int field(const std::string& name) const;    // case-insensitive; -1
    // the records matching the criteria (one per field, "" = any)
    std::vector<int> search(const std::vector<std::string>& crit) const;
    static bool matches(const std::string& value, const std::string& crit);
    void sort(int field, bool descending);
    bool save(std::string& err);
    bool load(const std::string& p, std::string& err);
    void sample();                                // an address book
    std::string csv() const;
};

std::vector<Field> parseForm(const std::vector<std::string>& lines);

}  // namespace fc
