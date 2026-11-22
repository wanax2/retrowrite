// revise.h - revisions (track changes), document compare and comments: model-level helpers
//
// Tracking lives in the document model (doc.cpp): while Document::set.trackChanges is on,
// Document::insert marks what it inserts A_INS, and Document::erase marks text A_DEL instead of
// removing it (text that is already A_INS is really removed). Every caller - the editor, the
// looks' own block moves and deletes, find/replace - gets that behaviour. Code that must change
// the text for other reasons (accept/reject, compare) uses a RawEdit scope.
#pragma once
#include <string>
#include "doc.h"

// inside this scope the document's edits are not tracked
struct RawEdit {
    Document& d;
    bool was;
    explicit RawEdit(Document& doc) : d(doc), was(doc.set.trackChanges) { d.set.trackChanges = false; }
    ~RawEdit() { d.set.trackChanges = was; }
    RawEdit(const RawEdit&) = delete;
    RawEdit& operator=(const RawEdit&) = delete;
};

constexpr uint8_t A_REV = A_INS | A_DEL;
inline uint8_t revKind(const Ch& c) { return (uint8_t)(c.a & A_REV); }

// a revision run: consecutive characters with the same revision kind; it continues over a
// paragraph break when one paragraph ends and the next begins with the same kind
struct RevRun {
    Pos a, b;          // [a, b)
    uint8_t kind = 0;  // A_INS, A_DEL or both
};
bool revRunAt(const Document& d, Pos p, RevRun& r);         // run holding the character at p
bool nextRevRun(const Document& d, Pos from, int dir, RevRun& r);  // first run starting at/after (dir>0) or ending at/before (dir<0)
int countRevRuns(const Document& d);
bool hasRevisions(const Document& d);
// accept (A_INS becomes plain text, A_DEL text goes) or reject (the other way round) every
// revision in [a, b); paragraphs that were wholly made of resolved-away text are removed.
// Not tracked and not undo-recorded (callers push undo). Returns the number of runs resolved.
int resolveRevisions(Document& d, Pos a, Pos b, bool accept);

// WordPerfect 5.1's Document Compare / Word's Compare: out gets newer's text with what older had
// and newer lacks marked A_DEL, and what newer added marked A_INS (paragraphs matched by LCS,
// then words within changed paragraphs). Formatting, tables and notes come from newer.
// Returns false if the documents are the same.
bool compareDocuments(const Document& older, const Document& newer, Document& out);

std::u32string isoNowUtc();                       // "2026-10-12T14:30:00Z"
std::u32string initialsOf(const std::u32string& name);
