// fileio.h - TXT / RTF / DOCX load+save, PDF export
#pragma once
#include <string>
#include "doc.h"


FileFmt fmtFromExt(const std::wstring& ext);
bool loadDocument(const std::wstring& path, Document& d, std::wstring& err, TextEnc enc = ENC_AUTO);
bool saveDocument(const std::wstring& path, FileFmt fmt, const Document& d, std::wstring& err,
                  TextEnc enc = ENC_AUTO);  // ENC_AUTO: the document's own encoding
int lastSaveLossy();  // characters replaced with '?' by the last text save
const char* encName(TextEnc e, bool bom);
const char* eolName(Eol e);
bool fileStamp(const std::wstring& path, unsigned long long& mtime, long long& size);
bool exportPdf(const std::wstring& path, const Document& d, std::wstring& err);

// author written on the revisions (DOCX w:ins/w:del w:author, RTF revision table) of the documents
// we save; the app keeps it equal to Settings::userName. Empty = "RetroWrite". The revision date
// written is the time of saving.
extern std::u32string gRevisionAuthor;

// printing helpers shared by PDF export and the Windows printer: a run of text at a
// (row, column) position on a page; borders and footnotes included
struct PrintRun {
    int row = 0, col = 0;   // 0-based line on the page, column from the left margin
    std::u32string text;
    uint8_t a = 0;          // A_BOLD ...
    bool small = false;     // superscript-size text squeezed into one cell (footnote 10..99)
    bool strike = false;    // deleted revision: draw a line through it (inserted revisions come with A_UNDER)
};
class Layout;
void printLayout(const Document& d, Layout& lay);
// page numbers and header/footer fields as printed: page is 1-based within the document
std::u32string pageNumberText(const DocSettings& s, int page);
std::u32string fieldText(const DocSettings& s, char32_t field, int page, int pages);
void pageRuns(const Document& d, const Layout& lay, int page, std::vector<PrintRun>& out, bool asciiBorders);

// for tests / clipboard
bool readFileBytes(const std::wstring& path, std::string& out);
bool writeFileBytes(const std::wstring& path, const std::string& data);
bool parseRtf(const std::string& rtf, std::vector<Para>& out);
std::string buildRtf(const Document& d);
bool parseDocxXml(const std::string& xml, std::vector<Para>& out);
