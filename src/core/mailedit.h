// mailedit.h - editing e-mail for another program (RetroWrite /wait and /clip): where the quoted
// thread of a reply starts, the document as simple HTML (bold, italic, underline, lists, links)
// and the clipboard's "HTML Format" wrapper. No Windows here; shell/external.cpp uses it and
// tests/test_mailedit.cpp tests it.
#pragma once
#include <map>
#include <string>
#include <vector>
#include "doc.h"

namespace mail {

// the first line of the quoted thread in a reply, or -1: "> " lines, Outlook's
// "-----Original Message-----", its line of underscores, a "From:" header block followed by
// "Sent:" / "Date:", or "On ... wrote:"
int quoteStart(const std::vector<std::u32string>& lines);

// the paragraphs as an HTML fragment: <p> per paragraph (empty ones keep their space), <b> <i> <u>,
// "- " / "* " / "1. " paragraphs as lists, http(s):// and www. addresses as links; with markdown,
// *bold*, **bold** and _italic_ typed in plain text become bold and italic (the marks go)
std::string toHtml(const std::vector<Para>& paras, bool markdown = true);

// who wrote the message being answered, from its quoted header ("From: Bob Smith <bob@x.org>",
// "On ..., Bob Smith <bob@x.org> wrote:"); empty if unknown
std::u32string senderOf(const std::vector<std::u32string>& lines, int quote);
// the first name in "Bob Smith", "Smith, Bob", "Bob Smith <bob@x.org>", "bob.smith@x.org"
std::u32string firstName(const std::u32string& who);
// a quick reply / template: {first} {name} {subject} {date} {time} {me} filled in; {cursor} is
// removed and *cursor set to its offset (-1 if none)
std::u32string fillTemplate(const std::u32string& t, const std::map<std::u32string, std::u32string>& fields, int* cursor);

// a fragment wrapped for CF_HTML ("Version:0.9 StartHTML:..."), byte offsets in UTF-8
std::string cfHtml(const std::string& fragment);

}  // namespace mail
