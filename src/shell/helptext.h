// helptext.h - the RetroWrite help topics (one per look, plus "retrowrite" for the keys every look
// shares), generated into helptext.cpp from tools/help/*.txt. help.cpp shows them.
#pragma once
struct HelpText {
    const char* key;    // the look's key (looks.cpp), or "retrowrite"
    const char* title;
    bool f1;            // the look has an F1 key of its own (else F1 opens RetroWrite help there too)
    const char* body;   // paragraphs; "## " headings; lines under "## Keys" are kept as they are
};
extern const HelpText kHelpTexts[];
extern const int kHelpTextCount;
