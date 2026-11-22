// merge.h - mail merge: data sources (CSV/TXT, XLSX, WordPerfect secondary files, WordStar
// MailMerge data, tables in DOCX/RTF) and the merge engine (Word 5, WordStar and WordPerfect
// field syntax in the main document). Free of App: looks and tests can use it directly.
//
// Main document syntax (all recognised in any look; field names are case-insensitive, a field
// name that is a number n also means "column n"):
//   Word 5        «Name» or <<Name>>  «DATA file» / «DATA header,file»  «IF Name»..«ELSE»..«ENDIF»
//                 «IF Name="x"» (= <> < > <= >=, numbers compare as numbers)  «NEXT»  «SET Name=value»
//                 «ASK ...» is ignored.  A paragraph whose Word fields all came out empty and that
//                 has nothing else on it is left out (as Word 5 did).
//   WordStar      &Name&  &Name/O& (line left out when it ends up empty)  .DF file  .RV a,b,c
//                 .SV name,value  .IF &a&="x" / .EL / .EF  .AV .DM .CS ignored (lines removed)
//                 .PA and every other dot command stay in the text
//   WordPerfect   ^F1^ (^F as "^F" or U+0006)  ^F1?^ (line left out when empty)  ^N next record
//                 ^D date  ^P^P continue with the next record without a page break  ^Q quit
//                 ^E ^C ^U ^T ignored, ^O..^O removed.  WP 5.1 text forms: {FIELD}1~ {FIELD}1?~
//                 {NEXT RECORD} {DATE} {QUIT} {STOP} {PAGE OFF} {IF BLANK}n~ {IF NOT BLANK}n~
//                 {ELSE} {END IF}
// Unknown fields are left in the output as they are (MergeResult::unknown lists them).
// Paragraphs holding nothing but statements («IF..», «ENDIF», .RV ..., ^N^P^P ...) produce no
// line of their own.
#pragma once
#include <string>
#include <vector>
#include "doc.h"

enum MergeSource { MS_NONE = 0, MS_CSV, MS_XLSX, MS_WP, MS_DOC };

struct MergeData {
    std::vector<std::u32string> names;                 // field names ("1","2".. for WP secondary files)
    std::vector<std::vector<std::u32string>> rows;     // records; a value may hold '\n' (new paragraph)
    MergeSource kind = MS_NONE;
    int fieldIndex(const std::u32string& name) const;  // -1 if unknown; case-insensitive; "3" = column 3
    std::u32string value(int row, int field) const;    // "" when out of range
};

// path's format is chosen by extension and content. namesHint (WordStar .RV): every row is data.
bool loadMergeData(const std::wstring& path, MergeData& out, std::wstring& err,
                   const std::vector<std::u32string>& namesHint = {});
// the same, with the names a main document supplies (.RV list, or the header file of «DATA hdr,data»)
bool loadMergeDataFor(const Document& main, const std::wstring& path, MergeData& out, std::wstring& err);
// parsers (text already decoded)
void parseDelimited(const std::u32string& text, MergeData& out, bool header, char32_t delim = 0);  // 0 = detect , ; tab
void parseWPSecondary(const std::u32string& text, MergeData& out);
bool parseXlsx(const std::string& bytes, MergeData& out, std::wstring& err, bool header = true);
bool isWPSecondary(const std::u32string& text);
std::u32string decodeText(const std::string& bytes);  // BOM / UTF-8 / UTF-16 / Windows-1252

struct MergeOpts {
    bool pageBreaks = true;     // hard page before every copy after the first
    int first = 0, last = -1;   // record range (0-based, last < 0 = to the end)
};
struct MergeResult {
    int copies = 0;
    int records = 0;                      // records used
    std::vector<std::u32string> unknown;  // field names not found in the data
};
// one copy of main per record (or more records per copy with NEXT / ^N) into out (cleared first;
// gets main's settings, styles, tab sets, tables, footnotes and comments)
bool mergeDocuments(const Document& main, const MergeData& data, Document& out, std::wstring& err,
                    const MergeOpts& o = {}, MergeResult* res = nullptr);

std::wstring mergeDataFileOf(const Document& main);    // «DATA file» / .DF file, resolved against main.path
std::wstring mergeHeaderFileOf(const Document& main);  // «DATA header,file» -> header ("" if none)
std::vector<std::u32string> mergeNamesOf(const Document& main);    // .RV a,b,c (all .RV lines)
std::vector<std::u32string> mergeFieldsUsed(const Document& main); // fields and IF names, in order

enum MergeSyntax { MSYN_WORD = 0, MSYN_WORDSTAR, MSYN_WP, MSYN_WP51 };
// a field to insert at the cursor: «name», &name&, ^Fn^ or {FIELD}n~ (number: 1-based column for
// the WordPerfect forms; 0 = use the name)
Frag mergeFieldFrag(const std::u32string& name, MergeSyntax syn = MSYN_WORD, int number = 0, uint8_t attr = 0);
