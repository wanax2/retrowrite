// syntax.h - syntax colouring for code files, and bracket matching
//
// Usage from a look's renderer:
//   int lang = synLangFor(e.doc->path);            // SL_NONE: no colouring
//   std::vector<uint8_t> cls; synLine(*e.doc, lang, p, cls);   // one class per character
//   uint8_t at = synAttr(cls[i], baseAttr);        // colour on the look's own background
// Paragraph start states are cached in the Document and kept valid as it changes.
#pragma once
#include <string>
#include <vector>
#include "doc.h"

enum SynClass : uint8_t {
    SY_TEXT = 0, SY_KEYWORD, SY_TYPE, SY_STRING, SY_NUMBER, SY_COMMENT, SY_PREPROC, SY_OPERATOR,
    SY_TAG, SY_ATTR, SY_HEADING, SY_VARIABLE, SY_COUNT
};

enum SynLang {
    SL_NONE = 0, SL_C, SL_CPP, SL_CS, SL_JAVA, SL_JS, SL_PY, SL_BAT, SL_PS, SL_INI, SL_HTML, SL_XML,
    SL_CSS, SL_JSON, SL_PAS, SL_BAS, SL_ASM, SL_SH, SL_MD, SL_SQL, SL_MAKE, SL_COUNT
};

int synLangFor(const std::wstring& path);   // by file extension (SL_NONE if unknown)
const char* synLangName(int lang);          // "C", "Python", ...
int synLangByName(const std::string& name); // inverse, case-insensitive; SL_NONE if unknown

// classes for paragraph p (out.size() == paragraph length)
void synLine(Document& d, int lang, int p, std::vector<uint8_t>& out);

// colour for a class on top of a base text attribute (keeps the base background).
// style 0 = Borland-style (Turbo C++ 3 / BC++ defaults), 1 = Brief/QEdit, 2 = monochrome (bold/dim)
uint8_t synAttr(int cls, uint8_t baseAttr, int style = 0);

// bracket matching: if the char at `at` (or just before it) is one of ()[]{}<>, find its partner
bool matchBracket(const Document& d, Pos at, Pos& bracket, Pos& match);
