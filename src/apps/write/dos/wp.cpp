// wp.cpp - WordPerfect 4.2 for DOS front end
#include <algorithm>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <cstdlib>
#include <cwctype>
#include <functional>
#include "app.h"
#include "grammar.h"
#include "merge.h"
#include "revise.h"
#include "thesaurus.h"
#include "util.h"

#ifndef VK_F1
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_ADD 0x6B
#define VK_SUBTRACT 0x6D
#define VK_F1 0x70
#endif
#define FK(n) (VK_F1 + (n) - 1)

namespace {

struct Scheme {
    const char* name;
    uint8_t text, bold, under, boldUnder, italic, block, codes, codeCur, ruler, card;
    bool realUnderline;
    // 5.1 pull-down menus (unused by the 4.2 schemes)
    uint8_t menu = 0, menuHot = 0, menuSel = 0, menuSelHot = 0, menuDim = 0;
};
const Scheme kSchemes[] = {
    {"Blue (CGA/EGA)", AT(LIGHTGRAY, BLUE), AT(WHITE, BLUE), AT(LIGHTCYAN, BLUE), AT(YELLOW, BLUE),
     AT(LIGHTGREEN, BLUE), AT(BLUE, LIGHTGRAY), AT(WHITE, BLUE), AT(BLUE, LIGHTGRAY), AT(LIGHTCYAN, BLUE),
     AT(BLACK, LIGHTGRAY), false},
    {"Monochrome", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK),
     AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY), AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY), AT(LIGHTGRAY, BLACK),
     AT(BLACK, LIGHTGRAY), true},
    {"Green screen", AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK), AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK),
     AT(GREEN, BLACK), AT(BLACK, GREEN), AT(LIGHTGREEN, BLACK), AT(BLACK, GREEN), AT(GREEN, BLACK),
     AT(BLACK, GREEN), true},
    {"Amber", AT(BROWN, BLACK), AT(YELLOW, BLACK), AT(BROWN, BLACK), AT(YELLOW, BLACK), AT(BROWN, BLACK),
     AT(BLACK, BROWN), AT(YELLOW, BLACK), AT(BLACK, BROWN), AT(BROWN, BLACK), AT(BLACK, BROWN), true},
    {"White on blue (5.1)", AT(WHITE, BLUE), AT(YELLOW, BLUE), AT(LIGHTCYAN, BLUE), AT(LIGHTRED, BLUE),
     AT(LIGHTGREEN, BLUE), AT(BLUE, WHITE), AT(YELLOW, BLUE), AT(BLUE, WHITE), AT(WHITE, BLUE),
     AT(BLACK, LIGHTGRAY), false},
};
const int kNumSchemes = sizeof(kSchemes) / sizeof(kSchemes[0]);

// WordPerfect 5.1 screen colours (Shift-F1, 2 Display, 1 Colors)
const Scheme kSchemes51[] = {
    {"WordPerfect 5.1 (gray on blue)", AT(LIGHTGRAY, BLUE), AT(WHITE, BLUE), AT(LIGHTCYAN, BLUE), AT(YELLOW, BLUE),
     AT(LIGHTGREEN, BLUE), AT(BLUE, LIGHTGRAY), AT(WHITE, BLUE), AT(BLUE, LIGHTGRAY), AT(LIGHTGRAY, BLUE),
     AT(BLACK, LIGHTGRAY), false, AT(BLUE, LIGHTGRAY), AT(RED, LIGHTGRAY), AT(LIGHTGRAY, BLUE), AT(WHITE, BLUE),
     AT(DARKGRAY, LIGHTGRAY)},
    {"White on blue", AT(WHITE, BLUE), AT(YELLOW, BLUE), AT(LIGHTCYAN, BLUE), AT(LIGHTRED, BLUE),
     AT(LIGHTGREEN, BLUE), AT(BLUE, WHITE), AT(YELLOW, BLUE), AT(BLUE, WHITE), AT(WHITE, BLUE),
     AT(BLACK, LIGHTGRAY), false, AT(BLUE, WHITE), AT(RED, WHITE), AT(WHITE, BLUE), AT(YELLOW, BLUE),
     AT(DARKGRAY, WHITE)},
    {"Gray on black (CGA)", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTCYAN, BLACK), AT(YELLOW, BLACK),
     AT(LIGHTGREEN, BLACK), AT(BLACK, LIGHTGRAY), AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY), AT(LIGHTGRAY, BLACK),
     AT(BLACK, LIGHTGRAY), false, AT(BLACK, CYAN), AT(WHITE, CYAN), AT(WHITE, BLUE), AT(YELLOW, BLUE),
     AT(DARKGRAY, CYAN)},
    {"Monochrome", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK),
     AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY), AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY), AT(LIGHTGRAY, BLACK),
     AT(BLACK, LIGHTGRAY), true, AT(BLACK, LIGHTGRAY), AT(WHITE, LIGHTGRAY), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK),
     AT(DARKGRAY, LIGHTGRAY)},
    {"Green screen", AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK), AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK),
     AT(GREEN, BLACK), AT(BLACK, GREEN), AT(LIGHTGREEN, BLACK), AT(BLACK, GREEN), AT(GREEN, BLACK),
     AT(BLACK, GREEN), true, AT(BLACK, GREEN), AT(BLACK, LIGHTGREEN), AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK),
     AT(BLACK, GREEN)},
    {"Amber", AT(BROWN, BLACK), AT(YELLOW, BLACK), AT(BROWN, BLACK), AT(YELLOW, BLACK), AT(BROWN, BLACK),
     AT(BLACK, BROWN), AT(YELLOW, BLACK), AT(BLACK, BROWN), AT(BROWN, BLACK), AT(BLACK, BROWN), true,
     AT(BLACK, BROWN), AT(BLACK, YELLOW), AT(BROWN, BLACK), AT(YELLOW, BLACK), AT(BLACK, BROWN)},
    {"Blue (4.2 colors)", AT(LIGHTGRAY, BLUE), AT(WHITE, BLUE), AT(LIGHTCYAN, BLUE), AT(YELLOW, BLUE),
     AT(LIGHTGREEN, BLUE), AT(BLUE, LIGHTGRAY), AT(WHITE, BLUE), AT(BLUE, LIGHTGRAY), AT(LIGHTCYAN, BLUE),
     AT(BLACK, LIGHTGRAY), false, AT(BLACK, CYAN), AT(WHITE, CYAN), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK),
     AT(DARKGRAY, CYAN)},
};
const int kNumSchemes51 = sizeof(kSchemes51) / sizeof(kSchemes51[0]);

// ----------------------------------------------------------------- help data
struct FKey {
    const char *ctrl, *shift, *alt, *plain;
};
const FKey kTemplate[12] = {
    {"Shell", "Super/Subscpt", "Thesaurus", "Cancel"},
    {"Spell", "<-Search", "Replace", "Search->"},
    {"Screen", "Switch", "Reveal Codes", "Help"},
    {"Move", "->Indent<-", "Block", "->Indent"},
    {"Text In/Out", "Date", "Mark Text", "List Files"},
    {"Tab Align", "Center", "Flush Right", "Bold"},
    {"Footnote", "Print", "Math/Columns", "Exit"},
    {"Print Format", "Line Format", "Page Format", "Underline"},
    {"Merge/Sort", "Merge Codes", "Merge E", "Merge R"},
    {"Macro Def", "Retrieve", "Macro", "Save"},
    {"", "", "", "Reveal Codes"},
    {"", "", "", "Block"},
};

struct Feature {
    const char* name;
    const char* key;
};
const Feature kFeatures[] = {
    {"Block", "Alt-F4 (or F12)"},       {"Block, Cut/Copy", "Ctrl-F4"},    {"Bold", "F6"},
    {"Cancel", "F1"},                   {"Center", "Shift-F6"},            {"Colors", "Ctrl-F3, 4"},
    {"Column Def", "Alt-F7, 3"},        {"Columns On/Off", "Alt-F7, 4"},   {"Footnote", "Ctrl-F7"},
    {"Date", "Shift-F5"},               {"Delete Word", "Ctrl-Backspace"}, {"Delete to End of Line", "Ctrl-End"},
    {"Delete to End of Page", "Ctrl-PgDn"}, {"DOS Text File", "Ctrl-F5"}, {"DOCX, Save as", "Ctrl-F5, 4"},
    {"Exit", "F7"},                     {"Flush Right", "Alt-F6"},         {"Font, 8/9 dot", "Ctrl-F3, 6"},
    {"Full Screen", "Ctrl-F3, 7 (or Alt-Enter)"}, {"Go To", "Ctrl-Home"}, {"Hard Page", "Ctrl-Enter"},
    {"Help", "F3"},                     {"Indent", "F4"},                  {"Indent, Left and Right", "Shift-F4"},
    {"Line Format", "Shift-F8"},        {"List Files", "F5"},              {"Margins", "Shift-F8, 3"},
    {"Move", "Ctrl-F4"},                {"Page Length", "Alt-F8, 4"},      {"PDF, Save as", "Ctrl-F5, 5"},
    {"Print", "Shift-F7"},              {"Printer Select", "Shift-F7, 3"}, {"Repeat Value", "Esc"},
    {"Replace", "Alt-F2"},              {"Retrieve", "Shift-F10"},         {"Reveal Codes", "Alt-F3 (or F11)"},
    {"RTF, Save as", "Ctrl-F5, 3"},     {"Save", "F10"},                   {"Screen", "Ctrl-F3"},
    {"Search", "F2"},                   {"Search, Reverse", "Shift-F2"},   {"Shell", "Ctrl-F1"},
    {"Spell", "Ctrl-F2"},               {"Grammar", "Ctrl-F2, 7"},               {"Thesaurus", "Alt-F1"},               {"Switch", "Shift-F3"},            {"Tabs", "Shift-F8, 1"},
    {"Text In/Out", "Ctrl-F5"},         {"Turbo C / WordStar / Word Look", "Ctrl-F3, 9"},    {"Encoding", "Ctrl-F5, 7"},
    {"Line Endings", "Ctrl-F5, 8"},     {"Tail / Follow File", "Ctrl-F5, 9"}, {"Windows Setup", "Ctrl-F3, 1"},
    {"Recent Files", "Shift-F10, Up"},    {"Typeover", "Ins"},
    {"Underline", "F8"},                {"Undo", "F1 or Ctrl-Z"},          {"Word Count", "Ctrl-F2, 6"},
    {"Backup Options", "Ctrl-F3, 1, 6"}, {"Comments, Document", "Ctrl-F5, A"}, {"Compare Documents", "Alt-F5, 6, 9"},
    {"Headers or Footers", "Alt-F8, 6"}, {"Macro", "Alt-F10 (or Alt-letter)"}, {"Macro Def", "Ctrl-F10"},
    {"Mark Text", "Alt-F5"},            {"Merge", "Ctrl-F9, 1"},           {"Merge Codes", "Shift-F9"},
    {"Merge E", "Alt-F9"},              {"Merge R", "F9"},                 {"New Page Number", "Alt-F8, 2"},
    {"Outline", "Alt-F5, 1"},           {"Page Format", "Alt-F8"},         {"Page Number Position", "Alt-F8, 1"},
    {"Paragraph Numbering", "Alt-F5, 2"}, {"Paragraph Numbering, Define", "Alt-F5, 6, 1"},
    {"Redline", "Alt-F5, 3 (Block: 3)"}, {"Redline, Remove", "Alt-F5, 6, 6"}, {"Revisions, Accept/Reject", "Alt-F5, 7"},
    {"Repeat a Macro", "Esc, n, Alt-letter"}, {"Spell as You Type", "Ctrl-F3, 1, 7"}, {"Strikeout", "Block, Alt-F5, 4"},
    {"Suppress Page Format", "Alt-F8, 8"}, {"Timed Backup", "Ctrl-F3, 1, 6"}, {"Track Changes", "Alt-F5, 3"},
    {"User Name", "Ctrl-F3, 1, 8"},
};

// WordPerfect 5.1 template (enhanced keyboard)
const FKey kTemplate51[12] = {
    {"Shell", "Setup", "Thesaurus", "Cancel"},
    {"Spell", "<-Search", "Replace", "Search->"},
    {"Screen", "Switch", "Reveal Codes", "Help"},
    {"Move", "->Indent<-", "Block", "->Indent"},
    {"Text In/Out", "Date/Outline", "Mark Text", "List"},
    {"Tab Align", "Center", "Flush Right", "Bold"},
    {"Footnote", "Print", "Columns/Table", "Exit"},
    {"Font", "Format", "Style", "Underline"},
    {"Merge/Sort", "Merge Codes", "Graphics", "End Field"},
    {"Macro Define", "Retrieve", "Macro", "Save"},
    {"", "", "", "Reveal Codes"},
    {"", "", "", "Block"},
};

// 5.1 help index: feature, WordPerfect key, keystrokes
struct Feature51 {
    const char *name, *key, *keys;
};
const Feature51 kFeatures51[] = {
    {"Advance (Line, Column...)", "Format", "Shft-F8,4,1"},
    {"Alignment Character", "Format", "Shft-F8,4,3"},
    {"Alternate Keyboard", "Setup", "Shft-F1,3,8"},
    {"Appearance of Text", "Font", "Ctrl-F8,2"},
    {"Append Block", "Move", "Block,Ctrl-F4,1,4"},
    {"Author/Typist (RetroWrite)", "Setup", "Shft-F1,3,4,5"},
    {"Backup, Timed/Original", "Setup", "Shft-F1,3,1"},
    {"Backward Search", "<-Search", "Shft-F2"},
    {"Base Font", "Font", "Ctrl-F8,4"},
    {"Block", "Block", "Alt-F4 or F12"},
    {"Block, Move/Copy", "Move", "Block,Ctrl-F4"},
    {"Bold", "Bold", "F6"},
    {"Cancel", "Cancel", "F1"},
    {"Case Conversion", "Switch", "Block,Shft-F3"},
    {"Center Line", "Center", "Shft-F6"},
    {"Center Page (Top to Bottom)", "Format", "Shft-F8,2,1"},
    {"Colors/Fonts/Attributes", "Setup", "Shft-F1,2,1"},
    {"Columns, Text", "Columns/Table", "Alt-F7,1"},
    {"Comment, Convert to Text", "Text In/Out", "Ctrl-F5,4,3"},
    {"Comment, Create", "Text In/Out", "Ctrl-F5,4,1"},
    {"Comment, Edit", "Text In/Out", "Ctrl-F5,4,2"},
    {"Comments Display", "Setup", "Shft-F1,2,6,2"},
    {"Compare Documents", "Mark Text", "Alt-F5,6,2"},
    {"Copy Block", "Move", "Block,Ctrl-F4,1,2"},
    {"Date Code", "Date/Outline", "Shft-F5,2"},
    {"Date Format", "Date/Outline", "Shft-F5,3"},
    {"Date Text", "Date/Outline", "Shft-F5,1"},
    {"Delete Block", "Del or Backspace", "Block,Del"},
    {"Delete to End of Line", "Del EOL", "Ctrl-End"},
    {"Delete to End of Page", "Del EOP", "Ctrl-PgDn"},
    {"Delete Word", "Del Word", "Ctrl-Backspace"},
    {"Display Setup", "Setup", "Shft-F1,2"},
    {"Document Summary", "Format", "Shft-F8,3,5"},
    {"DOCX, Save as", "Text In/Out", "Ctrl-F5,3,3"},
    {"DOS Command", "Shell", "Ctrl-F1,2"},
    {"DOS Text File", "Text In/Out", "Ctrl-F5,1"},
    {"Edit-Screen Options", "Setup", "Shft-F1,2,6"},
    {"End Field", "End Field", "F9"},
    {"Environment Setup", "Setup", "Shft-F1,3"},
    {"Exit", "Exit", "F7"},
    {"Flush Right", "Flush Right", "Alt-F6"},
    {"Font", "Font", "Ctrl-F8"},
    {"Footers", "Format", "Shft-F8,2,4"},
    {"Footnote", "Footnote", "Ctrl-F7,1"},
    {"Format", "Format", "Shft-F8"},
    {"Forward Search", "->Search", "F2"},
    {"Full Document, Print", "Print", "Shft-F7,1"},
    {"Go to", "Go to", "Ctrl-Home"},
    {"Go to DOS", "Shell", "Ctrl-F1,1"},
    {"Grammar Check (RetroWrite)", "Spell", "Ctrl-F2,7"},
    {"Hard Page", "Hard Page", "Ctrl-Enter"},
    {"Headers", "Format", "Shft-F8,2,3"},
    {"Help", "Help", "F3"},
    {"Hyphenation", "Format", "Shft-F8,1,1"},
    {"Indent", "->Indent", "F4"},
    {"Indent, Left and Right", "->Indent<-", "Shft-F4"},
    {"Initial Settings", "Setup", "Shft-F1,4"},
    {"Italics", "Font", "Ctrl-F8,2,4"},
    {"Justification", "Format", "Shft-F8,1,3"},
    {"Keyboard Layout", "Setup", "Shft-F1,5"},
    {"Line Format", "Format", "Shft-F8,1"},
    {"Line Spacing", "Format", "Shft-F8,1,6"},
    {"List Files", "List", "F5"},
    {"Location of Files", "Setup", "Shft-F1,6"},
    {"Lowercase Text", "Switch", "Block,Shft-F3,2"},
    {"Macro", "Macro", "Alt-F10"},
    {"Macro Define", "Macro Define", "Ctrl-F10"},
    {"Macro, Alt-letter", "Macro", "Alt-letter"},
    {"Margins, Left/Right", "Format", "Shft-F8,1,7"},
    {"Margins, Top/Bottom", "Format", "Shft-F8,2,5"},
    {"Menu Bar", "Pull-Down Menu", "Alt-="},
    {"Menu Options", "Setup", "Shft-F1,2,4"},
    {"Merge", "Merge/Sort", "Ctrl-F9,1"},
    {"Merge Codes", "Merge Codes", "Shft-F9"},
    {"Move", "Move", "Ctrl-F4"},
    {"Multiple Pages, Print", "Print", "Shft-F7,5"},
    {"Name Search", "List", "F5,Enter,N"},
    {"New Page Number", "Format", "Shft-F8,2,6,1"},
    {"Normal Text", "Font", "Ctrl-F8,3"},
    {"Number of Copies", "Print", "Shft-F7,N"},
    {"Outline", "Date/Outline", "Shft-F5,4"},
    {"Page Format", "Format", "Shft-F8,2"},
    {"Page Number Position", "Format", "Shft-F8,2,6,4"},
    {"Page Numbering", "Format", "Shft-F8,2,6"},
    {"Page, Print", "Print", "Shft-F7,2"},
    {"Paragraph Number", "Date/Outline", "Shft-F5,5"},
    {"Paragraph Number Definition", "Date/Outline", "Shft-F5,6"},
    {"PDF, Save as", "Text In/Out", "Ctrl-F5,3,4"},
    {"Print", "Print", "Shft-F7"},
    {"Print Block", "Print", "Block,Shft-F7"},
    {"Printer, Select", "Print", "Shft-F7,S"},
    {"Redline", "Font", "Ctrl-F8,2,8"},
    {"Remove Redline/Strikeout", "Mark Text", "Alt-F5,6,1"},
    {"Repeat Value", "Esc", "Esc"},
    {"Replace", "Replace", "Alt-F2"},
    {"Retrieve", "Retrieve", "Shft-F10"},
    {"Reveal Codes", "Reveal Codes", "Alt-F3 or F11"},
    {"RTF, Save as", "Text In/Out", "Ctrl-F5,3,2"},
    {"Save", "Save", "F10"},
    {"Save As", "Text In/Out", "Ctrl-F5,3"},
    {"Screen", "Screen", "Ctrl-F3"},
    {"Setup", "Setup", "Shft-F1"},
    {"Sort", "Merge/Sort", "Ctrl-F9,2"},
    {"Spell", "Spell", "Ctrl-F2"},
    {"Spell as You Type (RetroWrite)", "Setup", "Shft-F1,3,9"},
    {"Status Line Units", "Setup", "Shft-F1,3,7"},
    {"Strikeout", "Font", "Ctrl-F8,2,9"},
    {"Styles", "Style", "Alt-F8"},
    {"Suppress (Page Format)", "Format", "Shft-F8,2,8"},
    {"Switch Documents", "Switch", "Shft-F3"},
    {"Tab Set", "Format", "Shft-F8,1,8"},
    {"Tables", "Columns/Table", "Alt-F7,2"},
    {"Text In/Out", "Text In/Out", "Ctrl-F5"},
    {"Thesaurus", "Thesaurus", "Alt-F1"},
    {"Track Changes (RetroWrite)", "Mark Text", "Alt-F5,7"},
    {"Typeover", "Ins", "Ins"},
    {"Undelete", "Cancel", "F1"},
    {"Underline", "Underline", "F8"},
    {"Units of Measure", "Setup", "Shft-F1,3,7"},
    {"Uppercase Text", "Switch", "Block,Shft-F3,1"},
    {"View Document", "Print", "Shft-F7,6"},
    {"Widow/Orphan Protection", "Format", "Shft-F8,1,9"},
    {"Word Count", "Spell", "Ctrl-F2,6"},
};

// 5.1 pull-down menus
enum Cmd51 {
    C_NA = 0,
    C_RETRIEVE, C_SAVE, C_TI_DOS, C_TI_SRT, C_TI_UTF8, C_TO_DOS, C_TO_GEN, C_TO_RTF, C_TO_DOCX, C_TO_PDF,
    C_LISTFILES, C_SUMMARY, C_PRINT, C_SET_MOUSE, C_SET_DISPLAY, C_SET_ENV, C_SET_INIT, C_SET_KBD, C_SET_LOC,
    C_SHELL, C_EXIT,
    C_MOVE, C_COPY, C_PASTE, C_APPEND, C_DELETE, C_UNDELETE, C_BLOCK, C_SEL_SENT, C_SEL_PARA, C_SEL_PAGE,
    C_CASE_UP, C_CASE_LOW, C_SWITCH, C_REVEAL,
    C_S_FWD, C_S_BACK, C_S_NEXT, C_S_PREV, C_S_REPL, C_GOTO,
    C_L_LINE, C_L_PAGE, C_L_DOC, C_L_OTHER, C_J_LEFT, C_J_CENTER, C_J_RIGHT, C_J_FULL,
    C_A_INDENT, C_A_INDENT2, C_A_CENTER, C_A_FLUSH, C_A_HPG,
    C_SPELL, C_THES, C_DATE_TEXT, C_DATE_CODE, C_DATE_FMT, C_SORT, C_GRAMMAR,
    C_F_BASE, C_F_NORMAL, C_F_BOLD, C_F_UNDER, C_F_ITALIC,
    C_HELP, C_HELP_INDEX, C_HELP_TEMPLATE,
    C_COL_ON, C_COL_OFF, C_COL_DEF, C_TBL_CREATE, C_TBL_EDIT, C_FN_CREATE, C_FN_EDIT, C_FN_NEWNUM, C_FN_OPT,
    // 1.7
    C_STYLES, C_MARK_DEFINE, C_MARK_GENERATE, C_CMP_ADD, C_CMP_REMOVE, C_CMT_CREATE, C_CMT_EDIT, C_CMT_CONVERT,
    C_MACRO_DEF, C_MACRO_EXEC, C_OUT_ON, C_OUT_OFF, C_OUT_MOVE, C_OUT_COPY, C_OUT_DELETE, C_PARANUM, C_OUT_DEFINE,
    C_MC_FIELD, C_MC_ENDREC, C_MC_INPUT, C_MC_PAGEOFF, C_MC_NEXT, C_MC_MORE, C_MERGE, C_F_REDLN, C_F_STKOUT, C_TRACK,
    // 1.54: WordPerfect 6.0
    C_NEW, C_OPEN, C_CLOSE, C_SAVEAS, C_FILEMGR, C_EXITWP, C_UNDO, C_SELALL, C_V_BUTTONS, C_V_RIBBON, C_V_PULL,
    C_W_NEXT, C_W_PREV, C_ABOUT, C_REPLACE60, C_F_DBLUND, C_ZOOM,
};
struct PItem {
    const char* text;  // "~R~etrieve"; nullptr = separator
    int cmd;
    int sub;           // submenu index or -1
    bool blockOnly;    // shown in [brackets] unless Block is on
};
struct PMenu {
    const char* title;
    std::vector<PItem> items;
};
const PItem SEP{nullptr, 0, -1, false};
enum {
    SM_TEXTIN, SM_TEXTOUT, SM_PASSWORD, SM_SETUP, SM_SELECT, SM_COMMENT, SM_CASE, SM_EXTENDED, SM_COLUMNS,
    SM_TABLES, SM_MATH, SM_FOOTNOTE, SM_ENDNOTE, SM_JUSTIFY, SM_ALIGN, SM_XREF, SM_TOA, SM_MASTER, SM_COMPARE,
    SM_MACRO, SM_OUTLINE, SM_MERGECODES, SM_APPEAR, SM_GRBOX
};
const std::vector<PMenu>& barMenus51() {
    static const std::vector<PMenu> m = {
        {"~F~ile", {{"~R~etrieve", C_RETRIEVE, -1, false}, {"~S~ave", C_SAVE, -1, false}, SEP,
                    {"Text ~I~n", C_NA, SM_TEXTIN, false}, {"Text ~O~ut", C_NA, SM_TEXTOUT, false}, SEP,
                    {"~P~assword", C_NA, SM_PASSWORD, false}, {"List ~F~iles", C_LISTFILES, -1, false},
                    {"S~u~mmary", C_SUMMARY, -1, false}, SEP, {"Pri~n~t", C_PRINT, -1, false},
                    {"Se~t~up", C_NA, SM_SETUP, false}, SEP, {"~G~oto Shell", C_SHELL, -1, false},
                    {"E~x~it", C_EXIT, -1, false}}},
        {"~E~dit", {{"~M~ove (Cut)", C_MOVE, -1, true}, {"~C~opy", C_COPY, -1, true},
                    {"~P~aste", C_PASTE, -1, false}, {"~A~ppend", C_APPEND, -1, true}, SEP,
                    {"~D~elete", C_DELETE, -1, true}, {"~U~ndelete", C_UNDELETE, -1, false}, SEP,
                    {"~B~lock", C_BLOCK, -1, false}, {"~S~elect", C_NA, SM_SELECT, false},
                    {"C~o~mment", C_NA, SM_COMMENT, false}, {"Con~v~ert Case", C_NA, SM_CASE, true},
                    {"Pro~t~ect Block", C_NA, -1, true}, SEP, {"S~w~itch Document", C_SWITCH, -1, false},
                    {"Wi~n~dow", C_NA, -1, false}, {"~R~eveal Codes", C_REVEAL, -1, false}}},
        {"~S~earch", {{"~F~orward", C_S_FWD, -1, false}, {"~B~ackward", C_S_BACK, -1, false},
                      {"~N~ext", C_S_NEXT, -1, false}, {"~P~revious", C_S_PREV, -1, false},
                      {"~R~eplace", C_S_REPL, -1, false}, SEP, {"~E~xtended", C_NA, SM_EXTENDED, false}, SEP,
                      {"~G~oto", C_GOTO, -1, false}}},
        {"~L~ayout", {{"~L~ine", C_L_LINE, -1, false}, {"~P~age", C_L_PAGE, -1, false},
                      {"~D~ocument", C_L_DOC, -1, false}, {"~O~ther", C_L_OTHER, -1, false}, SEP,
                      {"~C~olumns", C_NA, SM_COLUMNS, false}, {"~T~ables", C_NA, SM_TABLES, false},
                      {"~M~ath", C_NA, SM_MATH, false}, SEP, {"~F~ootnote", C_NA, SM_FOOTNOTE, false},
                      {"~E~ndnote", C_NA, SM_ENDNOTE, false}, SEP, {"~J~ustify", C_NA, SM_JUSTIFY, false},
                      {"~A~lign", C_NA, SM_ALIGN, false}, SEP, {"~S~tyles", C_STYLES, -1, false}}},
        {"~M~ark", {{"~I~ndex", C_NA, -1, false}, {"To~A~ Short Form", C_NA, -1, false},
                    {"~D~efine", C_MARK_DEFINE, -1, false}, {"~G~enerate", C_MARK_GENERATE, -1, false}, SEP,
                    {"~M~aster Documents", C_NA, SM_MASTER, false}, {"~S~ubdocument", C_NA, -1, false}, SEP,
                    {"Document ~C~ompare", C_NA, SM_COMPARE, false}, {"Trac~k~ Changes", C_TRACK, -1, false}, SEP, {"~T~able of Contents", C_NA, -1, true},
                    {"~L~ist", C_NA, -1, true}, {"Cross-~R~eference", C_NA, SM_XREF, false},
                    {"Table of Aut~h~orities", C_NA, SM_TOA, true}}},
        {"~T~ools", {{"~S~pell", C_SPELL, -1, false}, {"~T~hesaurus", C_THES, -1, false},
                     {"Grammati~k~", C_GRAMMAR, -1, false}, SEP, {"~M~acro", C_NA, SM_MACRO, false}, SEP, {"~O~utline", C_NA, SM_OUTLINE, false},
                     {"~P~aragraph Number", C_PARANUM, -1, false}, {"~D~efine", C_OUT_DEFINE, -1, false}, SEP,
                     {"D~a~te Text", C_DATE_TEXT, -1, false}, {"Date ~C~ode", C_DATE_CODE, -1, false},
                     {"Date ~F~ormat", C_DATE_FMT, -1, false}, SEP, {"Mer~g~e Codes", C_NA, SM_MERGECODES, false},
                     {"M~e~rge", C_MERGE, -1, false}, SEP, {"So~r~t", C_SORT, -1, false},
                     {"~L~ine Draw", C_NA, -1, false}}},
        {"F~o~nt", {{"~B~ase Font", C_F_BASE, -1, false}, SEP, {"~N~ormal", C_F_NORMAL, -1, false},
                    {"~A~ppearance", C_NA, SM_APPEAR, false}, SEP, {"Su~p~erscript", C_NA, -1, false},
                    {"Subscrip~t~", C_NA, -1, false}, SEP, {"~F~ine", C_NA, -1, false}, {"~S~mall", C_NA, -1, false},
                    {"~L~arge", C_NA, -1, false}, {"~V~ery Large", C_NA, -1, false},
                    {"~E~xtra Large", C_NA, -1, false}, SEP, {"Print ~C~olor", C_NA, -1, false}}},
        {"~G~raphics", {{"~F~igure", C_NA, SM_GRBOX, false}, {"~T~able Box", C_NA, SM_GRBOX, false},
                        {"Te~x~t Box", C_NA, SM_GRBOX, false}, {"~U~ser Box", C_NA, SM_GRBOX, false}, SEP,
                        {"~L~ine", C_NA, SM_GRBOX, false}, SEP, {"~E~quation", C_NA, SM_GRBOX, false}}},
        {"~H~elp", {{"~H~elp", C_HELP, -1, false}, {"~I~ndex", C_HELP_INDEX, -1, false},
                    {"~T~emplate", C_HELP_TEMPLATE, -1, false}}},
    };
    return m;
}
// WordPerfect 6.0 for DOS: the menu bar of its text mode (File Edit View Layout Tools Font Graphics
// Window Help), the submenus shared with 5.1
const std::vector<PMenu>& barMenus60() {
    static const std::vector<PMenu> m = {
        {"~F~ile", {{"~N~ew", C_NEW, -1, false}, {"~O~pen...", C_OPEN, -1, false}, {"~R~etrieve...", C_RETRIEVE, -1, false},
                    {"~C~lose", C_CLOSE, -1, false}, SEP, {"~S~ave", C_SAVE, -1, false}, {"Save ~A~s...", C_SAVEAS, -1, false},
                    SEP, {"~F~ile Manager...", C_FILEMGR, -1, false}, {"~M~aster Document", C_NA, SM_MASTER, false},
                    {"Compare ~D~ocuments", C_NA, SM_COMPARE, false}, {"S~u~mmary...", C_SUMMARY, -1, false}, SEP,
                    {"Se~t~up", C_NA, SM_SETUP, false}, SEP, {"~P~rint/Fax...", C_PRINT, -1, false}, SEP,
                    {"Go to ~S~hell...", C_SHELL, -1, false}, {"E~x~it...", C_EXIT, -1, false},
                    {"Exit ~W~P...", C_EXITWP, -1, false}}},
        {"~E~dit", {{"~U~ndo", C_UNDO, -1, false}, {"U~n~delete...", C_UNDELETE, -1, false}, SEP,
                    {"Cu~t~", C_MOVE, -1, true}, {"~C~opy", C_COPY, -1, true}, {"~P~aste", C_PASTE, -1, false},
                    {"~A~ppend...", C_APPEND, -1, true}, {"~D~elete", C_DELETE, -1, true}, SEP,
                    {"~B~lock", C_BLOCK, -1, false}, {"~S~elect", C_NA, SM_SELECT, false},
                    {"C~o~nvert Case", C_NA, SM_CASE, true}, SEP, {"S~e~arch...", C_S_FWD, -1, false},
                    {"~R~eplace...", C_S_REPL, -1, false}, {"~G~o to...", C_GOTO, -1, false}, SEP,
                    {"Co~m~ment", C_NA, SM_COMMENT, false}}},
        {"~V~iew", {{"~T~ext Mode", C_NA, -1, false}, {"~G~raphics Mode", C_NA, -1, false},
                    {"~P~age Mode", C_NA, -1, false}, {"Print Pre~v~iew", C_PRINT, -1, false}, SEP,
                    {"~Z~oom", C_ZOOM, -1, false}, SEP, {"~B~utton Bar", C_V_BUTTONS, -1, false},
                    {"~R~ibbon", C_V_RIBBON, -1, false}, {"P~u~ll-Down Menus", C_V_PULL, -1, false}, SEP,
                    {"Reveal ~C~odes", C_REVEAL, -1, false}}},
        {"~L~ayout", {{"~C~haracter...", C_L_OTHER, -1, false}, {"~L~ine...", C_L_LINE, -1, false},
                      {"~P~age...", C_L_PAGE, -1, false}, {"~D~ocument...", C_L_DOC, -1, false}, SEP,
                      {"Colu~m~ns", C_NA, SM_COLUMNS, false}, {"~T~ables", C_NA, SM_TABLES, false}, SEP,
                      {"~F~ootnote", C_NA, SM_FOOTNOTE, false}, {"~E~ndnote", C_NA, SM_ENDNOTE, false},
                      {"C~o~mment", C_NA, SM_COMMENT, false}, SEP, {"~J~ustification", C_NA, SM_JUSTIFY, false},
                      {"~A~lignment", C_NA, SM_ALIGN, false}, SEP, {"~S~tyles...", C_STYLES, -1, false}}},
        {"~T~ools", {{"~W~riting Tools...", C_SPELL, -1, false}, {"~S~peller...", C_SPELL, -1, false},
                     {"~T~hesaurus...", C_THES, -1, false}, {"~G~rammatik...", C_GRAMMAR, -1, false}, SEP,
                     {"~M~acro", C_NA, SM_MACRO, false}, {"~O~utline", C_NA, SM_OUTLINE, false},
                     {"~P~aragraph Number...", C_PARANUM, -1, false}, SEP, {"~D~ate", C_DATE_TEXT, -1, false},
                     {"Date ~F~ormat...", C_DATE_FMT, -1, false}, SEP, {"Merge ~C~odes", C_NA, SM_MERGECODES, false},
                     {"M~e~rge...", C_MERGE, -1, false}, {"So~r~t...", C_SORT, -1, false}, SEP,
                     {"~X~ref", C_NA, SM_XREF, false}, {"Gene~r~ate...", C_MARK_GENERATE, -1, false},
                     {"Track Ch~a~nges...", C_TRACK, -1, false}}},
        {"F~o~nt", {{"~F~ont...", C_F_BASE, -1, false}, {"~N~ormal", C_F_NORMAL, -1, false}, SEP,
                    {"~B~old", C_F_BOLD, -1, false}, {"~I~talics", C_F_ITALIC, -1, false},
                    {"~U~nderline", C_F_UNDER, -1, false}, {"~D~ouble Underline", C_F_DBLUND, -1, false},
                    {"~R~edline", C_F_REDLN, -1, false}, {"~S~trikeout", C_F_STKOUT, -1, false}, SEP,
                    {"~A~ppearance", C_NA, SM_APPEAR, false}, {"Print ~C~olor...", C_NA, -1, false},
                    {"~W~P Characters...", C_NA, -1, false}}},
        {"~G~raphics", {{"~R~etrieve Image...", C_NA, -1, false}, {"Graphics ~B~oxes", C_NA, SM_GRBOX, false},
                        {"Graphics ~L~ines", C_NA, SM_GRBOX, false}, {"B~o~rders", C_NA, -1, false}, SEP,
                        {"~E~quations", C_NA, SM_GRBOX, false}}},
        {"~W~indow", {{"~S~witch", C_SWITCH, -1, false}, {"~N~ext", C_W_NEXT, -1, false},
                      {"~P~revious", C_W_PREV, -1, false}, SEP, {"~C~ascade", C_NA, -1, false},
                      {"~T~ile", C_NA, -1, false}, SEP, {"Ma~x~imize", C_NA, -1, false}, {"~M~inimize", C_NA, -1, false}}},
        {"~H~elp", {{"~C~ontents", C_HELP, -1, false}, {"~I~ndex", C_HELP_INDEX, -1, false},
                    {"~T~emplate", C_HELP_TEMPLATE, -1, false}, SEP, {"~A~bout WordPerfect...", C_ABOUT, -1, false}}},
    };
    return m;
}
const std::vector<PMenu>& subs51() {
    static const std::vector<PMenu> m = {
        {"Text In", {{"~D~OS Text (CR/LF to [HRt])", C_TI_DOS, -1, false},
                     {"DOS Text (CR/LF to [~S~Rt])", C_TI_SRT, -1, false}, {"~U~TF-8 Text", C_TI_UTF8, -1, false},
                     {"Spreads~h~eet", C_NA, -1, false}}},
        {"Text Out", {{"~D~OS Text", C_TO_DOS, -1, false}, {"~G~eneric", C_TO_GEN, -1, false},
                      {"~R~TF", C_TO_RTF, -1, false}, {"Word D~O~CX", C_TO_DOCX, -1, false},
                      {"~P~DF", C_TO_PDF, -1, false}, {"WordPerfect ~5~.0", C_NA, -1, false},
                      {"WordPerfect ~4~.2", C_NA, -1, false}}},
        {"Password", {{"~A~dd/Change", C_NA, -1, false}, {"~R~emove", C_NA, -1, false}}},
        {"Setup", {{"~M~ouse", C_SET_MOUSE, -1, false}, {"~D~isplay", C_SET_DISPLAY, -1, false},
                   {"~E~nvironment", C_SET_ENV, -1, false}, {"~I~nitial Settings", C_SET_INIT, -1, false},
                   {"~K~eyboard Layout", C_SET_KBD, -1, false}, {"~L~ocation of Files", C_SET_LOC, -1, false}}},
        {"Select", {{"~S~entence", C_SEL_SENT, -1, false}, {"~P~aragraph", C_SEL_PARA, -1, false},
                    {"P~a~ge", C_SEL_PAGE, -1, false}, {"~T~abular Column", C_NA, -1, true},
                    {"~R~ectangle", C_NA, -1, true}, {"~A~ll", C_NA, -1, false}}},
        {"Comment", {{"~C~reate", C_CMT_CREATE, -1, false}, {"~E~dit", C_CMT_EDIT, -1, false},
                     {"Con~v~ert to Text", C_CMT_CONVERT, -1, false}}},
        {"Convert Case", {{"To ~U~pper", C_CASE_UP, -1, true}, {"To ~L~ower", C_CASE_LOW, -1, true}}},
        {"Extended", {{"~F~orward", C_S_FWD, -1, false}, {"~B~ackward", C_S_BACK, -1, false},
                      {"~N~ext", C_S_NEXT, -1, false}, {"~P~revious", C_S_PREV, -1, false},
                      {"~R~eplace", C_S_REPL, -1, false}}},
        {"Columns", {{"~O~n", C_COL_ON, -1, false}, {"O~f~f", C_COL_OFF, -1, false}, {"~D~efine", C_COL_DEF, -1, false}}},
        {"Tables", {{"~C~reate", C_TBL_CREATE, -1, false}, {"~E~dit", C_TBL_EDIT, -1, false}}},
        {"Math", {{"~O~n", C_NA, -1, false}, {"O~f~f", C_NA, -1, false}, {"~D~efine", C_NA, -1, false},
                  {"~C~alculate", C_NA, -1, false}}},
        {"Footnote", {{"~C~reate", C_FN_CREATE, -1, false}, {"~E~dit", C_FN_EDIT, -1, false},
                      {"~N~ew Number", C_FN_NEWNUM, -1, false}, {"~O~ptions", C_FN_OPT, -1, false}}},
        {"Endnote", {{"~C~reate", C_NA, -1, false}, {"~E~dit", C_NA, -1, false},
                     {"~N~ew Number", C_NA, -1, false}, {"~O~ptions", C_NA, -1, false},
                     {"~P~lacement", C_NA, -1, false}}},
        {"Justify", {{"~L~eft", C_J_LEFT, -1, false}, {"~C~enter", C_J_CENTER, -1, false},
                     {"~R~ight", C_J_RIGHT, -1, false}, {"~F~ull", C_J_FULL, -1, false}}},
        {"Align", {{"~I~ndent ->", C_A_INDENT, -1, false}, {"I~n~dent -><-", C_A_INDENT2, -1, false},
                   {"~M~argin Rel <-", C_NA, -1, false}, {"~C~enter", C_A_CENTER, -1, false},
                   {"~F~lush Right", C_A_FLUSH, -1, false}, {"~T~ab Align", C_NA, -1, false},
                   {"~H~ard Page", C_A_HPG, -1, false}}},
        {"Cross-Reference", {{"~R~eference", C_NA, -1, false}, {"~T~arget", C_NA, -1, false},
                             {"~B~oth", C_NA, -1, false}}},
        {"Table of Authorities", {{"~M~ark Full", C_NA, -1, true}, {"~E~dit Full", C_NA, -1, false}}},
        {"Master Documents", {{"~E~xpand", C_NA, -1, false}, {"~C~ondense", C_NA, -1, false}}},
        {"Document Compare", {{"~A~dd Markings", C_CMP_ADD, -1, false}, {"~R~emove Markings", C_CMP_REMOVE, -1, false}}},
        {"Macro", {{"~D~efine", C_MACRO_DEF, -1, false}, {"~E~xecute", C_MACRO_EXEC, -1, false}}},
        {"Outline", {{"~O~n", C_OUT_ON, -1, false}, {"O~f~f", C_OUT_OFF, -1, false}, {"~M~ove Family", C_OUT_MOVE, -1, false},
                     {"~C~opy Family", C_OUT_COPY, -1, false}, {"~D~elete Family", C_OUT_DELETE, -1, false}}},
        {"Merge Codes", {{"~F~ield", C_MC_FIELD, -1, false}, {"~E~nd Record", C_MC_ENDREC, -1, false},
                         {"~I~nput", C_MC_INPUT, -1, false}, {"~P~age Off", C_MC_PAGEOFF, -1, false},
                         {"~N~ext Record", C_MC_NEXT, -1, false}, {"~M~ore", C_MC_MORE, -1, false}}},
        {"Appearance", {{"~B~old", C_F_BOLD, -1, false}, {"~U~nderline", C_F_UNDER, -1, false},
                        {"~D~bl Underline", C_NA, -1, false}, {"~I~talics", C_F_ITALIC, -1, false},
                        {"~O~utline", C_NA, -1, false}, {"Sh~a~dow", C_NA, -1, false},
                        {"Small ~C~ap", C_NA, -1, false}, {"~R~edline", C_F_REDLN, -1, false},
                        {"~S~trikeout", C_F_STKOUT, -1, false}}},
        {"Box", {{"~C~reate", C_NA, -1, false}, {"~E~dit", C_NA, -1, false}, {"~N~ew Number", C_NA, -1, false},
                 {"~O~ptions", C_NA, -1, false}}},
    };
    return m;
}
char hotOf51(const char* s) {
    const char* t = strchr(s, '~');
    return t ? (char)toupper((unsigned char)t[1]) : 0;
}
int plainLen(const char* s) {
    int n = 0;
    for (; *s; ++s) if (*s != '~') ++n;
    return n;
}

// measurements: 5.1 shows inches (") by default
std::u32string fmtNum(double v) {
    char b[32];
    snprintf(b, sizeof b, "%.2f", v + (v >= 0 ? 0.0001 : -0.0001));
    std::string s = b;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    if (s == "-0") s = "0";
    return U(s.c_str());
}
// horiz: true for widths (u = columns at 10 cpi), false for heights (u = lines at 6 lpi)
std::u32string fmtMeas(double inches, char unit, bool horiz) {
    switch (unit) {
        case 'c': return fmtNum(inches * 2.54) + U("c");
        case 'p': return fmtNum(inches * 72) + U("p");
        case 'w': return fmtNum(inches * 1200) + U("w");
        case 'i': return fmtNum(inches) + U("i");
        case 'u': return fmtNum(inches * (horiz ? 10 : 6)) + U("u");
        default: return fmtNum(inches) + U("\"");
    }
}
bool parseMeas(const std::u32string& in, char unit, bool horiz, double& out) {
    std::string s = toUtf8(in);
    char* end = nullptr;
    double v = strtod(s.c_str(), &end);
    if (end == s.c_str()) return false;
    while (*end == ' ') ++end;
    char u = *end ? (char)tolower((unsigned char)*end) : unit;
    switch (u) {
        case 'c': out = v / 2.54; break;
        case 'p': out = v / 72; break;
        case 'w': out = v / 1200; break;
        case 'u': out = v / (horiz ? 10.0 : 6.0); break;
        default: out = v; break;
    }
    return out >= 0;
}

std::u32string upper(const std::wstring& w) {
    std::wstring u = w;
    for (auto& c : u) c = (wchar_t)towupper(c);
    return fromW(u);
}

std::u32string padTo(std::u32string s, int n) {
    if ((int)s.size() < n) s.append(n - s.size(), U' ');
    return s;
}

std::u32string commas(unsigned long long v) {
    std::string s = std::to_string(v), o;
    int k = 0;
    for (int i = (int)s.size() - 1; i >= 0; --i) {
        o.insert(o.begin(), s[i]);
        if (++k % 3 == 0 && i > 0) o.insert(o.begin(), ',');
    }
    return U(o.c_str());
}

// ----------------------------------------------------------------- prompt
struct Prompt {
    enum Type { NONE, TEXT, YESNO, MENU, REPEAT } type = NONE;
    std::u32string label, input;
    int icur = 0;
    bool yesDefault = false;
    bool fresh = true;  // first keystroke replaces default text
    std::function<void(const std::u32string&)> onText;
    std::function<void(bool)> onYes;
    std::function<void(char32_t)> onMenu;
    std::function<void()> onCancel;
    std::function<void(int)> onArrow;  // up/down while in TEXT prompt
    std::u32string hint;                // 5.1: shown at the right, e.g. "(Text was not modified)"
    std::u32string hotKeys, hotFor;     // 5.1: bold mnemonic letter -> menu choice
    bool yn51 = false;                  // 5.1 "Yes (No)" style
    bool zeroOk = false;                // MENU: 0 is a choice too (not just "cancel")
    std::function<void(char32_t)> onAlt;  // TEXT: an Alt-letter answers the prompt (macro names)
};

class WPTheme : public Theme {
public:
    explicit WPTheme(App& a, bool five1 = false, bool six0 = false) : A(a), v51(five1 || six0), v60(six0) {
        if (v51) load51();
        showComments = A.opt("wp.comments", 1) != 0;
    }
    const wchar_t* name() const override { return v60 ? L"WordPerfect 6.0" : v51 ? L"WordPerfect 5.1" : L"WordPerfect 4.2"; }
    // the pull-down menus of this version
    const std::vector<PMenu>& bar51() const { return v60 ? barMenus60() : barMenus51(); }

    bool requestClose() override {
        bool dirty = false;
        for (auto& e : A.eds) dirty = dirty || e->doc->dirty;
        if (!dirty) return true;
        // find a modified document and run the F7 exit sequence on it
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (A.eds[i]->doc->dirty) { A.selectDoc(i); break; }
        mode = M_EDIT;
        msg.clear();
        exitSeq();
        return false;
    }

    bool idle() const override {
        return mode == M_EDIT && pr.type == Prompt::NONE && !movePending && !homeCount && !barOn && !familyMove;
    }

    void onDiskChanged(int i) override {
        Editor& e = *A.eds[i];
        std::u32string name = upper(fileNameOf(e.doc->path));
        A.ignoreDiskChange(e);  // ask once per change
        std::string label = e.doc->dirty ? " changed on disk! Drop your edits? " : " changed on disk: ";
        pr = Prompt{};
        pr.type = Prompt::MENU;
        pr.label = name + U(label.c_str()) + U("1 Reload; 2 Follow (tail); 0 Keep mine: ");
        pr.onMenu = [this, i](char32_t c) {
            if (i >= (int)A.eds.size()) return;
            Editor& e = *A.eds[i];
            std::wstring err;
            if (c == U'1') {
                if (!A.reload(e, ENC_AUTO, err)) sayErr(err);
                else msg = U("Reloaded ") + upper(e.doc->path);
            } else if (c == U'2') {
                e.doc->dirty = false;
                A.setFollow(e, true);
                msg = U("Following ") + upper(e.doc->path) + U(" - Ctrl-F5, 9 stops");
            }
        };
    }

    void onActivate() override {
        for (auto& e : A.eds) {
            e->autoIndent = false;
            e->enterEndsFormat = true;
        }
        reveal = false;
        mode = M_EDIT;
        noteEd.reset();
        noteKind = NK_FOOT;
        familyMove = false;
        pr = Prompt{};
        barOn = false;
        forms.clear();
    }

    // ============================================================ drawing
    void draw(Screen& s) override {
        if (v51) {
            draw51(s);
            return;
        }
        const Scheme& C = sch();
        if (!A.notice.empty()) {
            msg = A.notice;
            A.notice.clear();
        }
        s.clear(C.text);
        s.curOn = false;
        switch (mode) {
            case M_HELP: drawHelp(s); return;
            case M_LIST: drawList(s); return;
            case M_LOOK: drawLook(s); return;
            case M_GSTATS: drawGStats(s); return;
            case M_NOTE: drawNote(s); return;
            case M_TABS: drawTabs(s); return;
            case M_TBL: drawTbl(s); return;
            case M_FORM: drawForm(s); return;
            default: break;
        }
        int textRows = s.h - 1;
        if (reveal || mode == M_SPELL) textRows = (s.h - 2) / 2;
        if (mode == M_THES) textRows = std::max(4, s.h / 3);
        if (mode == M_GRAM) textRows = std::max(4, s.h / 2);
        drawText(s, 0, textRows);
        if (mode == M_THES) {
            drawThes(s, textRows);
            return;
        }
        if (mode == M_GRAM) {
            drawGram(s, textRows);
            return;
        }
        if (mode == M_SPELL) {
            drawSpell(s, textRows);
            return;
        }
        drawStatus(s, textRows < s.h - 1 ? textRows : s.h - 1);
        if (reveal) drawReveal(s, textRows + 1);
    }

    // ============================================================ input
    void onKey(const Key& k0) override {
        eatChar = false;
        Key k = k0;
        if (v51 && key51(k)) return;
        if (!msg.empty() && mode != M_GSTATS) msg.clear();
        if (pr.type != Prompt::NONE) {
            promptKey(k);
            return;
        }
        if (familyMove && mode == M_EDIT) {
            familyKey(k);
            return;
        }
        switch (mode) {
            case M_FORM: formKey(k); return;
            case M_HELP: helpKey(k); return;
            case M_LIST: listKey(k); return;
            case M_LOOK: mode = M_LIST; eatChar = true; return;
            case M_SPELL: spellKey(k); return;
            case M_THES: thesKey(k); return;
            case M_GRAM: gramKey(k); return;
            case M_GSTATS: gstatsDone(); eatChar = true; return;
            case M_NOTE: noteKey(k); return;
            case M_TABS: tabKey(k); return;
            case M_TBL: tblKey(k); return;
            default: break;
        }
        editKey(k);
    }

    void onChar(char32_t c) override {
        if (eatChar) {  // the key that produced this char already dismissed a screen
            eatChar = false;
            return;
        }
        if (v51 && barOn) {
            menuChar51(c);
            return;
        }
        if (pr.type != Prompt::NONE) {
            promptChar(c);
            return;
        }
        switch (mode) {
            case M_FORM: formChar(c); return;
            case M_HELP: helpChar(c); return;
            case M_LIST: listChar(c); return;
            case M_LOOK: mode = M_LIST; return;
            case M_SPELL: spellChar(c); return;
            case M_THES: thesChar(c); return;
            case M_GRAM: gramChar(c); return;
            case M_GSTATS: gstatsDone(); return;
            case M_TABS: tabChar(c); return;
            case M_TBL: tblChar(c); return;
            default: break;
        }
        if (homeCount) homeCount = 0;
        E().typeChar(c);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (v51) {
            mouse51(x, y, ev);
            return;
        }
        if (mode != M_EDIT || pr.type != Prompt::NONE) return;
        Editor& e = E();
        int textRows = reveal ? (lastH - 2) / 2 : lastH - 1;
        if (y >= textRows) return;
        if (ev == ME_DOWN || (ev == ME_MOVE && dragging)) {
            e.ensureLayout();
            int line = e.top + y;
            Pos p = e.lay.posAt(*e.doc, line, x + e.leftCol);
            if (ev == ME_DOWN) {
                if (e.selOn && e.selSticky) e.endSel();
                e.moveTo(p, false);
                dragging = true;
            } else {
                if (!e.selOn) e.startSel(true);
                e.moveTo(p, true);
            }
        } else if (ev == ME_UP) {
            dragging = false;
        } else if (ev == ME_DBL) {
            e.wordLeft(false);
        }
    }

    void onWheel(int lines) override {
        if (mode == M_LIST) {
            listSel = std::clamp(listSel + lines * 2, 0, std::max(0, (int)entries.size() - 1));
            return;
        }
        Editor& e = E();
        e.ensureLayout();
        e.top = std::clamp(e.top + lines, 0, std::max(0, (int)e.lay.lines.size() - 1));
        int rows = lastH - 1;
        int li = e.lay.lineOf(e.cur);
        if (li < e.top) e.moveTo(e.lay.posAt(*e.doc, e.top, e.curCol()), e.selSticky && e.selOn, true);
        else if (li >= e.top + rows) e.moveTo(e.lay.posAt(*e.doc, e.top + rows - 1, e.curCol()), e.selSticky && e.selOn, true);
        noScroll = true;
    }

private:
    App& A;
    enum Mode { M_EDIT, M_HELP, M_LIST, M_LOOK, M_SPELL, M_THES, M_GRAM, M_GSTATS, M_FORM, M_NOTE, M_TABS, M_TBL } mode = M_EDIT;
    const bool v51;  // WordPerfect 5.1 look (and 6.0, which builds on it)
    const bool v60;  // WordPerfect 6.0: the menu bar, button bar and ribbon, CUA keys
    bool reveal = false;
    Prompt pr;
    std::u32string msg;
    int homeCount = 0;
    bool movePending = false;  // Ctrl-F4 cut/copy waiting for Enter
    bool eatChar = false;
    bool dragging = false;
    bool noScroll = false;
    int lastH = 25, lastW = 80;
    int dateFmt = 1;
    // help
    int helpPage = 0;  // 0 intro, 1 template, 2 letter list, 3 key info
    char32_t helpLetter = 0;
    int helpKeyN = 0;
    // list files
    std::wstring listDirPath, listPat;
    std::vector<DirEntry> entries;
    int listSel = 0, listTop = 0;
    std::vector<std::u32string> lookLines;
    std::wstring lookName;
    // spell
    struct SpellState {
        int para = 0, endPara = 0, from = 0;
        std::vector<SpellErr> errs;
        size_t idx = 0;
        std::vector<std::u32string> sugg;
        int words = 0;
    } sp;

    Editor& E() { return (mode == M_NOTE && noteEd) ? *noteEd : A.ed(); }
    const Scheme& sch() const {
        if (v51) return kSchemes51[std::clamp(c51, 0, kNumSchemes51 - 1)];
        return kSchemes[std::clamp(A.set.wpColors, 0, kNumSchemes - 1)];
    }

    void setLayout(Editor& e) {
        e.enterEndsFormat = true;
        e.autoIndent = false;
        e.lp.width = e.doc->set.width();
        e.lp.tab = e.doc->set.tab;
        e.lp.wrap = true;
        e.lp.linesPerPage = e.doc->set.linesPerPage;
        e.lp.showPageLines = true;
    }

    uint8_t attrFor(uint8_t a) const {
        const Scheme& C = sch();
        uint8_t at = C.text;
        if ((a & A_BOLD) && (a & A_UNDER)) at = C.boldUnder;
        else if (a & A_BOLD) at = C.bold;
        else if (a & A_UNDER) at = C.under;
        else if (a & A_ITALIC) at = C.italic;
        if (a & (A_INS | A_DEL)) at = revAttr(a, at);
        return at;
    }
    uint8_t fxFor(uint8_t a) const { return (sch().realUnderline && (a & A_UNDER)) ? FX_UNDER : 0; }

    // the "superscript" attribute colour of the 5.1 screen (footnote reference numbers)
    uint8_t supAttr() const {
        const Scheme& C = sch();
        if (C.realUnderline) return C.bold;  // monochrome-style schemes
        uint8_t bg = (uint8_t)(C.text >> 4);
        return AT(bg == MAGENTA ? WHITE : LIGHTMAGENTA, bg);
    }

    // x0: screen column of text column 0; curCell: table editor highlight (paragraphs of one cell)
    void drawText(Screen& s, int y0, int rows, int x0 = 0) {
        lastH = s.h;
        lastW = s.w;
        Editor& e = E();
        setLayout(e);
        e.ensureLayout();
        if (!noScroll) e.scrollToCursor(rows, s.w - x0);
        noScroll = false;
        const Scheme& C = sch();
        Pos a, b;
        bool sel = e.hasSel();
        if (sel) e.selRange(a, b);
        int cp0 = -1, cp1 = -1, cellW = 0;  // table editor: the current cell
        if (mode == M_TBL) tblCell(e, cp0, cp1, cellW);
        std::vector<RowCell> cells;
        std::vector<LSeg> ps;
        std::vector<SpellErr> spErr;
        int spPara = -1;
        for (int r = 0; r < rows; ++r) {
            int li = e.top + r;
            if (li >= (int)e.lay.lines.size()) break;
            const VLine& v = e.lay.lines[li];
            int y = y0 + r;
            if (v.kind == LK_SOFTPAGE) {
                s.fill(x0, y, s.w - x0, 1, U'-', C.text);
                continue;
            }
            if (v.kind == LK_HARDPAGE) {
                s.fill(x0, y, s.w - x0, 1, 0x2550, C.text);
                continue;
            }
            e.lay.rowCells(*e.doc, li, cells);
            for (int x = 0; x < (int)cells.size(); ++x) {
                const RowCell& c = cells[x];
                int sx = x0 + x - e.leftCol;
                if (sx < x0 || sx >= s.w || c.kind == RC_EMPTY) continue;
                if (c.kind == RC_BORDER) {
                    s.put(sx, y, c.ch, C.text);
                    continue;
                }
                bool inSel = sel && Pos{c.p, c.o} >= a && Pos{c.p, c.o} < b;
                uint8_t at = inSel ? C.block : attrFor(c.a);
                uint8_t fx = inSel ? 0 : fxFor(c.a);
                if (c.kind == RC_NOTE && !inSel) at = v51 ? supAttr() : at;
                fx = (c.kind == RC_TEXT && c.ch != U' ') || c.kind == RC_NOTE ? fx : 0;
                char32_t ch = c.ch;
                if (c.kind == RC_COMMENT) {  // comment anchor
                    ch = COMMENT_GLYPH;
                    if (!inSel) at = commentAttr(C.text);
                } else if (c.kind == RC_TEXT && isField(ch)) {  // ^B in a header or footer
                    ch = ch == FIELD_PAGE ? U'B' : U'#';
                    if (!inSel) at = C.codeCur;
                } else if (c.a & (A_INS | A_DEL)) {  // redline / strikeout
                    if (!inSel) at = revAttr(c.a, at);
                    fx |= revisionFx(c.a);
                }
                if (c.kind == RC_TEXT && !inSel) {  // spell as you type
                    if (spPara != c.p) {
                        spPara = c.p;
                        const std::vector<SpellErr>* se = A.spellLive(*e.doc, c.p);
                        if (se) spErr = *se;
                        else spErr.clear();
                    }
                    for (const SpellErr& er : spErr)
                        if (c.o >= er.start && c.o < er.start + er.len) {
                            fx |= FX_WAVY;
                            break;
                        }
                }
                if (!inSel && e.lockFrom >= 0 && c.p >= e.lockFrom) at = quoteDim(at);  // a reply's quoted thread
                s.put(sx, y, ch, at, fx);
            }
            if (v.kind != LK_TEXT) continue;
            e.lay.pieces(li, ps);
            for (const LSeg& sg : ps) {
                if (cp0 >= 0 && sg.p >= cp0 && sg.p <= cp1)  // table editor: the whole cell in reverse
                    for (int x = sg.x0; x < sg.x0 + cellW; ++x) {
                        int sx = x0 + x - e.leftCol;
                        if (sx < x0 || sx >= s.w) continue;
                        Cell& cc = s.c[(size_t)y * s.w + sx];
                        cc.at = C.block;
                        cc.fx = 0;
                    }
                if (v51 && hrtChar != U' ' && sg.lastOfPara) {
                    const Para& P = e.doc->paras[sg.p];
                    int col = sg.col0 - sg.x0;
                    for (int i = sg.s; i < sg.e && i < (int)P.t.size(); ++i) col = e.lay.advanceAt(*e.doc, P, i, col);
                    int sx = x0 + sg.x0 + col - e.leftCol;
                    if (sx >= x0 && sx < s.w) s.put(sx, y, hrtChar, C.text);
                }
            }
        }
        if (pr.type == Prompt::NONE && (mode == M_EDIT || mode == M_NOTE) && !barOn) {
            int li = e.lay.lineOf(e.cur);
            s.curX = x0 + e.lay.colOf(*e.doc, e.cur) - e.leftCol;
            s.curY = y0 + li - e.top;
            s.curOn = s.curY >= y0 && s.curY < y0 + rows;
            s.curBlock = false;
        }
        if (mode == M_EDIT && showComments && !barOn) drawCommentBox(s, e, y0, rows, x0);
    }

    // redline / strikeout colours that fit the colour scheme
    uint8_t revAttr(uint8_t a, uint8_t base) const {
        const Scheme& C = sch();
        if (C.realUnderline) return (a & A_DEL) ? C.text : C.bold;  // monochrome, green, amber
        uint8_t bg = (uint8_t)(C.text >> 4);
        uint8_t ins = AT(bg == RED ? YELLOW : LIGHTRED, bg);
        uint8_t del = AT(bg == MAGENTA ? WHITE : LIGHTMAGENTA, bg);
        return revisionAttr(a, base, ins, del);
    }

    // WordPerfect shows a document comment as a double-line box in the text; RetroWrite draws
    // it under the line with the comment's anchor when the cursor is on it
    void drawCommentBox(Screen& s, Editor& e, int y0, int rows, int x0) {
        int id = e.commentAt();
        if (!id) return;
        auto it = e.doc->comments.find(id);
        if (it == e.doc->comments.end()) return;
        int w = std::min(s.w - x0 - 2, std::max(30, e.lp.width + 2));
        if (w < 12) return;
        std::vector<std::u32string> lines;
        for (const Para& P : it->second.text) {
            std::u32string t;
            for (const Ch& c : P.t) t += isSpecialChar(c.c) ? U' ' : c.c == U'\t' ? U' ' : (char32_t)c.c;
            while ((int)t.size() > w - 4) {
                size_t cut = t.rfind(U' ', w - 4);
                if (cut == std::u32string::npos || cut == 0) cut = w - 4;
                lines.push_back(t.substr(0, cut));
                t = t.substr(cut);
                while (!t.empty() && t[0] == U' ') t.erase(0, 1);
            }
            lines.push_back(t);
        }
        if (lines.size() > 6) lines.resize(6);
        int h = (int)lines.size() + 2;
        int cy = y0 + e.lay.lineOf(e.cur) - e.top;
        int by = cy + 1;
        if (by + h > y0 + rows) by = cy - h;
        if (by < y0) return;
        const Scheme& C = sch();
        uint8_t at = C.text;
        s.fill(x0, by, w, h, U' ', at);
        s.box(x0, by, w, h, at, true);
        std::u32string who = it->second.author.empty() ? U("") : U(" ") + it->second.initials + U(" ");
        if (!who.empty() && (int)who.size() < w - 4) s.text(x0 + w - 2 - (int)who.size(), by, who, at);
        for (size_t i = 0; i < lines.size(); ++i) s.text(x0 + 2, by + 1 + (int)i, lines[i], at, w - 4);
    }

    void drawStatus(Screen& s, int y) {
        if (v51) {
            drawStatus51(s, y);
            return;
        }
        const Scheme& C = sch();
        Editor& e = E();
        s.fill(0, y, s.w, 1, U' ', C.text);
        if (pr.type != Prompt::NONE) {
            int x = s.text(0, y, pr.label, C.text);
            if (pr.type == Prompt::TEXT || pr.type == Prompt::REPEAT) {
                s.text(x, y, pr.input, C.text, s.w - x);
                s.curX = x + pr.icur;
                s.curY = y;
                s.curOn = true;
                s.curBlock = false;
            } else if (pr.type == Prompt::YESNO) {
                s.put(x, y, pr.yesDefault ? U'Y' : U'N', C.text);
                s.curX = x;
                s.curY = y;
                s.curOn = true;
            } else {
                s.put(x, y, U'0', C.text);
                s.curX = x;
                s.curY = y;
                s.curOn = true;
            }
            return;
        }
        std::u32string left;
        if (!msg.empty()) left = msg;
        else if (e.selOn && e.selSticky) left = U("Block on");
        else if (e.overwrite) left = U("Typeover");
        else if (movePending) left = U("Move cursor; press Enter to retrieve.");
        else if (mode == M_NOTE) left = U("Press EXIT when done");
        else if (!indicators().empty()) left = indicators();
        else if (!e.doc->path.empty()) {
            left = upper(e.doc->path);
            if (e.doc->fmt == FMT_TXT || e.doc->follow) left += U("  ") + A.encLabel(e);
        }
        e.ensureLayout();
        const VLine& v = e.lay.lines[e.lay.lineOf(e.cur)];
        int pos = e.doc->set.marginL + e.lay.colOf(*e.doc, e.cur);
        std::u32string right = U("Doc ") + itou(e.doc->number) + U(" Pg ") + itou(v.page) + U(" Ln ") +
                               itou(v.lineInPage) + U(A.capsLock() ? " POS " : " Pos ");
        std::u32string num = itou(pos);
        int rx = s.w - (int)(right.size() + num.size()) - 1;
        if (rx < 0) rx = 0;
        s.text(0, y, left, C.text, std::max(0, rx - 1));
        int x = rx + s.text(rx, y, right, C.text);
        uint8_t ta = e.typingAttr;
        s.text(x, y, num, ta ? attrFor(ta) : C.text);
        if (fxFor(ta))
            for (size_t i = 0; i < num.size(); ++i) s.c[(size_t)y * s.w + x + i].fx = FX_UNDER;
    }

    // ---------------------------------------------------- reveal codes
    struct Tok {
        std::u32string s;
        bool code;
        Pos pos;  // position of the char (for text) or where the code sits
        bool brk = false;  // the reveal line ends after this token
    };

    static std::u32string roman(int n) {
        static const int v[] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
        static const char* r[] = {"M", "CM", "D", "CD", "C", "XC", "L", "XL", "X", "IX", "V", "IV", "I"};
        std::string o;
        for (int i = 0; i < 13; ++i)
            while (n >= v[i]) { o += r[i]; n -= v[i]; }
        return U(o.c_str());
    }
    static char32_t kindLetter(uint8_t k) { return k == TAB_RIGHT ? U'R' : k == TAB_CENTER ? U'C' : k == TAB_DECIMAL ? U'D' : U'L'; }
    // [Tab Set] code for a paragraph's tab stops (nullptr = evenly spaced)
    std::u32string tabSetCode(Editor& e, const std::vector<TabStop>* ts) {
        std::u32string o;
        if (v51) {
            if (!ts || ts->empty()) return U("[Tab Set:Rel; -1\",every ") + fmtMeas(e.doc->set.tab / 10.0, unitE, true) + U("]");
            o = U("[Tab Set:Rel; ");
            for (size_t i = 0; i < ts->size(); ++i) {
                const TabStop& t = (*ts)[i];
                if (i) o += U(",");
                if (t.pos > 0) o += U("+");
                o += fmtMeas(t.pos / 10.0, unitE, true);
                if (t.kind != TAB_LEFT) o += kindLetter(t.kind);
            }
        } else {
            if (!ts || ts->empty()) return U("[Tab Set:every ") + itou(e.doc->set.tab) + U("]");
            o = U("[Tab Set:");
            for (size_t i = 0; i < ts->size(); ++i) {
                const TabStop& t = (*ts)[i];
                if (i) o += U(",");
                o += itou(e.doc->set.marginL + t.pos);
                if (t.kind != TAB_LEFT) o += kindLetter(t.kind);
            }
        }
        if (o.size() > 60) o = o.substr(0, 56) + U("...");
        return o + U("]");
    }
    // kind of the tab stop the tab at P.t[i] goes to
    uint8_t tabKindAt(Editor& e, int p, int i) {
        const Para& P = e.doc->paras[p];
        const std::vector<TabStop>* ts = e.doc->tabsOf(P);
        if (!ts || ts->empty()) return TAB_LEFT;
        Pos at{p, i};
        LSeg sg;
        int x0 = e.lay.segOf(e.lay.lineOf(at), at, sg) ? sg.x0 : 0;
        int col = e.lay.colOf(*e.doc, at) - x0;
        for (const TabStop& t : *ts)
            if (t.pos > col) return t.kind;
        return TAB_LEFT;
    }
    // newspaper column width (as the layout computes it) and the [Col Def] code
    int colWidth(Editor& e, int n) { return Layout::columnWidth(e.lp.width, std::max(1, n)); }
    std::u32string colDefCode(Editor& e, int n) {
        if (!v51) return U("[Col Def:") + itou(n) + U("]");
        std::u32string o = U("[Col Def:Newspaper;") + itou(n);
        int w = colWidth(e, n);
        for (int c = 0; c < n; ++c) {
            int l = e.doc->set.marginL + c * (w + 3);
            o += U(";") + fmtMeas(l / 10.0, unitE, true) + U(",") + fmtMeas((l + w) / 10.0, unitE, true);
        }
        if (o.size() > 60) o = o.substr(0, 56) + U("...");
        return o + U("]");
    }
    // table number (I, II, ...) of the table paragraph p is in
    int tableOrdinal(Editor& e, int p) {
        int n = 0;
        for (int q = 0; q <= p && q < (int)e.doc->paras.size(); ++q)
            if (e.doc->paras[q].table && (q == 0 || e.doc->paras[q - 1].table != e.doc->paras[q].table)) ++n;
        return std::max(1, n);
    }
    std::u32string noteText(Editor& e, int id, size_t maxLen) {
        std::u32string t;
        auto it = e.doc->notes.find(id);
        if (it != e.doc->notes.end())
            for (size_t k = 0; k < it->second.size(); ++k) {
                if (k) t += U' ';
                for (const Ch& c : it->second[k].t) t += c.c == U'\t' ? U' ' : (char32_t)c.c;
            }
        if (t.size() > maxLen) t = t.substr(0, maxLen);
        return t;
    }

    static const char* pgPosName(int pos) {
        static const char* n[] = {"None", "Top Left", "Top Center", "Top Right", "Alternating Top",
                                  "Bottom Left", "Bottom Center", "Bottom Right", "Alternating Bottom"};
        return n[std::clamp(pos, 0, 8)];
    }
    // a page number as the document's numbering style shows it (1, i, I)
    static std::u32string pgNumText(int n, int fmt) {
        if (fmt == 0 || n < 1) return itou(n);
        std::u32string r = roman(n);
        if (fmt == 1)
            for (auto& c : r) c = c - U'A' + U'a';
        return r;
    }
    // header / footer text for codes and menus: paragraphs joined, ^B for the page number
    static std::u32string hfText(const std::vector<Para>& ps, size_t maxLen) {
        std::u32string t;
        for (size_t k = 0; k < ps.size(); ++k) {
            if (k) t += U(" ");
            for (const Ch& c : ps[k].t)
                t += c.c == FIELD_PAGE ? U("^B") : c.c == FIELD_PAGES ? U("#") : c.c == U'\t' ? U(" ")
                                                                           : std::u32string(1, (char32_t)c.c);
        }
        if (t.size() > maxLen) t = t.substr(0, maxLen) + U("...");
        return t;
    }
    // the codes WordPerfect would have at the top of the document for its page settings
    std::vector<std::u32string> docCodes(Editor& e) {
        std::vector<std::u32string> v;
        const DocSettings& d = e.doc->set;
        if (d.trackChanges) v.push_back(U(v51 ? "[Redline Method:Track Changes]" : "[Redline:On]"));
        if (v51) {
            if (!d.header.empty()) v.push_back(U("[Header A:Every page;") + hfText(d.header, 30) + U("]"));
            if (!d.footer.empty()) v.push_back(U("[Footer A:Every page;") + hfText(d.footer, 30) + U("]"));
            if (d.pageNumPos) v.push_back(U("[Pg Numbering:") + U(pgPosName(d.pageNumPos)) + U("]"));
            if (d.pageNumStart != 1 || d.pageNumFmt) v.push_back(U("[Pg Num:") + pgNumText(d.pageNumStart, d.pageNumFmt) + U("]"));
            if (d.hfSkipFirst) {
                std::u32string sp;
                if (d.pageNumPos) sp += U("PgNum,");
                if (!d.header.empty()) sp += U("HA,");
                if (!d.footer.empty()) sp += U("FA,");
                if (!sp.empty()) sp.pop_back();
                else sp = U("PgNum,HA,HB,FA,FB");
                v.push_back(U("[Suppress:") + sp + U("]"));
            }
        } else {
            if (!d.header.empty()) v.push_back(U("[Hdr/Ftr:1,1;") + hfText(d.header, 30) + U("]"));
            if (!d.footer.empty()) v.push_back(U("[Hdr/Ftr:3,1;") + hfText(d.footer, 30) + U("]"));
            if (d.pageNumPos) v.push_back(U("[Pos Pg#:") + itou(d.pageNumPos) + U("]"));
            if (d.pageNumStart != 1 || d.pageNumFmt) v.push_back(U("[Pg#:") + pgNumText(d.pageNumStart, d.pageNumFmt) + U("]"));
            if (d.hfSkipFirst) v.push_back(U("[Suppress:1]"));
        }
        return v;
    }

    void drawReveal(Screen& s, int y0) {
        const Scheme& C = sch();
        Editor& e = E();
        e.ensureLayout();
        // ruler: [ at left margin, ] at right margin, triangles at tab stops
        int width = e.doc->set.width();
        s.fill(0, y0, s.w, 1, 0x2550, C.ruler);
        if (const std::vector<TabStop>* ts = e.tabStops()) {
            for (const TabStop& t : *ts)
                if (t.pos > 0 && t.pos < width)
                    s.put(t.pos - e.leftCol, y0, v51 || t.kind == TAB_LEFT ? (char32_t)0x25B2 : kindLetter(t.kind), C.ruler);
        } else {
            for (int c = e.doc->set.tab; c < width; c += e.doc->set.tab) s.put(c - e.leftCol, y0, 0x25B2, C.ruler);
        }
        s.put(0 - e.leftCol, y0, U'[', C.ruler);
        s.put(width - 1 - e.leftCol, y0, U']', C.ruler);
        int rows = s.h - y0 - 1;
        // tokens for a window of paragraphs around the cursor
        int np = (int)e.doc->paras.size();
        int p0 = std::max(0, e.cur.p - 4), p1 = std::min(np - 1, e.cur.p + 8);
        std::vector<Tok> toks;
        uint8_t prevJust = AL_LEFT;  // 5.1: [Just:] codes where the justification changes
        if (v51)
            for (int q = p0 - 1; q >= 0; --q)
                if (e.doc->paras[q].align == AL_LEFT || e.doc->paras[q].align == AL_JUSTIFY) {
                    prevJust = e.doc->paras[q].align;
                    break;
                }
        if (v51 && p0 == 0) {  // document format codes at the top
            const DocSettings& d = e.doc->set;
            if (d.marginL != 10 || d.marginR != 74)
                toks.push_back({U("[L/R Mar:") + fmtMeas(d.marginL / 10.0, unitE, true) + U(",") +
                                    fmtMeas(8.5 - (d.marginR + 1) / 10.0, unitE, true) + U("]"),
                                true, Pos{0, 0}});
            if (d.tab != 5)
                toks.push_back({U("[Tab Set:Rel; every ") + fmtMeas(d.tab / 10.0, unitE, true) + U("]"), true, Pos{0, 0}});
            if (d.linesPerPage != 54 || topIn != 1.0)
                toks.push_back({U("[T/B Mar:") + fmtMeas(topIn, unitE, false) + U(",") +
                                    fmtMeas(std::max(0.0, 11.0 - topIn - d.linesPerPage / 6.0), unitE, false) + U("]"),
                                true, Pos{0, 0}});
        }
        if (p0 == 0 && mode != M_NOTE)  // headers, footers, page numbering: document settings
            for (const std::u32string& c : docCodes(e)) toks.push_back({c, true, Pos{0, 0}});
        int prevTabSet = p0 > 0 ? e.doc->paras[p0 - 1].tabSet : 0;
        int prevCols = p0 > 0 ? e.doc->paras[p0 - 1].ncols : 0;
        std::vector<LSeg> ps;
        std::vector<int> wraps;
        for (int p = p0; p <= p1; ++p) {
            const Para& P = e.doc->paras[p];
            if (P.pageBefore && p > 0) toks.push_back({U("[HPg]"), true, Pos{p, 0}});
            // tab sets and newspaper columns change between paragraphs
            if (P.tabSet != prevTabSet) toks.push_back({tabSetCode(e, e.doc->tabsOf(P)), true, Pos{p, 0}});
            prevTabSet = P.tabSet;
            int nc = P.ncols >= 2 && !P.table ? P.ncols : 0;
            if (nc != prevCols) {
                if (prevCols) toks.push_back({U("[Col Off]"), true, Pos{p, 0}});
                if (nc) {
                    toks.push_back({colDefCode(e, nc), true, Pos{p, 0}});
                    toks.push_back({U("[Col On]"), true, Pos{p, 0}});
                }
            }
            if (!P.table) prevCols = nc;
            // tables (5.1): [Tbl Def] [Row] [Cell] ... [Tbl Off]
            bool tbl = v51 && P.table, cellEnd = false, tblEnd = false;
            if (tbl) {
                int t0 = p, t1 = p;
                e.doc->tableRange(p, t0, t1);
                if (p == t0) {
                    std::u32string d = U("[Tbl Def:") + roman(tableOrdinal(e, p)) + U(";");
                    if (const TableDef* td = e.doc->tableOf(P)) {
                        d += itou((int)td->widths.size());
                        for (int16_t w : td->widths) d += U(",") + fmtMeas(w / 10.0, unitE, true);
                    }
                    if (d.size() > 60) d = d.substr(0, 56) + U("...");
                    toks.push_back({d + U("]"), true, Pos{p, 0}});
                }
                bool rowStart = p == t0 || e.doc->paras[p - 1].row != P.row;
                bool cellStart = rowStart || e.doc->paras[p - 1].col != P.col;
                if (rowStart) toks.push_back({U("[Row]"), true, Pos{p, 0}});
                if (cellStart) toks.push_back({U("[Cell]"), true, Pos{p, 0}});
                tblEnd = p == t1;
                cellEnd = tblEnd || e.doc->paras[p + 1].row != P.row || e.doc->paras[p + 1].col != P.col;
            }
            // styles (5.1) / paragraph numbers (4.2)
            std::u32string styleName;
            if (P.style && P.style < e.doc->styles.size()) {
                if (v51) {
                    styleName = e.doc->styles[P.style].name;
                    toks.push_back({U("[Style On:") + styleName + U("]"), true, Pos{p, 0}});
                } else if (e.doc->levelOf(P)) {
                    toks.push_back({U("[Par#:") + itou(e.doc->levelOf(P)) + U("]"), true, Pos{p, 0}});
                }
            }
            if (v51) {
                if (P.align == AL_JUSTIFY && prevJust != AL_JUSTIFY) toks.push_back({U("[Just:Full]"), true, Pos{p, 0}});
                if (P.align == AL_LEFT && prevJust == AL_JUSTIFY) toks.push_back({U("[Just:Left]"), true, Pos{p, 0}});
                if (P.align == AL_LEFT || P.align == AL_JUSTIFY) prevJust = P.align;
                if (P.indL && P.indR) toks.push_back({std::u32string(U"[→Indent←]"), true, Pos{p, 0}});
                else if (P.indL) toks.push_back({std::u32string(U"[→Indent]"), true, Pos{p, 0}});
                if (P.align == AL_CENTER) toks.push_back({U("[Center]"), true, Pos{p, 0}});
                if (P.align == AL_RIGHT) toks.push_back({U("[Flsh Rgt]"), true, Pos{p, 0}});
            } else {
                if (P.indL && P.indR) toks.push_back({U("[->Indent<-]"), true, Pos{p, 0}});
                else if (P.indL) toks.push_back({U("[->Indent]"), true, Pos{p, 0}});
                if (P.align == AL_CENTER) toks.push_back({U("[C]"), true, Pos{p, 0}});
                if (P.align == AL_RIGHT) toks.push_back({U("[A]"), true, Pos{p, 0}});
            }
            // where the paragraph's display lines wrap ([SRt])
            wraps.clear();
            int la = e.lay.lineOf(Pos{p, 0}), lb = e.lay.lineOf(Pos{p, (int)P.t.size()});
            if (la > lb) std::swap(la, lb);
            if (P.ncols >= 2) {  // newspaper columns: the paragraph's pieces may sit on any row of the block
                int span = std::max(60, e.lp.linesPerPage + 2);
                la = std::max(0, la - span);
                lb = std::min((int)e.lay.lines.size() - 1, lb + span);
            }
            for (int li = la; li <= lb; ++li) {
                e.lay.pieces(li, ps);
                for (const LSeg& sg : ps)
                    if (sg.p == p && !sg.lastOfPara) wraps.push_back(sg.e);
            }
            uint8_t a = 0;
            for (int i = 0; i <= (int)P.t.size(); ++i) {
                uint8_t na = i < (int)P.t.size() ? P.t[i].a : 0;
                // closing codes, then opening codes
                if ((a & A_DEL) && !(na & A_DEL)) toks.push_back({U(v51 ? "[stkout]" : "[s]"), true, Pos{p, i}});
                if ((a & A_INS) && !(na & A_INS)) toks.push_back({U(v51 ? "[redln]" : "[r]"), true, Pos{p, i}});
                if ((a & A_ITALIC) && !(na & A_ITALIC)) toks.push_back({U(v51 ? "[italc]" : "[i]"), true, Pos{p, i}});
                if ((a & A_UNDER) && !(na & A_UNDER)) toks.push_back({U(v51 ? "[und]" : "[u]"), true, Pos{p, i}});
                if ((a & A_BOLD) && !(na & A_BOLD)) toks.push_back({U(v51 ? "[bold]" : "[b]"), true, Pos{p, i}});
                if (!(a & A_BOLD) && (na & A_BOLD)) toks.push_back({U(v51 ? "[BOLD]" : "[B]"), true, Pos{p, i}});
                if (!(a & A_UNDER) && (na & A_UNDER)) toks.push_back({U(v51 ? "[UND]" : "[U]"), true, Pos{p, i}});
                if (!(a & A_ITALIC) && (na & A_ITALIC)) toks.push_back({U(v51 ? "[ITALC]" : "[I]"), true, Pos{p, i}});
                if (!(a & A_INS) && (na & A_INS)) toks.push_back({U(v51 ? "[REDLN]" : "[RedLn]"), true, Pos{p, i}});
                if (!(a & A_DEL) && (na & A_DEL)) toks.push_back({U(v51 ? "[STKOUT]" : "[StrkOut]"), true, Pos{p, i}});
                a = na;
                if (i == (int)P.t.size()) break;
                char32_t c = P.t[i].c;
                if (c == U'\t') {
                    const char* tc = "[TAB]";
                    if (v51) {
                        uint8_t k = tabKindAt(e, p, i);
                        tc = k == TAB_RIGHT ? "[Rgt Tab]" : k == TAB_CENTER ? "[Cntr Tab]" : k == TAB_DECIMAL ? "[Dec Tab]" : "[Tab]";
                    }
                    toks.push_back({U(tc), true, Pos{p, i}});
                } else if (isNoteRef(c)) {
                    int id = (int)(c - NOTE_BASE);
                    std::u32string t = noteText(e, id, 30);
                    std::u32string n = itou(e.lay.noteNumber(id));
                    toks.push_back({(v51 ? U("[Footnote:") + n + U(";[Note Num]") : U("[Note:Foot,") + n + U(";[Note]")) + t +
                                        U("...]"),
                                    true, Pos{p, i}});
                } else if (isCommentRef(c)) {
                    toks.push_back({U("[Comment]"), true, Pos{p, i}});
                } else if (isField(c)) {
                    toks.push_back({U(c == FIELD_PAGE ? "^B" : "[Pages]"), true, Pos{p, i}});
                } else toks.push_back({std::u32string(1, c), false, Pos{p, i}});
                if (std::find(wraps.begin(), wraps.end(), i + 1) != wraps.end())
                    toks.push_back({U("[SRt]"), true, Pos{p, i + 1}, true});
            }
            if (!v51 && P.align == AL_CENTER) toks.push_back({U("[c]"), true, Pos{p, (int)P.t.size()}});
            if (!v51 && P.align == AL_RIGHT) toks.push_back({U("[a]"), true, Pos{p, (int)P.t.size()}});
            if (!styleName.empty()) toks.push_back({U("[Style Off:") + styleName + U("]"), true, Pos{p, (int)P.t.size()}});
            if (tblEnd) toks.push_back({U("[Tbl Off]"), true, Pos{p, (int)P.t.size()}});
            else if (!cellEnd) toks.push_back({U("[HRt]"), true, Pos{p, (int)P.t.size()}, true});
        }
        // flow tokens into rows; cursor = first token at/after cur
        struct Placed { int row, x; size_t tok; };
        std::vector<Placed> placed;
        int row = 0, x = 0, curRow = 0;
        size_t curTok = toks.size();
        for (size_t i = 0; i < toks.size(); ++i)
            if (!(toks[i].pos < e.cur)) { curTok = i; break; }
        for (size_t i = 0; i < toks.size(); ++i) {
            int len = (int)toks[i].s.size();
            if (x + len > s.w && x > 0) { ++row; x = 0; }
            placed.push_back({row, x, i});
            if (i == curTok) curRow = row;
            x += len;
            if (toks[i].brk) { ++row; x = 0; }
        }
        int first = std::max(0, curRow - rows / 2);
        for (const Placed& pl : placed) {
            int r = pl.row - first;
            if (r < 0 || r >= rows) continue;
            const Tok& t = toks[pl.tok];
            for (size_t k = 0; k < t.s.size(); ++k) {
                uint8_t aa = (pl.tok == curTok && (t.code ? true : k == 0)) ? C.codeCur : (t.code ? C.codes : C.text);
                s.put(pl.x + (int)k, y0 + 1 + r, t.s[k], aa);
            }
        }
        if (curTok == toks.size()) s.put(x, y0 + 1 + (row - first), U' ', C.codeCur);
    }

    // ============================================================ prompts
    void ask(const char* label, std::u32string def, std::function<void(const std::u32string&)> done) {
        pr = Prompt{};
        pr.type = Prompt::TEXT;
        pr.label = U(label);
        pr.input = def;
        pr.icur = (int)def.size();
        pr.onText = done;
    }
    void askYN(const std::u32string& label, bool def, std::function<void(bool)> done) {
        pr = Prompt{};
        pr.type = Prompt::YESNO;
        pr.label = label + U(" ");
        pr.yesDefault = def;
        pr.onYes = done;
        const std::u32string yn = U(" (Y/N)");
        if (v51 && label.size() > yn.size() && label.compare(label.size() - yn.size(), yn.size(), yn) == 0) {
            pr.label = label.substr(0, label.size() - yn.size()) + U(" ");  // 5.1: "Delete Block? No (Yes)"
            pr.yn51 = true;
        }
    }
    void menu(const char* label, std::function<void(char32_t)> done) {
        pr = Prompt{};
        pr.type = Prompt::MENU;
        pr.label = U(label);
        pr.onMenu = done;
    }
    void cancelPrompt() {
        auto c = pr.onCancel;
        pr = Prompt{};
        if (c) c();
    }

    void promptKey(const Key& k) {
        if (k.vk == FK(1) || k.vk == VK_ESCAPE) {
            if (pr.type == Prompt::REPEAT && k.vk == VK_ESCAPE) return;
            cancelPrompt();
            return;
        }
        if (pr.type == Prompt::REPEAT) {
            // a non-character key: repeat it n times
            int n = std::max(1, (int)strtol(toUtf8(pr.input).c_str(), nullptr, 10));
            if (k.vk == VK_RETURN) { pr = Prompt{}; return; }
            bool printable = !k.ctrl && !k.alt &&
                             (k.vk == VK_SPACE || (k.vk >= 0x30 && k.vk <= 0x5A) || (k.vk >= 0x60 && k.vk <= 0x69) ||
                              (k.vk >= 0xBA && k.vk <= 0xDF));
            if (printable || k.vk == 0x10 || k.vk == 0x11 || k.vk == 0x12) return;  // its character comes in onChar
            pr = Prompt{};
            // Esc n Alt-letter / Esc n Alt-F10 name: run a macro n times
            if (k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {
                playAltMacro((char32_t)k.vk, n);
                return;
            }
            if (k.alt && !k.ctrl && !k.shift && k.vk == FK(10)) {
                macroPrompt(n);
                return;
            }
            for (int i = 0; i < n; ++i) editKey(k);
            return;
        }
        if (pr.type == Prompt::YESNO) {
            if (k.vk == VK_RETURN) {
                auto f = pr.onYes;
                bool v = pr.yesDefault;
                pr = Prompt{};
                f(v);
            }
            return;
        }
        if (pr.type == Prompt::MENU) {
            if (k.vk == VK_RETURN || k.vk == VK_SPACE) cancelPrompt();
            return;
        }
        // TEXT
        if (pr.onAlt && k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {
            auto f = pr.onAlt;
            pr = Prompt{};
            f((char32_t)k.vk);
            return;
        }
        std::u32string& in = pr.input;
        switch (k.vk) {
            case VK_RETURN: {
                auto f = pr.onText;
                std::u32string v = in;
                pr = Prompt{};
                f(v);
                return;
            }
            case VK_LEFT: if (pr.icur > 0) --pr.icur; pr.fresh = false; break;
            case VK_RIGHT: if (pr.icur < (int)in.size()) ++pr.icur; pr.fresh = false; break;
            case VK_HOME: pr.icur = 0; pr.fresh = false; break;
            case VK_END: pr.icur = (int)in.size(); pr.fresh = false; break;
            case VK_BACK:
                if (pr.fresh) { in.clear(); pr.icur = 0; }
                else if (pr.icur > 0) in.erase(--pr.icur, 1);
                pr.fresh = false;
                break;
            case VK_DELETE:
                if (pr.icur < (int)in.size()) in.erase(pr.icur, 1);
                pr.fresh = false;
                break;
            case VK_UP:
            case VK_DOWN:
                if (pr.onArrow) pr.onArrow(k.vk == VK_UP ? -1 : 1);
                break;
            default:
                if ((k.ctrl && k.vk == 'V') || (k.shift && k.vk == VK_INSERT)) {
                    std::u32string t = A.clipboardText();
                    size_t nl = t.find_first_of(U"\r\n");
                    if (nl != std::u32string::npos) t.resize(nl);
                    if (pr.fresh) { in.clear(); pr.icur = 0; pr.fresh = false; }
                    in.insert(pr.icur, t);
                    pr.icur += (int)t.size();
                }
                break;
        }
    }

    void promptChar(char32_t c) {
        if (c < 32) return;
        switch (pr.type) {
            case Prompt::YESNO: {
                char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
                if (u == U'Y' || u == U'N') {
                    auto f = pr.onYes;
                    pr = Prompt{};
                    f(u == U'Y');
                }
                return;
            }
            case Prompt::MENU: {
                auto f = pr.onMenu;
                char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
                size_t hk = pr.hotKeys.find(u);
                if (hk != std::u32string::npos && !(u >= U'0' && u <= U'9')) u = pr.hotFor[hk];
                bool zero = pr.zeroOk;
                pr = Prompt{};
                if (u != U'0' || zero) f(u);
                return;
            }
            case Prompt::REPEAT: {
                if (c >= U'0' && c <= U'9') {
                    if (pr.fresh) { pr.input.clear(); pr.fresh = false; }
                    if (pr.input.size() < 4) pr.input += c;
                    pr.icur = (int)pr.input.size();
                    return;
                }
                int n = std::max(1, (int)strtol(toUtf8(pr.input).c_str(), nullptr, 10));
                pr = Prompt{};
                for (int i = 0; i < n; ++i) E().typeChar(c);
                return;
            }
            case Prompt::TEXT:
                if (v51 && c == U'=' && pr.fresh && pr.label == U("Dir ")) {
                    changeDirPrompt();
                    return;
                }
                if (pr.fresh) { pr.input.clear(); pr.icur = 0; pr.fresh = false; }
                pr.input.insert(pr.input.begin() + pr.icur, c);
                ++pr.icur;
                return;
            default: return;
        }
    }

    void say(const char* m) { msg = U(m); }
    void say(const std::u32string& m) { msg = m; }
    void sayErr(const std::wstring& err) { msg = U("ERROR: ") + fromW(err); }

    // ============================================================ edit keys
    void editKey(const Key& k) {
        Editor& e = E();
        bool block = e.selOn && e.selSticky;
        bool ext = block || k.shift;
        // Home prefix sequences
        if (homeCount) {
            int hc = homeCount;
            homeCount = 0;
            e.ensureLayout();
            switch (k.vk) {
                case VK_HOME: homeCount = std::min(2, hc + 1); return;
                case VK_LEFT: e.lineHome(ext); return;
                case VK_RIGHT: e.lineEnd(ext); return;
                case VK_UP:
                    if (hc >= 2) e.docHome(ext);
                    else screenUp(ext);
                    return;
                case VK_DOWN:
                    if (hc >= 2) e.docEnd(ext);
                    else screenDown(ext);
                    return;
                default: break;
            }
        }
        if (!k.ctrl && !k.alt && !k.shift && k.vk >= FK(1) && k.vk <= FK(12)) {
            fkey(k.vk - FK(1) + 1, 0);
            return;
        }
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            int mod = k.ctrl ? 1 : k.shift ? 2 : k.alt ? 3 : 0;
            fkey(k.vk - FK(1) + 1, mod);
            return;
        }
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case VK_LEFT: e.wordLeft(ext); return;
                case VK_RIGHT: e.wordRight(ext); return;
                case VK_END: e.delToLineEnd(); return;
                case VK_NEXT:
                    askYN(U("Delete Remainder of page? (Y/N)"), false, [this](bool y) { if (y) E().delToPageEnd(); });
                    return;
                case VK_BACK: e.delWordAt(); return;
                case VK_RETURN: e.hardPage(); return;
                case VK_HOME: gotoPrompt(); return;
                case 'Z': e.undo(); return;
                case 'Y': e.redo(); return;
                case 'C': case VK_INSERT: A.copy(e); if (block) e.endSel(); return;
                case 'X': A.cut(e); return;
                case 'V': A.paste(e); return;
                case 'A': e.docHome(false); e.startSel(true); e.docEnd(true); return;
                case 'T': if (k.shift) A.switchTheme(TH_TC); return;
                case 'B':  // ^B: the page number in a header or footer
                    if (mode == M_NOTE && (noteKind == NK_HEADER || noteKind == NK_FOOTER)) {
                        Frag f(1);
                        f[0].t.push_back(Ch{FIELD_PAGE, e.typingAttr});
                        e.insertFrag(f, true);
                    }
                    return;
                default: return;
            }
        }
        if (k.alt) {
            // WordPerfect runs the macro ALTx.WPM when Alt-x is pressed
            if (!k.ctrl && k.vk >= 'A' && k.vk <= 'Z') playAltMacro((char32_t)k.vk, 1);
            return;
        }
        if (outlineOn && mode == M_EDIT && !block && !movePending && outlineKey(k)) return;
        switch (k.vk) {
            case VK_LEFT: e.left(ext); break;
            case VK_RIGHT: e.right(ext); break;
            case VK_UP: e.up(ext); break;
            case VK_DOWN: e.down(ext); break;
            case VK_HOME: homeCount = 1; break;
            case VK_END: e.lineEnd(ext); break;
            case VK_PRIOR: pageMove(-1, ext); break;
            case VK_NEXT: pageMove(1, ext); break;
            case VK_SUBTRACT: screenUp(ext); break;
            case VK_ADD: screenDown(ext); break;
            case VK_INSERT:
                if (k.shift) A.paste(e);
                else e.overwrite = !e.overwrite;
                break;
            case VK_DELETE:
                if (k.shift) { A.cut(e); break; }
                if (block) {
                    askYN(U("Delete Block? (Y/N)"), false, [this](bool y) {
                        if (y) E().deleteSel();
                        else E().endSel();
                    });
                } else e.del();
                break;
            case VK_BACK:
                if (block) {
                    askYN(U("Delete Block? (Y/N)"), false, [this](bool y) {
                        if (y) E().deleteSel();
                        else E().endSel();
                    });
                } else e.backspace();
                break;
            case VK_RETURN:
                if (movePending) {
                    movePending = false;
                    A.paste(e);
                } else e.newline();
                break;
            case VK_TAB:
                if (k.shift && e.inTable()) e.nextCell(-1);
                else e.typeChar(U'\t');
                break;
            case VK_ESCAPE:
                pr = Prompt{};
                pr.type = Prompt::REPEAT;
                pr.label = U(v51 ? "Repeat Value = " : "n = ");
                pr.input = v51 ? itou(repeatN) : U("8");
                pr.icur = (int)pr.input.size();
                break;
            default: break;
        }
    }

    void screenUp(bool ext) {
        Editor& e = E();
        e.ensureLayout();
        int rows = lastH - 1;
        int li = e.lay.lineOf(e.cur);
        int col = e.curCol();
        if (li > e.top) e.moveTo(e.lay.posAt(*e.doc, e.top, col), ext, true);
        else e.up(ext, rows);
    }
    void screenDown(bool ext) {
        Editor& e = E();
        e.ensureLayout();
        int rows = lastH - 1;
        int li = e.lay.lineOf(e.cur);
        int col = e.curCol();
        int bottom = std::min((int)e.lay.lines.size() - 1, e.top + rows - 1);
        if (li < bottom) e.moveTo(e.lay.posAt(*e.doc, bottom, col), ext, true);
        else e.down(ext, rows);
    }
    void pageMove(int dir, bool ext) {
        Editor& e = E();
        e.ensureLayout();
        int page = e.lay.lines[e.lay.lineOf(e.cur)].page + dir;
        if (page < 1) { e.docHome(ext); return; }
        if (page > e.lay.pages()) { e.docEnd(ext); return; }
        int li = e.lay.firstLineOfPage(page);
        e.moveTo(Pos{e.lay.lines[li].p, e.lay.lines[li].s}, ext);
        e.top = li;
        noScroll = false;
    }

    void gotoPrompt() {
        ask("Go to ", U(""), [this](const std::u32string& v) {
            Editor& e = E();
            int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
            if (n > 0) {
                e.ensureLayout();
                int li = e.lay.firstLineOfPage(n);
                e.moveTo(Pos{e.lay.lines[li].p, e.lay.lines[li].s}, false);
            } else if (v.size() == 1) {
                // go to next occurrence of a character
                Pos p = e.cur;
                for (int pp = p.p; pp < (int)e.doc->paras.size(); ++pp) {
                    auto& t = e.doc->paras[pp].t;
                    for (int i = (pp == p.p ? p.o + 1 : 0); i < (int)t.size(); ++i)
                        if (t[i].c == v[0]) { e.moveTo(Pos{pp, i + 1}, false); return; }
                }
            }
        });
    }

    // ============================================================ function keys
    // mod: 0 plain, 1 ctrl, 2 shift, 3 alt
    void fkey(int n, int mod) {
        if (v51 && fkey51(n, mod)) return;
        Editor& e = E();
        bool block = e.selOn && e.selSticky;
        switch (n * 10 + mod) {
            case 10:  // F1 Cancel / Undelete
                if (block) e.endSel();
                else if (movePending) movePending = false;
                else {
                    menu("Undelete: 1 Restore; 2 Show Previous Deletion: ", [this](char32_t c) {
                        if (c == U'1' || c == U'2') E().undo();
                    });
                }
                return;
            case 11: menu("1 Go to DOS (minimize): ", [this](char32_t c) { if (c == U'1') A.minimize(); }); return;
            case 12: say("Super/Subscript is not available"); return;
            case 13: thesStart(); return;
            case 20: searchPrompt(false); return;
            case 21: spellMenu(); return;
            case 22: searchPrompt(true); return;
            case 23: replacePrompt(); return;
            case 30: mode = M_HELP; helpPage = 0; return;
            case 31: screenMenu(); return;
            case 32: switchDoc(); return;
            case 33: case 110: reveal = !reveal; return;
            case 40: e.indent(e.doc->set.tab, 0); return;
            case 41: moveMenu(); return;
            case 42: e.indent(e.doc->set.tab, e.doc->set.tab); return;
            case 43: case 120:
                if (block) e.endSel();
                else e.startSel(true);
                return;
            case 50: listFilesPrompt(); return;
            case 51: textInOut(); return;
            case 52: dateMenu(); return;
            case 53: markText42(); return;
            case 60: boldOrUnder(A_BOLD); return;
            case 61: say("Tab Align is not available"); return;
            case 62: e.setAlign(AL_CENTER); if (block) e.endSel(); return;
            case 63: e.setAlign(AL_RIGHT); if (block) e.endSel(); return;
            case 70: exitSeq(); return;
            case 71: footnoteMenu(); return;
            case 72: printMenu(); return;
            case 73: mathColumns42(); return;
            case 80: boldOrUnder(A_UNDER); return;
            case 81: say("Print Format: pitch 10, 6 lines/inch, Courier 12"); return;
            case 82: lineFormat(); return;
            case 83: pageFormat(); return;
            case 90: insertMergeR(); return;
            case 91: mergeSortMenu(); return;
            case 92: mergeCodes42(); return;
            case 93: insertMergeE(); return;
            case 100:
                if (block) saveBlock();
                else saveAs(nullptr);
                return;
            case 101: macroDefine(); return;
            case 103: macroPrompt(1); return;
            case 102: retrievePrompt(); return;
            default: return;
        }
    }

    void boldOrUnder(uint8_t m) {
        Editor& e = E();
        if (e.selOn && e.hasSel()) {
            e.setAttr(m, true);
            e.endSel();
        } else {
            e.endSel();
            e.toggleAttr(m);
        }
    }

    void switchDoc() {
        if (A.eds.size() < 2) {
            // WordPerfect always has Doc 2 available
            A.newDoc();
        } else {
            A.selectDoc((A.curEd + 1) % (int)A.eds.size());
        }
    }

    // ---------------------------------------------------------------- search
    void searchPrompt(bool back) {
        Editor& e = E();
        e.find.backward = back;
        ask(back ? "<- Srch: " : "-> Srch: ", e.find.text, [this](const std::u32string& v) { doSearch(v); });
        pr.onArrow = [this](int d) {
            E().find.backward = d < 0;
            pr.label = U(E().find.backward ? "<- Srch: " : "-> Srch: ");
        };
    }
    void doSearch(const std::u32string& v) {
        Editor& e = E();
        if (v.empty()) return;
        e.find.text = v;
        e.find.matchCase = false;
        for (char32_t c : v)
            if (c >= U'A' && c <= U'Z') e.find.matchCase = true;  // WP: upper case in pattern matches only upper
        e.find.wholeWord = false;
        bool block = e.selOn && e.selSticky;
        Pos keepAnchor = e.anchor;
        if (block) e.selOn = false;
        if (e.findNext()) {
            Pos a, b;
            e.selRange(a, b);
            Pos at = e.find.backward ? a : b;
            if (block) {
                e.anchor = keepAnchor;
                e.selSticky = true;
                e.selOn = true;
                e.cur = at;
            } else {
                e.endSel();
                e.cur = at;
            }
        } else {
            if (block) { e.selOn = true; e.selSticky = true; }
            say("* Not Found *");
        }
    }

    void replacePrompt() {
        Editor& e = E();
        e.find.backward = false;
        askYN(U("w/Confirm? (Y/N)"), false, [this](bool confirm) {
            ask("-> Srch: ", E().find.text, [this, confirm](const std::u32string& s) {
                if (s.empty()) return;
                E().find.text = s;
                ask("Replace with: ", E().find.repl, [this, confirm](const std::u32string& r) {
                    Editor& e = E();
                    e.find.repl = r;
                    e.find.matchCase = false;
                    e.find.wholeWord = false;
                    e.endSel();
                    if (!confirm) {
                        int n = e.replaceAll();
                        msg = itou(n) + U(" replacement(s)");
                    } else {
                        replaceConfirmNext(0);
                    }
                });
            });
            pr.onArrow = [this](int d) {
                E().find.backward = d < 0;
                pr.label = U(E().find.backward ? "<- Srch: " : "-> Srch: ");
            };
        });
    }
    void replaceConfirmNext(int done) {
        Editor& e = E();
        if (!e.findNext()) {
            e.endSel();
            msg = itou(done) + U(" replacement(s)");
            return;
        }
        askYN(U("Confirm? (Y/N)"), false, [this, done](bool y) {
            Editor& e = E();
            if (y) e.replaceCurrent();
            else {
                Pos a, b;
                e.selRange(a, b);
                e.endSel();
                e.cur = e.find.backward ? a : b;
            }
            replaceConfirmNext(done + (y ? 1 : 0));
        });
        pr.onCancel = [this]() { E().endSel(); };
    }

    // ---------------------------------------------------------------- move
    void moveMenu() {
        Editor& e = E();
        if (e.hasSel()) {
            menu("1 Cut Block; 2 Copy Block; 3 Append; 4 Cut/Copy Column; 5 Cut/Copy Rectangle: ", [this](char32_t c) {
                Editor& e = E();
                if (c == U'1') { A.cut(e); movePending = true; }
                else if (c == U'2') { A.copy(e); e.endSel(); movePending = true; }
                else if (c == U'3') {
                    ask("Append to: ", U(""), [this](const std::u32string& f) { appendBlock(f); });
                } else say("Not available");
            });
            return;
        }
        menu("1 Cut Sentence; 2 Copy Sentence; 3 Delete Sentence; 4 Cut Paragraph; 5 Copy Paragraph; "
             "6 Delete Paragraph; 8 Retrieve Text: ",
             [this](char32_t c) {
                 Editor& e = E();
                 if (c == U'8') { A.paste(e); return; }
                 if (c < U'1' || c > U'6') return;
                 Pos a, b;
                 if (c <= U'3') sentenceRange(a, b);
                 else {
                     a = Pos{e.cur.p, 0};
                     b = e.cur.p + 1 < (int)e.doc->paras.size() ? Pos{e.cur.p + 1, 0} : e.doc->end();
                 }
                 e.anchor = a;
                 e.cur = b;
                 e.selOn = true;
                 e.selSticky = false;
                 int op = (c - U'1') % 3;
                 if (op == 0) { A.cut(e); movePending = true; }
                 else if (op == 1) { A.copy(e); e.endSel(); e.cur = a; movePending = true; }
                 else { e.deleteSel(); }
             });
    }
    void sentenceRange(Pos& a, Pos& b) {
        Editor& e = E();
        auto& t = e.doc->paras[e.cur.p].t;
        int n = (int)t.size();
        int s = std::min(e.cur.o, n);
        while (s > 0) {
            char32_t c = t[s - 1].c;
            if ((c == U' ' || c == U'\t') && s >= 2 && (t[s - 2].c == U'.' || t[s - 2].c == U'!' || t[s - 2].c == U'?')) break;
            --s;
        }
        int x = std::max(s, std::min(e.cur.o, n));
        while (x < n && !(t[x].c == U'.' || t[x].c == U'!' || t[x].c == U'?')) ++x;
        if (x < n) ++x;
        while (x < n && (t[x].c == U' ' || t[x].c == U'\t')) ++x;
        a = Pos{e.cur.p, s};
        b = Pos{e.cur.p, x};
    }
    void appendBlock(const std::u32string& f) {
        Editor& e = E();
        if (f.empty()) return;
        std::wstring path = A.fullPath(toW(f));
        Document d;
        std::wstring err;
        if (fileExists(path) && !loadDocument(path, d, err)) { sayErr(err); return; }
        Pos a, b;
        e.selRange(a, b);
        Frag fr = e.doc->extract(a, b);
        if (!fileExists(path)) d.paras.clear(), d.paras.resize(1);
        d.insert(d.end(), fr, false);
        FileFmt fmt = fmtFromExt(extOf(path));
        if (!saveDocument(path, fmt, d, err)) sayErr(err);
        e.endSel();
    }

    // ---------------------------------------------------------------- files
    std::u32string defaultName(const std::wstring& path) { return path.empty() ? U("") : fromW(path); }

    // F10 / exit: ask name, confirm replace, save. then() runs after success.
    void saveAs(std::function<void()> then) {
        Editor& e = E();
        ask(L5("Document to be Saved: ", "Document to be saved: "), defaultName(e.doc->path), [this, then](const std::u32string& v) {
            if (v.empty()) return;
            std::wstring path = A.fullPath(toW(v));
            if (extOf(path).empty()) path += L".docx";
            Editor& e = E();
            auto doSave = [this, path, then]() {
                std::wstring err;
                say("* Please Wait *");
                if (extOf(path) == L".pdf") {
                    if (!A.pdf(E(), path, err)) { sayErr(err); return; }
                    msg.clear();
                } else if (!A.save(E(), path, err)) {
                    sayErr(err);
                    return;
                } else msg.clear();
                if (then) then();
            };
            if (fileExists(path) && lowerW(path) != lowerW(e.doc->path)) {
                askYN(U("Replace ") + upper(path) + U("? (Y/N)"), false, [doSave](bool y) {
                    if (y) doSave();
                });
            } else doSave();
        });
    }

    void saveBlock() {
        ask(L5("Block Name: ", "Block name: "), U(""), [this](const std::u32string& v) {
            if (v.empty()) return;
            Editor& e = E();
            std::wstring path = A.fullPath(toW(v));
            if (extOf(path).empty()) path += L".docx";
            Pos a, b;
            e.selRange(a, b);
            Document d;
            d.paras = e.doc->extract(a, b);
            d.set = e.doc->set;
            std::wstring err;
            if (!saveDocument(path, fmtFromExt(extOf(path)), d, err)) sayErr(err);
            e.endSel();
        });
    }

    void retrievePrompt() {
        ask(L5("Document to be Retrieved: ", "Document to be retrieved: "), U(""), [this](const std::u32string& v) {
            if (v.empty()) return;
            retrieve(A.fullPath(toW(v)), ENC_AUTO);
        });
        // Up/Down walk through recently used files
        recentIdx = -1;
        pr.onArrow = [this](int d) {
            int n = (int)A.set.recent.size();
            if (!n) return;
            recentIdx = std::clamp(recentIdx + (d < 0 ? 1 : -1), -1, n - 1);
            pr.input = recentIdx < 0 ? U("") : fromW(A.set.recent[recentIdx]);
            pr.icur = (int)pr.input.size();
            pr.fresh = false;
            msg.clear();
        };
    }
    int recentIdx = -1;

    void retrieve(const std::wstring& path, TextEnc enc) {
        Editor& e = E();
        std::wstring err;
        if (!fileExists(path)) {
            msg = U("ERROR: File not found -- ") + upper(path);
            return;
        }
        if (e.doc->empty() && !e.doc->dirty) {
            if (!A.openInto(e, path, err, enc)) sayErr(err);
            return;
        }
        askYN(U("Retrieve into current document? (Y/N)"), false, [this, path, enc](bool y) {
            std::wstring err;
            if (y) {
                if (!A.insertFile(E(), path, err, enc)) sayErr(err);
            } else {
                Editor* ne = A.newDoc();
                if (!A.openInto(*ne, path, err, enc)) sayErr(err);
            }
        });
    }

    void exitSeq() {
        if (A.extFinish()) return;  // editing for another program: save and close in one step
        Editor& e = E();
        askYN(U(v51 ? "Save document? (Y/N)" : "Save Document? (Y/N)"), true, [this](bool y) {
            if (y) saveAs([this]() { exitQuestion(); });
            else exitQuestion();
        });
        if (v51 && !e.doc->dirty) pr.hint = U("(Text was not modified)");
    }
    void exitQuestion() {
        std::u32string q = U("Exit WP? (Y/N)");
        if (v51 && A.eds.size() > 1) q = U("Exit doc ") + itou(E().doc->number) + U("? (Y/N)");
        askYN(q, false, [this](bool y) {
            if (y) {
                if (A.eds.size() <= 1) {
                    E().doc->dirty = false;
                    A.quit();
                } else {
                    E().doc->dirty = false;
                    A.closeDoc(A.curEd);
                }
            } else {
                // clear the screen for a new document
                Editor& e = E();
                e.doc->clear();
                e.cur = Pos{};
                e.endSel();
                e.top = 0;
                e.typingAttr = 0;
            }
        });
        if (v51) pr.hint = U("(Cancel to return to document)");
    }

    void textInOut() {
        menu("1 Save; 2 Get; 3 RTF; 4 DOCX; 5 PDF; 6 UTF8; 7 Code; 8 EOL; 9 Tail; A Comment: ",
             [this](char32_t c) {
                 if (c == U'A') {
                     menu(showComments ? "Document Comments: A Create; B Edit; C Display (On); D Convert to Text: "
                                       : "Document Comments: A Create; B Edit; C Display (Off); D Convert to Text: ",
                          [this](char32_t d) { commentAction(d); });
                     return;
                 }
                 if (c >= U'B' && c <= U'D') { commentAction(c); return; }
                 Editor& e = E();
                 std::wstring base = e.doc->path;
                 if (!base.empty()) {
                     std::wstring ext = extOf(base);
                     base = base.substr(0, base.size() - ext.size());
                 }
                 auto outAs = [this, base](const char* label, const wchar_t* ext, FileFmt fmt, TextEnc enc) {
                     ask(label, base.empty() ? U("") : fromW(base + ext), [this, fmt, enc](const std::u32string& v) {
                         if (v.empty()) return;
                         std::wstring path = A.fullPath(toW(v));
                         std::wstring err;
                         bool ok = fmt == FMT_NONE ? A.pdf(E(), path, err) : A.save(E(), path, err, fmt, enc, true);
                         if (!ok) sayErr(err);
                         else msg = U("Saved ") + upper(path);
                     });
                 };
                 switch (c) {
                     case U'1': outAs("Document to be Saved (DOS Text): ", L".txt", FMT_TXT, ENC_CP437); break;
                     case U'2':
                         ask("Document to be Retrieved (DOS Text): ", U(""), [this](const std::u32string& v) {
                             if (!v.empty()) retrieve(A.fullPath(toW(v)), ENC_CP437);
                         });
                         break;
                     case U'3': outAs("Document to be Saved (RTF): ", L".rtf", FMT_RTF, ENC_UTF8); break;
                     case U'4': outAs("Document to be Saved (DOCX): ", L".docx", FMT_DOCX, ENC_UTF8); break;
                     case U'5': outAs("Document to be Saved (PDF): ", L".pdf", FMT_NONE, ENC_UTF8); break;
                     case U'6':
                         ask("Document to be Retrieved (UTF-8 Text): ", U(""), [this](const std::u32string& v) {
                             if (!v.empty()) retrieve(A.fullPath(toW(v)), ENC_UTF8);
                         });
                         break;
                     case U'7': encodingMenu(); break;
                     case U'8': lineEndMenu(); break;
                     case U'9': {
                         Editor& e = E();
                         if (e.doc->path.empty()) { msg = U("ERROR: Document has no file name"); break; }
                         A.setFollow(e, !e.doc->follow);
                         msg = e.doc->follow ? U("Following ") + upper(e.doc->path) + U(" (the end updates as the file grows)")
                                             : U("Follow mode off");
                         break;
                     }
                     default: break;
                 }
             });
    }

    void printMenu() {
        Editor& e = E();
        if (e.hasSel()) {
            askYN(U("Print Block? (Y/N)"), false, [this](bool y) {
                Editor& e = E();
                if (!y) return;
                Pos a, b;
                e.selRange(a, b);
                Editor tmp(std::make_unique<Document>());
                tmp.doc->paras = e.doc->extract(a, b);
                tmp.doc->set = e.doc->set;
                std::wstring err;
                say("* Please Wait *");
                if (!A.print(tmp, 0, 0, false, err)) sayErr(err);
                else msg.clear();
                e.endSel();
            });
            return;
        }
        menu("1 Full Text; 2 Page; 3 Options; 4 Printer Control; 5 Type-thru; 6 Preview: ", [this](char32_t c) {
            Editor& e = E();
            std::wstring err;
            switch (c) {
                case U'1':
                    say("* Please Wait *");
                    if (!A.print(e, 0, 0, false, err)) sayErr(err);
                    else msg = U("Printing to ") + fromW(A.printerName());
                    break;
                case U'2': {
                    e.ensureLayout();
                    int pg = e.lay.lines[e.lay.lineOf(e.cur)].page;
                    if (!A.print(e, pg, pg, false, err)) sayErr(err);
                    else msg = U("Printing page ") + itou(pg);
                    break;
                }
                case U'3':
                case U'4':
                    A.printerSetup();
                    msg = U("Printer: ") + fromW(A.printerName());
                    break;
                case U'6': {
                    std::wstring t = tempPdf();
                    if (!A.pdf(e, t, err)) sayErr(err);
                    else A.openWithShell(t);
                    break;
                }
                default: say("Not available"); break;
            }
        });
    }
    std::wstring tempPdf();

    void dateMenu() {
        menu("Date: 1 Insert Text; 2 Format; 3 Insert Function: ", [this](char32_t c) {
            if (c == U'1' || c == U'3') insertDate();
            else if (c == U'2') {
                menu("Date Format: 1 October 8, 2026; 2 10/8/26; 3 8 Oct 2026; 4 2026-10-08; 5 with time: ",
                     [this](char32_t d) {
                         if (d >= U'1' && d <= U'5') dateFmt = (int)(d - U'0');
                     });
            }
        });
    }
    void insertDate();

    void lineFormat() {
        menu("1 Tabs; 2 Tabs; 3 Margins; 4 Spacing; 5 Hyphenation; 6 Align Char: ", [this](char32_t c) {
            Editor& e = E();
            if (c == U'1' || c == U'2') {
                openTabs(false);
            } else if (c == U'3') {
                std::u32string cur = U("[Margin Set] ") + itou(e.doc->set.marginL) + U(" ") + itou(e.doc->set.marginR) +
                                     U(" to  Left = ");
                pr = Prompt{};
                ask("", itou(e.doc->set.marginL), [this](const std::u32string& l) {
                    int L = (int)strtol(toUtf8(l).c_str(), nullptr, 10);
                    ask("Right = ", itou(E().doc->set.marginR), [this, L](const std::u32string& r) {
                        int R = (int)strtol(toUtf8(r).c_str(), nullptr, 10);
                        Editor& e = E();
                        if (L >= 0 && R > L + 10 && R < 250) {
                            e.doc->pushUndo(e.cur);
                            e.doc->set.marginL = L;
                            e.doc->set.marginR = R;
                            e.doc->touch();
                        } else say("ERROR: Invalid margins");
                    });
                });
                pr.label = cur;
            } else if (c == U'4') {
                say("Spacing: single spacing only");
            } else if (c) {
                say("Not available");
            }
        });
    }

    void pageFormat() { openForm(FM_PAGE42); }


    static TextEnc encOfKey(char32_t c, bool& bom) {
        bom = false;
        switch (c) {
            case U'1': return ENC_UTF8;
            case U'2': bom = true; return ENC_UTF8;
            case U'3': bom = true; return ENC_UTF16LE;
            case U'4': bom = true; return ENC_UTF16BE;
            case U'5': return ENC_CP1252;
            case U'6': return ENC_CP437;
            default: return ENC_AUTO;
        }
    }
    void encodingMenu() {
        Editor& e = E();
        std::u32string label = U(encName(e.doc->textEnc, e.doc->bom)) +
                               U(": 1 UTF8; 2 UTF8 BOM; 3 UTF16LE; 4 UTF16BE; 5 ANSI; 6 DOS; R Reload: ");
        pr = Prompt{};
        pr.type = Prompt::MENU;
        pr.label = label;
        pr.onMenu = [this](char32_t c) {
            Editor& e = E();
            if (c == U'R') {
                if (e.doc->path.empty()) { msg = U("ERROR: Document has no file name"); return; }
                auto reloadAs = [this](char32_t k) {
                    bool bom;
                    TextEnc enc = encOfKey(k, bom);
                    if (enc == ENC_AUTO && k != U'A') return;
                    std::wstring err;
                    if (!A.reload(E(), enc, err)) sayErr(err);
                    else msg = U("Reloaded as ") + U(encName(E().doc->textEnc, E().doc->bom));
                };
                auto go = [this, reloadAs]() {
                    menu("Reload as: 1 UTF-8; 3 UTF-16LE; 4 UTF-16BE; 5 ANSI; 6 DOS-437; A Auto: ", reloadAs);
                };
                if (e.doc->dirty) askYN(U("Discard changes and reload? (Y/N)"), false, [go](bool y) { if (y) go(); });
                else go();
                return;
            }
            bool bom;
            TextEnc enc = encOfKey(c, bom);
            if (enc == ENC_AUTO) return;
            if (e.doc->textEnc != enc || e.doc->bom != bom) {
                e.doc->textEnc = enc;
                e.doc->bom = bom;
                e.doc->dirty = true;
            }
            msg = U("Encoding: ") + U(encName(enc, bom)) + U(" (used when saved as text)");
        };
    }
    void lineEndMenu() {
        Editor& e = E();
        std::u32string label = U("Lines ") + U(eolName(e.doc->eol)) + U(e.doc->mixedEol ? "+mixed" : "") +
                               U(": 1 CRLF (Win); 2 LF (Unix); 3 CR (Mac); 4 Final Newline ") +
                               U(e.doc->finalNewline ? "On" : "Off") + U(": ");
        pr = Prompt{};
        pr.type = Prompt::MENU;
        pr.label = label;
        pr.onMenu = [this](char32_t c) {
            Document& d = *E().doc;
            if (c >= U'1' && c <= U'3') {
                Eol n = c == U'1' ? EOL_CRLF : c == U'2' ? EOL_LF : EOL_CR;
                if (n != d.eol || d.mixedEol) d.dirty = true;
                d.eol = n;
                d.mixedEol = false;
                msg = U("Line endings: ") + U(eolName(n));
            } else if (c == U'4') {
                d.finalNewline = !d.finalNewline;
                d.dirty = true;
                msg = U("Final newline ") + U(d.finalNewline ? "On" : "Off");
            }
        };
    }

    void screenMenu() {
        menu("1 Setup; 0 Rewrite; 4 Colors; 5 80x25; 6 Font; 7 Full Screen; 8 Blink; 9 Look: ",
             [this](char32_t c) {
            switch (c) {
                case U'1': openForm(FM_SETUP42); break;
                case U'4':
                    A.set.wpColors = (A.set.wpColors + 1) % kNumSchemes;
                    msg = U("Colors: ") + U(kSchemes[A.set.wpColors].name);
                    A.saveSettings();
                    break;
                case U'5': A.setFixed80(!A.set.fixed80); break;
                case U'6': A.setFont9(!A.set.nineDot); break;
                case U'7': A.toggleFullscreen(); break;
                case U'8': A.set.blink = !A.set.blink; A.saveSettings(); break;
                case U'9':
                    menu("Look: 1 Turbo C IDE; 2 WordStar 3.3; 3 Microsoft Word 5: ", [this](char32_t c) {
                        if (c == U'1') A.switchTheme(TH_TC);
                        else if (c == U'2') A.switchTheme(TH_WS);
                        else if (c == U'3') A.switchTheme(TH_WD);
                    });
                    break;
                default: break;
            }
        });
    }

    // ============================================================ help
    void drawHelp(Screen& s) {
        const Scheme& C = sch();
        s.clear(C.text);
        if (helpPage == 1) { drawTemplate(s); return; }
        s.text(0, 0, "Help", C.bold);
        s.text(s.w - 30, 0, "WP 4.2  (RetroWrite)", C.text);
        if (helpPage == 2) {
            s.text(0, 2, std::string("Features beginning with ").append(1, (char)helpLetter).c_str(), C.bold);
            s.text(0, 3, "Feature                                 Key", C.under);
            int y = 4;
            for (const Feature& f : kFeatures) {
                char c0 = f.name[0];
                if (toupper(c0) != (int)helpLetter) continue;
                s.text(0, y, f.name, C.text);
                s.text(40, y, f.key, C.bold);
                if (++y >= s.h - 2) break;
            }
            if (y == 4) s.text(0, y, "(none)", C.text);
            s.text(0, s.h - 1, "Type a letter for more features, a function key for details, Enter to exit.", C.text);
            return;
        }
        if (helpPage == 3) {
            int n = helpKeyN;
            s.text(0, 2, (std::string("F") + std::to_string(n)).c_str(), C.bold);
            const FKey& f = kTemplate[n - 1];
            const char* names[4] = {f.plain, f.shift, f.alt, f.ctrl};
            const char* mods[4] = {"", "Shift-", "Alt-", "Ctrl-"};
            int y = 4;
            for (int i = 0; i < 4; ++i) {
                if (!*names[i]) continue;
                std::string line = std::string(mods[i]) + "F" + std::to_string(n);
                s.text(2, y, line.c_str(), C.bold);
                s.text(14, y, names[i], C.text);
                s.text(32, y, keyBlurb(n, i), C.text, s.w - 33);
                y += 2;
            }
            s.text(0, s.h - 1, "Press another key for help, or Enter / Space to exit Help.", C.text);
            return;
        }
        const char* lines[] = {
            "Press any letter to get an alphabetical list of features.",
            "",
            "     The list will include the features that start with that letter,",
            "     along with the name of the key where the feature can be found.",
            "     You can then press that key to get a description of how it works.",
            "",
            "Press any function key to get information about the use of the key.",
            "",
            "     Some keys may invoke several different features.  You will see",
            "     a menu on the screen that will explain which key to press next.",
            "",
            "Press F3 again to see the function key template.",
            "",
            "Files: F10 saves .docx, .rtf, .txt or .pdf by the extension you type.",
            "       Shift-F10 and F5 retrieve .docx, .rtf and text files.",
            "",
            "Press Ctrl-F3, 9 (or Ctrl-Shift-T) to switch to the Turbo C IDE look.",
            "",
            "Headers, footers, page numbers: Alt-F8.  Outline and redline: Alt-F5.",
            "Merge: Ctrl-F9 (codes: Shift-F9, F9, Alt-F9).  Macros: Ctrl-F10, Alt-F10.",
            "",
            "Press Enter or Space bar to exit Help.",
        };
        int y = 3;
        for (const char* l : lines) s.text(0, y++, l, C.text);
    }

    const char* keyBlurb(int n, int m) {
        static const char* b[12][4] = {
            {"Cancel a prompt or undo the last change (undelete)", "-", "Thesaurus (WordNet): synonyms and antonyms", "Minimize RetroWrite (go to DOS)"},
            {"Search forward; Up/Down in the prompt changes direction", "Search backward",
             "Search and replace, with or without confirmation", "Spell check (Windows), 6 word count, 7 grammar"},
            {"This help", "Switch between Doc 1 and Doc 2", "Reveal codes (split screen)",
             "Screen: 1 setup (backup, spelling, user name), colours, font"},
            {"Indent paragraph one tab stop", "Indent both sides", "Block on/off", "Move/copy/delete sentence, paragraph, block"},
            {"List files: retrieve, look, delete, rename, copy", "Insert the date",
             "Mark text: outline, paragraph numbers, redline, compare", "DOS text, RTF, DOCX, PDF; A comments"},
            {"Bold on/off (or bold the block)", "Center the line", "Flush right", "-"},
            {"Exit: save, then clear the screen or quit", "Print: full text, page, preview as PDF",
             "Math/Columns: 3 Column Def, 4 Column On/Off", "Footnote: create, edit"},
            {"Underline on/off (or underline the block)", "Line format: tab ruler, margins",
             "Page format: page numbers, headers/footers, page length", "-"},
            {"Merge R: ^R ends a field (secondary file)", "Merge codes: ^F field, ^D date, ^N next record ...",
             "Merge E: ^E ends a record (secondary file)", "Merge: primary + secondary file into a new document"},
            {"Save (type .docx .rtf .txt or .pdf)", "Retrieve a document", "Macro: run by name (Alt-letter runs ALTx)",
             "Macro Def: record keystrokes; Ctrl-F10 again ends"},
            {"Reveal codes", "-", "-", "-"},
            {"Block on/off", "-", "-", "-"},
        };
        return b[n - 1][m];
    }

    void drawTemplate(Screen& s) {
        const Scheme& C = sch();
        s.clear(C.text);
        s.text(0, 0, "Function Key Template", C.bold);
        const uint8_t card = AT(BLACK, LIGHTGRAY);
        const uint8_t cC = AT(RED, LIGHTGRAY), cS = AT(GREEN, LIGHTGRAY), cA = AT(BLUE, LIGHTGRAY), cP = AT(BLACK, LIGHTGRAY);
        int cw = std::min(16, (s.w - 2) / 5);
        int x0 = (s.w - cw * 5) / 2;
        for (int row = 0; row < 2; ++row) {
            int y0 = 2 + row * 8;
            s.fill(x0 - 1, y0, cw * 5 + 2, 7, U' ', card);
            for (int k = 0; k < 5; ++k) {
                int n = row * 5 + k + 1;
                int x = x0 + k * cw;
                const FKey& f = kTemplate[n - 1];
                std::string title = "F" + std::to_string(n);
                s.text(x + (cw - (int)title.size()) / 2, y0, title.c_str(), AT(WHITE, DARKGRAY));
                s.text(x + 1, y0 + 1, f.ctrl, cC, cw - 1);
                s.text(x + 1, y0 + 2, f.shift, cS, cw - 1);
                s.text(x + 1, y0 + 3, f.alt, cA, cw - 1);
                s.text(x + 1, y0 + 4, f.plain, cP, cw - 1);
                if (k) for (int j = 0; j < 7; ++j) s.put(x, y0 + j, 0x2502, card);
            }
        }
        int y = 19;
        s.text(x0, y, "Ctrl", AT(LIGHTRED, sch().text >> 4));
        s.text(x0 + 6, y, "Shift", AT(LIGHTGREEN, sch().text >> 4));
        s.text(x0 + 13, y, "Alt", AT(LIGHTCYAN, sch().text >> 4));
        s.text(x0 + 18, y, "Key alone", AT(WHITE, sch().text >> 4));
        s.text(x0, y + 2, "F11 Reveal Codes   F12 Block   Esc Repeat   Ctrl-Enter Hard Page", C.text);
        s.text(0, s.h - 1, "Press any key to continue.", C.text);
    }

    void helpKey(const Key& k) {
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            if (k.vk == FK(3) && helpPage == 0) { helpPage = 1; return; }
            helpPage = 3;
            helpKeyN = k.vk - FK(1) + 1;
            return;
        }
        if (k.vk == VK_RETURN || k.vk == VK_ESCAPE || (helpPage == 1 && k.vk != 0x10 && k.vk != 0x11 && k.vk != 0x12)) {
            helpPage = 0;
            mode = M_EDIT;
            eatChar = true;
        }
    }
    void helpChar(char32_t c) {
        if (c == U' ') { mode = M_EDIT; return; }
        if (c >= U'a' && c <= U'z') c -= 32;
        if (c >= U'A' && c <= U'Z') { helpPage = 2; helpLetter = c; }
    }

    // ============================================================ list files
    void listFilesPrompt() {
        std::wstring d = A.cwd();
        if (!d.empty() && d.back() != L'\\') d += L'\\';
        ask("Dir ", fromW(d + L"*.*"), [this](const std::u32string& v) {
            std::wstring w = toW(v);
            if (w.empty()) return;
            w = A.fullPath(w);
            std::wstring dir, pat = L"*.*";
            if (isDir(w)) dir = w;
            else {
                dir = dirOf(w);
                pat = fileNameOf(w);
                if (pat.empty()) pat = L"*.*";
            }
            if (dir.empty()) dir = A.cwd();
            openList(dir, pat);
        });
        if (v51) pr.hint = U("(Type = to change default Dir)");
    }
    void changeDirPrompt() {
        ask("New directory = ", fromW(A.cwd()), [this](const std::u32string& v) {
            std::wstring w = A.fullPath(toW(v));
            if (!isDir(w)) { say("ERROR: Invalid drive/path specification"); return; }
            A.setCwd(w);
            listFilesPrompt();
        });
    }
    void openList(const std::wstring& dir, const std::wstring& pat) {
        listDirPath = dir;
        while (listDirPath.size() > 3 && (listDirPath.back() == L'\\' || listDirPath.back() == L'/')) listDirPath.pop_back();
        listPat = pat;
        entries = listDir(listDirPath, pat);
        std::sort(entries.begin(), entries.end(), [](const DirEntry& a, const DirEntry& b) {
            if (a.name == L"..") return true;
            if (b.name == L"..") return false;
            if (a.dir != b.dir) return a.dir;
            return lowerW(a.name) < lowerW(b.name);
        });
        DirEntry cur;
        cur.name = L".";
        cur.dir = true;
        entries.insert(entries.begin(), cur);
        listSel = std::min(listSel, (int)entries.size() - 1);
        if (listSel < 0) listSel = 0;
        mode = M_LIST;
    }
    int listCols() const { return (v51 && longList) ? 1 : lastW >= 80 ? 2 : 1; }
    void drawList(Screen& s) {
        lastW = s.w;
        lastH = s.h;
        const Scheme& C = sch();
        s.clear(C.text);
        std::u32string now = fromW(A.dateTime(true, true));
        s.text(1, 0, now, C.text);
        std::wstring shown = listDirPath;
        if (!shown.empty() && shown.back() != L'\\') shown += L'\\';
        shown += listPat;
        s.text(26, 0, U("Directory ") + upper(shown), C.text);
        Editor& e = E();
        unsigned long long docSize = 0;
        for (auto& P : e.doc->paras) docSize += P.t.size() + 2;
        s.text(1, 1, U("Document size: ") + commas(docSize), C.text);
        s.text(40, 1, U("Free: ") + commas(freeSpace(listDirPath)), C.text);
        int top = 3, bottom = s.h - 3;
        int rows = bottom - top;
        int cols = listCols();
        int cw = s.w / cols;
        for (int i = 0; i < cw * cols && i < s.w; ++i) s.put(i, 2, 0x2500, C.text);
        // keep selection visible
        int selRow = listSel / cols;
        if (selRow < listTop) listTop = selRow;
        if (selRow >= listTop + rows) listTop = selRow - rows + 1;
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                int idx = (listTop + r) * cols + c;
                if (idx >= (int)entries.size()) break;
                const DirEntry& d = entries[idx];
                std::u32string line;
                std::u32string nm = upper(d.name);
                if (d.name == L".") line = padTo(U(" .  <CURRENT>"), 16) + U("<DIR>");
                else if (d.name == L"..") line = padTo(U(" .. <PARENT>"), 16) + U("<DIR>");
                else {
                    if ((int)nm.size() > 14) nm = nm.substr(0, 13) + U("~");
                    line = U(" ") + padTo(nm, 15);
                    if (d.dir) line += U("<DIR>   ");
                    else {
                        std::u32string sz = commas(d.size);
                        line += padTo(std::u32string(std::max(0, 8 - (int)sz.size()), U' ') + sz, 8);
                    }
                    line += U(" ") + fmtFileTime(d.mtime, true);
                }
                uint8_t at = idx == listSel ? C.block : C.text;
                s.fill(c * cw, top + r, cw - 1, 1, U' ', at);
                s.text(c * cw, top + r, line, at, cw - 1);
            }
        }
        for (int r = top; r < bottom; ++r)
            if (cols == 2) s.put(cw - 1, r, 0x2502, C.text);
        if (pr.type != Prompt::NONE) {
            drawStatus(s, s.h - 1);
        } else {
            s.text(0, s.h - 2, "1 Retrieve; 2 Delete; 3 Rename; 4 Print; 5 Text In; 6 Look; 7 Change Directory;", C.text);
            s.text(0, s.h - 1, "8 Copy; 9 Word Search: ", C.text);
            if (!msg.empty()) s.text(30, s.h - 1, msg, C.bold);
            s.put(23, s.h - 1, U'6', C.text);
            s.curX = 23;
            s.curY = s.h - 1;
            s.curOn = true;
        }
    }
    std::wstring selPath() {
        if (entries.empty()) return L"";
        const DirEntry& d = entries[listSel];
        if (d.name == L".") return listDirPath;
        if (d.name == L"..") {
            std::wstring p = dirOf(listDirPath);
            if (p.size() == 2 && p[1] == L':') p += L'\\';
            return p.empty() ? listDirPath : p;
        }
        std::wstring base = listDirPath;
        if (!base.empty() && base.back() != L'\\') base += L'\\';
        return base + d.name;
    }
    void listKey(const Key& k) {
        int cols = listCols();
        int n = (int)entries.size();
        int rows = std::max(1, lastH - 6);
        switch (k.vk) {
            case VK_UP: listSel = std::max(0, listSel - cols); break;
            case VK_DOWN: listSel = std::min(n - 1, listSel + cols); break;
            case VK_LEFT: if (listSel > 0) --listSel; break;
            case VK_RIGHT: if (listSel < n - 1) ++listSel; break;
            case VK_PRIOR: listSel = std::max(0, listSel - rows * cols); break;
            case VK_NEXT: listSel = std::min(n - 1, listSel + rows * cols); break;
            case VK_HOME: listSel = 0; break;
            case VK_END: listSel = n - 1; break;
            case VK_RETURN: listAction(U'6'); break;
            case VK_ESCAPE: mode = M_EDIT; break;
            default:
                if (k.vk == FK(1) || k.vk == FK(7)) mode = M_EDIT;
                break;
        }
    }
    void listChar(char32_t c) {
        if (v51) {
            listChar51(c);
            return;
        }
        if (c == U' ') { mode = M_EDIT; return; }
        if (c >= U'1' && c <= U'9') { listAction(c); return; }
        // jump to first entry starting with letter
        char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
        for (int i = 0; i < (int)entries.size(); ++i) {
            if (!entries[i].name.empty() && (char32_t)towupper(entries[i].name[0]) == u) { listSel = i; break; }
        }
    }
    void listAction(char32_t c) {
        if (entries.empty()) return;
        const DirEntry d = entries[listSel];
        std::wstring path = selPath();
        bool isDirEntry = d.dir;
        switch (c) {
            case U'1':
            case U'5':
                if (isDirEntry) { say("ERROR: Can't retrieve a directory"); return; }
                mode = M_EDIT;
                retrieve(path, c == U'5' ? ENC_CP437 : ENC_AUTO);
                return;
            case U'2':
                if (isDirEntry) { say("ERROR: Can't delete a directory here"); return; }
                askYN(U("Delete ") + upper(path) + U("? (Y/N)"), false, [this, path](bool y) {
                    if (y) {
                        if (!deleteFileW(path)) say("ERROR: Can't delete file");
                        openList(listDirPath, listPat);
                    }
                });
                return;
            case U'3':
                ask("New name: ", fromW(path), [this, path](const std::u32string& v) {
                    if (v.empty()) return;
                    std::wstring to = toW(v);
                    if (to.find(L'\\') == std::wstring::npos && to.find(L':') == std::wstring::npos) to = dirOf(path) + L"\\" + to;
                    if (!renameFileW(path, to)) say("ERROR: Can't rename file");
                    openList(listDirPath, listPat);
                });
                return;
            case U'4': {
                if (isDirEntry) return;
                Editor tmp(std::make_unique<Document>());
                std::wstring err;
                if (!loadDocument(path, *tmp.doc, err) || !A.print(tmp, 0, 0, false, err)) sayErr(err);
                else say("Printing...");
                return;
            }
            case U'6':
                if (isDirEntry) {
                    if (d.name == L".") openList(listDirPath, listPat);
                    else {
                        listSel = 0;
                        listTop = 0;
                        openList(path, listPat);
                    }
                    return;
                }
                look(path);
                return;
            case U'7':
                ask("New directory = ", fromW(listDirPath), [this](const std::u32string& v) {
                    std::wstring w = A.fullPath(toW(v));
                    if (!isDir(w)) { say("ERROR: Invalid drive/path specification"); return; }
                    A.setCwd(w);
                    listSel = 0;
                    listTop = 0;
                    openList(w, listPat);
                });
                return;
            case U'8':
                if (isDirEntry) return;
                ask("Copy this file to: ", U(""), [this, path](const std::u32string& v) {
                    if (v.empty()) return;
                    std::wstring to = A.fullPath(toW(v));
                    if (isDir(to)) to += L"\\" + fileNameOf(path);
                    if (!copyFileW(path, to)) say("ERROR: Can't copy file");
                    openList(listDirPath, listPat);
                });
                return;
            case U'9': say("Word Search is not available"); return;
            default: return;
        }
    }
    void look(const std::wstring& path) {
        Document d;
        std::wstring err;
        lookLines.clear();
        lookName = path;
        if (!loadDocument(path, d, err)) {
            sayErr(err);
            return;
        }
        Layout lay;
        LayoutParams lp;
        lp.width = std::min(lastW, d.set.width());
        lp.tab = d.set.tab;
        lay.build(d, lp);
        std::vector<RowCell> cells;
        for (int li = 0; li < (int)lay.lines.size(); ++li) {
            if ((int)lookLines.size() > lastH) break;
            const VLine& v = lay.lines[li];
            std::u32string line;
            if (v.kind == LK_SOFTPAGE) line.assign(lp.width, U'-');
            else if (v.kind == LK_HARDPAGE) line.assign(lp.width, (char32_t)0x2550);
            else {
                lay.rowCells(d, li, cells);
                for (const RowCell& c : cells) line += c.kind == RC_EMPTY ? U' ' : c.ch;
            }
            lookLines.push_back(line);
        }
        mode = M_LOOK;
    }
    void drawLook(Screen& s) {
        const Scheme& C = sch();
        s.clear(C.text);
        s.text(0, 0, U("File: ") + upper(lookName), C.bold);
        for (int i = 0; i < (int)lookLines.size() && i + 2 < s.h - 1; ++i) s.text(0, i + 2, lookLines[i], C.text);
        s.text(0, s.h - 1, "Press any key to continue.", C.text);
    }

    // ============================================================ spell
    void spellMenu() {
        Editor& e = E();
        if (e.hasSel() && spellAvailable()) {
            Pos a, b;
            e.selRange(a, b);
            e.endSel();
            beginSpell(a.p, b.p, a.o);
            return;
        }
        menuX("Spell: 1 Word; 2 Page; 3 Document; 4 Change Dictionary; 5 Look Up; 6 Count; 7 Grammar: ",
              "Spell: 1 ~W~ord; 2 ~P~age; 3 ~D~ocument; 4 ~N~ew Sup. Dictionary; 5 ~L~ook Up; 6 ~C~ount: ",
              [this](char32_t c) {
            Editor& e = E();
            if (c >= U'1' && c <= U'5' && !spellAvailable()) {
                say("ERROR: Windows spell checker not available");
                return;
            }
            switch (c) {
                case U'1': spellStart(false); break;
                case U'2': {
                    e.ensureLayout();
                    int pg = e.lay.lines[e.lay.lineOf(e.cur)].page;
                    int f = e.lay.firstLineOfPage(pg), l = f;
                    for (int i = f; i < (int)e.lay.lines.size() && e.lay.lines[i].page == pg; ++i) l = i;
                    beginSpell(e.lay.lines[f].p, e.lay.lines[l].p, 0);
                    break;
                }
                case U'3': beginSpell(0, (int)e.doc->paras.size() - 1, 0); break;
                case U'5':
                    ask("Word pattern: ", U(""), [this](const std::u32string& w) {
                        auto s = spellSuggest(w);
                        std::u32string m;
                        for (size_t i = 0; i < s.size() && i < 8; ++i) m += s[i] + U("  ");
                        msg = m.empty() ? U("* Word found *") : m;
                    });
                    break;
                case U'6': msg = wordCountText(); break;
                case U'4': say("Using the Windows dictionary"); break;
                case U'7': grammarMenu(); break;
                default: break;
            }
        });
    }
    // word at cursor; thesaurusMode shows suggestions only
    void spellStart(bool thesaurusMode) {
        if (!spellAvailable()) {
            say("ERROR: Windows spell checker not available");
            return;
        }
        Editor& e = E();
        auto& t = e.doc->paras[e.cur.p].t;
        int s = e.cur.o, x = e.cur.o;
        while (s > 0 && Editor::isWordChar(t[s - 1].c)) --s;
        while (x < (int)t.size() && Editor::isWordChar(t[x].c)) ++x;
        if (x == s) return;
        std::u32string w;
        for (int i = s; i < x; ++i) w += t[i].c;
        if (thesaurusMode) {
            auto sg = spellSuggest(w);
            std::u32string m;
            for (size_t i = 0; i < sg.size() && i < 8; ++i) m += sg[i] + U("  ");
            msg = m.empty() ? U("* Word found *") : U("Alternatives: ") + m;
            return;
        }
        auto errs = spellCheck(w);
        if (errs.empty()) {
            say("* Word found *");
            return;
        }
        beginSpell(e.cur.p, e.cur.p, s);
        sp.errs.clear();
        sp.errs.push_back(SpellErr{s, x - s});
        sp.idx = 0;
        sp.endPara = e.cur.p;
        loadSugg();
    }
    void beginSpell(int p0, int p1, int from) {
        sp = SpellState{};
        sp.para = p0;
        sp.endPara = p1;
        sp.from = from;
        mode = M_SPELL;
        sp.words = 0;
        checkPara();
    }
    std::u32string paraText(int p) {
        std::u32string s;
        for (const Ch& c : E().doc->paras[p].t) s += c.c;
        return s;
    }
    void checkPara() {
        Editor& e = E();
        while (sp.para <= sp.endPara && sp.para < (int)e.doc->paras.size()) {
            std::u32string txt = paraText(sp.para);
            sp.errs.clear();
            for (const SpellErr& r : spellCheck(txt))
                if (r.start >= sp.from) sp.errs.push_back(r);
            sp.idx = 0;
            if (!sp.errs.empty()) {
                loadSugg();
                return;
            }
            sp.from = 0;
            ++sp.para;
        }
        finishSpell();
    }
    void loadSugg() {
        Editor& e = E();
        const SpellErr& r = sp.errs[sp.idx];
        std::u32string w;
        for (int i = r.start; i < r.start + r.len; ++i) w += e.doc->paras[sp.para].t[i].c;
        sp.sugg = spellSuggest(w);
        if (sp.sugg.size() > 26) sp.sugg.resize(26);
        e.anchor = Pos{sp.para, r.start};
        e.cur = Pos{sp.para, r.start + r.len};
        e.selOn = true;
        e.selSticky = false;
    }
    void nextErr() {
        Editor& e = E();
        if (++sp.idx < sp.errs.size()) {
            loadSugg();
            return;
        }
        // re-check the remainder of this paragraph (edits may have shifted things)
        sp.from = e.cur.o;
        checkPara();
    }
    void finishSpell() {
        Editor& e = E();
        e.endSel();
        mode = M_EDIT;
        int w, c, p;
        e.stats(w, c, p);
        msg = U("Word Count: ") + itou(w) + U("   Spell check complete");
    }
    void replaceWord(const std::u32string& w) {
        Editor& e = E();
        const SpellErr r = sp.errs[sp.idx];
        Pos a{sp.para, r.start}, b{sp.para, r.start + r.len};
        uint8_t at = e.doc->paras[sp.para].t[r.start].a;
        e.doc->pushUndo(e.cur, sp.para, sp.para);
        e.doc->erase(a, b);
        e.doc->insert(a, Document::fragFromText(w, at), false);
        int delta = (int)w.size() - r.len;
        for (size_t k = sp.idx + 1; k < sp.errs.size(); ++k) sp.errs[k].start += delta;
        e.cur = Pos{sp.para, r.start + (int)w.size()};
        e.selOn = false;
        nextErr();
    }
    void drawSpell(Screen& s, int textRows) {
        const Scheme& C = sch();
        int y = textRows;
        s.fill(0, y, s.w, 1, 0x2550, C.ruler);
        int cw = s.w / 4;
        for (size_t i = 0; i < sp.sugg.size(); ++i) {
            int col = (int)(i % 4), row = (int)(i / 4);
            if (y + 1 + row >= s.h - 3) break;
            std::u32string t = std::u32string(1, (char32_t)(U'A' + i)) + U(". ") + sp.sugg[i];
            s.text(col * cw + 1, y + 1 + row, t, C.text, cw - 1);
        }
        if (sp.sugg.empty()) s.text(1, y + 1, "(no suggestions)", C.text);
        if (pr.type != Prompt::NONE) {
            drawStatus(s, s.h - 1);
            return;
        }
        if (v51) {
            int x = drawHot(s, 0, s.h - 1, "Not Found: 1 Skip Once; 2 Skip; 3 Add; 4 Edit; 5 Look Up; "
                                           "6 Ignore Numbers: ", C.text);
            s.put(x, s.h - 1, U'0', C.text);
            s.curOn = true;
            s.curX = x;
            s.curY = s.h - 1;
            return;
        }
        s.text(0, s.h - 2, "Not Found!  Select Word or Menu Option (0=Continue): 0", C.bold);
        s.text(0, s.h - 1, "1 Skip Once; 2 Skip; 3 Add Word; 4 Edit; 5 Look Up; 6 Phonetic", C.text);
        s.curOn = true;
        s.curX = 53;
        s.curY = s.h - 2;
    }
    void spellKey(const Key& k) {
        if (k.vk == FK(1) || k.vk == VK_ESCAPE || k.vk == FK(7)) finishSpell();
        else if (k.vk == VK_RETURN) nextErr();
    }
    void spellChar(char32_t c) {
        Editor& e = E();
        char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
        if (v51 && c == U'6') {  // 5.1: 6 Ignore Numbers
            nextErr();
            return;
        }
        if (u >= U'A' && u <= U'Z') {
            size_t i = u - U'A';
            if (i < sp.sugg.size()) replaceWord(sp.sugg[i]);
            return;
        }
        const SpellErr r = sp.errs[sp.idx];
        std::u32string w;
        for (int i = r.start; i < r.start + r.len; ++i) w += e.doc->paras[sp.para].t[i].c;
        switch (c) {
            case U'0': case U'1': nextErr(); break;
            case U'2': spellIgnore(w); nextErr(); break;
            case U'3': spellAdd(w); nextErr(); break;
            case U'4':
                ask("Edit: ", w, [this](const std::u32string& v) {
                    if (!v.empty()) replaceWord(v);
                });
                break;
            case U'5':
            case U'6':
                ask("Word pattern: ", w, [this](const std::u32string& v) {
                    sp.sugg = spellSuggest(v);
                    if (sp.sugg.size() > 26) sp.sugg.resize(26);
                });
                break;
            default: break;
        }
    }

    // ============================================================ thesaurus
    struct ThLine {
        int kind;  // 0 heading, 1 word, 2 antonym heading
        std::u32string text;
        int sense;  // 1-based sense number for the first word of a sense, else 0
    };
    struct ThCol {
        ThesEntry e;
        std::vector<ThLine> lines;
        int top = 0;
    };
    std::vector<ThCol> th;
    int thActive = 0;
    Pos thA, thB;
    bool thHaveWord = false, thPick = false;

    ThCol makeCol(const ThesEntry& e) {
        ThCol c;
        c.e = e;
        for (const ThesGroup& g : e.groups) {
            c.lines.push_back({0, e.head + U(" (") + U(thesPosName(g.pos)) + U(")"), 0});
            int n = 0;
            for (const auto& sense : g.senses) {
                ++n;
                bool first = true;
                for (const auto& wd : sense) {
                    c.lines.push_back({1, wd, first ? n : 0});
                    first = false;
                }
            }
            if (!g.antonyms.empty()) {
                c.lines.push_back({2, U("(ant)"), 0});
                for (const auto& wd : g.antonyms) c.lines.push_back({1, wd, 0});
            }
        }
        return c;
    }

    void thesExit() {
        mode = M_EDIT;
        thPick = false;
        Editor& e = E();
        if (e.selOn && !e.selSticky) {
            Pos a, b;
            e.selRange(a, b);
            e.endSel();
            e.cur = b;
        }
    }

    void thesStart() {
        Editor& e = E();
        if (!thesAvailable()) {
            say("ERROR: Thesaurus data not found");
            return;
        }
        th.clear();
        thActive = 0;
        thPick = false;
        Pos a, b;
        thHaveWord = e.wordAt(a, b);
        if (thHaveWord) {
            thA = a;
            thB = b;
            ThesEntry te;
            if (thesLookup(e.doc->text(a, b), te)) {
                th.push_back(makeCol(te));
                mode = M_THES;
                e.anchor = a;  // highlight the word while the thesaurus is up
                e.cur = b;
                e.selOn = true;
                e.selSticky = false;
                return;
            }
            msg = U("Word not found -- ") + e.doc->text(a, b);
        }
        ask("Word: ", U(""), [this](const std::u32string& v) {
            if (v.empty()) return;
            ThesEntry te;
            if (!thesLookup(v, te)) {
                msg = U("Word not found -- ") + v;
                return;
            }
            th.push_back(makeCol(te));
            thActive = 0;
            mode = M_THES;
        });
    }

    // visible word lines of the active column get letters A..Z
    struct Lettered {
        int col, line;
    };
    std::vector<Lettered> letters(int rows) {
        std::vector<Lettered> v;
        if (thActive < 0 || thActive >= (int)th.size()) return v;
        ThCol& c = th[thActive];
        for (int r = 0; r < rows && c.top + r < (int)c.lines.size() && v.size() < 26; ++r)
            if (c.lines[c.top + r].kind == 1) v.push_back({thActive, c.top + r});
        return v;
    }
    int thRows() const { return lastH - std::max(4, lastH / 3) - 2; }

    void drawThes(Screen& s, int y0) {
        const Scheme& C = sch();
        Editor& e = E();
        (void)e;
        s.fill(0, y0, s.w, 1, 0x2550, C.ruler);
        int rows = s.h - y0 - 2;
        int cols = 3, cw = s.w / cols;
        auto lett = letters(rows);
        for (int ci = 0; ci < (int)th.size() && ci < cols; ++ci) {
            ThCol& c = th[ci];
            int x = ci * cw;
            if (ci) for (int r = 0; r < rows; ++r) s.put(x - 1, y0 + 1 + r, 0x2502, C.text);
            for (int r = 0; r < rows; ++r) {
                int li = c.top + r;
                if (li >= (int)c.lines.size()) break;
                const ThLine& L = c.lines[li];
                int y = y0 + 1 + r;
                if (L.kind == 0) { s.text(x, y, L.text, C.bold, cw - 1); continue; }
                if (L.kind == 2) { s.text(x + 1, y, L.text, C.bold, cw - 2); continue; }
                if (L.sense) s.text(x + 1, y, itou(L.sense), C.text);
                char32_t letter = 0;
                for (size_t k = 0; k < lett.size(); ++k)
                    if (lett[k].col == ci && lett[k].line == li) letter = U'A' + (char32_t)k;
                if (letter) s.put(x + 4, y, letter, C.bold);
                bool head = thesIsHead(L.text);
                if (head) s.put(x + 6, y, 0x2022, C.text);
                s.text(x + 7, y, L.text, ci == thActive ? C.text : C.text, cw - 8);
            }
            if (ci == thActive) s.put(x + cw - 2, y0, 0x25BC, C.ruler);
        }
        if (pr.type != Prompt::NONE) {
            drawStatus(s, s.h - 1);
            return;
        }
        if (!msg.empty()) s.text(0, s.h - 2, fitMsg(msg, s.w), C.bold);
        s.text(0, s.h - 1, thPick ? "Press letter for word" : "1 Replace Word; 2 View Doc; 3 Look Up Word; 4 Clear Column: 0", C.text);
        s.curOn = true;
        s.curX = thPick ? 21 : 61;
        s.curY = s.h - 1;
    }

    void thesKey(const Key& k) {
        if (th.empty()) { thesExit(); return; }
        ThCol& c = th[thActive];
        int rows = thRows();
        switch (k.vk) {
            case VK_LEFT: if (thActive > 0) --thActive; break;
            case VK_RIGHT: if (thActive + 1 < (int)th.size()) ++thActive; break;
            case VK_UP: c.top = std::max(0, c.top - 1); break;
            case VK_DOWN: if (c.top + rows < (int)c.lines.size()) ++c.top; break;
            case VK_PRIOR: c.top = std::max(0, c.top - rows); break;
            case VK_NEXT: c.top = std::min(std::max(0, (int)c.lines.size() - rows), c.top + rows); break;
            case VK_HOME: c.top = 0; break;
            default:
                if (k.vk == VK_RETURN || k.vk == VK_ESCAPE || k.vk == FK(1) || k.vk == FK(7)) {
                    if (thPick) thPick = false;
                    else thesExit();
                }
                break;
        }
    }

    void thesChar(char32_t ch) {
        char32_t u = (ch >= U'a' && ch <= U'z') ? ch - 32 : ch;
        auto lett = letters(thRows());
        if (u >= U'A' && u <= U'Z') {
            size_t i = u - U'A';
            if (i >= lett.size()) return;
            const std::u32string wd = th[lett[i].col].lines[lett[i].line].text;
            if (thPick) {
                thPick = false;
                if (!thHaveWord) { say("No word in the document to replace"); return; }
                E().replaceWord(thA, thB, wd);
                thesExit();
                return;
            }
            ThesEntry te;
            if (!thesIsHead(wd) || !thesLookup(wd, te)) {
                msg = U("Not a headword -- ") + wd;
                return;
            }
            // open in the column to the right (WordPerfect shows three at a time)
            th.erase(th.begin() + thActive + 1, th.end());
            th.push_back(makeCol(te));
            if (th.size() > 3) th.erase(th.begin());
            thActive = (int)th.size() - 1;
            msg.clear();
            return;
        }
        switch (ch) {
            case U'1': thPick = true; break;
            case U'2': thesExit(); break;
            case U'3':
                ask("Word: ", U(""), [this](const std::u32string& v) {
                    ThesEntry te;
                    if (v.empty()) return;
                    if (!thesLookup(v, te)) { msg = U("Word not found -- ") + v; return; }
                    th.push_back(makeCol(te));
                    if (th.size() > 3) th.erase(th.begin());
                    thActive = (int)th.size() - 1;
                });
                break;
            case U'4':
                th.erase(th.begin() + thActive);
                if (th.empty()) thesExit();
                else thActive = std::min(thActive, (int)th.size() - 1);
                break;
            case U'0': case U' ': thesExit(); break;
            default: break;
        }
    }

    // ============================================================ grammar
    std::vector<GrammarIssue> gi;
    size_t gIdx = 0;
    GrammarStats gst;
    GrammarOptions gopt;
    int gFixed = 0;
    bool gAfterStats = false;  // stats screen ends the session

    std::vector<std::u32string> paraTexts() {
        std::vector<std::u32string> v;
        for (const Para& P : E().doc->paras) {
            std::u32string s;
            for (const Ch& c : P.t) s += c.c;
            v.push_back(s);
        }
        return v;
    }

    void grammarMenu() {
        static const char* lv[] = {"Casual", "Standard", "Formal"};
        std::string label = std::string("Grammar: 1 Casual; 2 Standard; 3 Formal; 4 Statistics only (now ") +
                            lv[std::clamp(A.set.gramLevel, 0, 2)] + "): ";
        pr = Prompt{};
        pr.type = Prompt::MENU;
        pr.label = U(label.c_str());
        pr.onMenu = [this](char32_t c) {
            if (c >= U'1' && c <= U'3') {
                A.set.gramLevel = (int)(c - U'1');
                A.saveSettings();
                grammarStart(false);
            } else if (c == U'4') {
                grammarStart(true);
            }
        };
    }

    void grammarStart(bool statsOnly) {
        gopt = GrammarOptions{};
        gopt.strictness = (GramStrict)std::clamp(A.set.gramLevel, 0, 2);
        gi = grammarCheck(paraTexts(), gopt, gst);
        gIdx = 0;
        gFixed = 0;
        if (statsOnly || gi.empty()) {
            if (!statsOnly) msg = U("No problems found");
            gAfterStats = true;
            mode = M_GSTATS;
            return;
        }
        mode = M_GRAM;
        gramShow();
    }

    void gramShow() {
        Editor& e = E();
        // skip issues whose rule was ignored during this session
        while (gIdx < gi.size()) {
            bool ign = false;
            for (auto& r : gopt.ignoredRules) ign = ign || r == gi[gIdx].rule;
            if (!ign) break;
            ++gIdx;
        }
        if (gIdx >= gi.size()) {
            gramFinish();
            return;
        }
        const GrammarIssue& g = gi[gIdx];
        e.anchor = Pos{g.p, g.start};
        e.cur = Pos{g.p, g.start + g.len};
        e.selOn = true;
        e.selSticky = false;
        noScroll = false;
    }

    void gramFinish() {
        Editor& e = E();
        if (e.selOn && !e.selSticky) {
            Pos a, b;
            e.selRange(a, b);
            e.endSel();
            e.cur = b;
        }
        // statistics reflect the corrected text
        GrammarOptions o = gopt;
        std::vector<GrammarIssue> left = grammarCheck(paraTexts(), o, gst);
        (void)left;
        gAfterStats = true;
        mode = M_GSTATS;
    }

    void gstatsDone() {
        msg.clear();
        if (gAfterStats) {
            mode = M_EDIT;
            if (gFixed) msg = itou(gFixed) + U(" correction(s) made");
        } else {
            mode = M_GRAM;
        }
    }

    // replace the current problem text; adjust later problems in the same paragraph
    void gramReplace(const std::u32string& with0) {
        Editor& e = E();
        GrammarIssue g = gi[gIdx];
        std::u32string with = with0;
        Pos a{g.p, g.start}, b{g.p, g.start + g.len};
        if (with == U("\x7f")) {
            // delete the phrase and one neighbouring space
            with.clear();
            auto& t = e.doc->paras[g.p].t;
            if (b.o < (int)t.size() && t[b.o].c == U' ') ++b.o;
            else if (a.o > 0 && t[a.o - 1].c == U' ') --a.o;
        }
        int oldLen = b.o - a.o;
        uint8_t at = a.o < (int)e.doc->paras[g.p].t.size() ? e.doc->paras[g.p].t[a.o].a : 0;
        e.endSel();
        e.doc->pushUndo(e.cur, g.p, g.p);
        e.doc->erase(a, b);
        if (!with.empty()) e.doc->insert(a, Document::fragFromText(with, at), false);
        int delta = (int)with.size() - oldLen;
        for (size_t k = gIdx + 1; k < gi.size(); ++k) {
            if (gi[k].p != g.p) continue;
            if (gi[k].start >= g.start + g.len) gi[k].start += delta;
            else if (gi[k].start >= g.start) gi[k].len = 0;  // overlapped: stale
        }
        ++gFixed;
        e.cur = Pos{g.p, a.o + (int)with.size()};
    }

    void gramNext() {
        ++gIdx;
        while (gIdx < gi.size() && gi[gIdx].len == 0) ++gIdx;
        gramShow();
    }

    void drawGram(Screen& s, int y0) {
        const Scheme& C = sch();
        if (gIdx >= gi.size()) return;
        const GrammarIssue& g = gi[gIdx];
        std::u32string title = U(" Grammar - problem ") + itou((long long)gIdx + 1) + U(" of ") + itou((long long)gi.size()) + U(" ");
        s.fill(0, y0, s.w, 1, 0x2550, C.ruler);
        s.text(2, y0, title, C.ruler);
        static const char* lv[] = {"Casual", "Standard", "Formal"};
        std::u32string mode_ = U(" ") + U(lv[std::clamp(A.set.gramLevel, 0, 2)]) + U(" ");
        s.text(s.w - (int)mode_.size() - 2, y0, mode_, C.ruler);
        int y = y0 + 2;
        s.text(2, y, U(gramCatName(g.cat)) + U(": ") + g.rule, C.bold);
        y += 2;
        // wrap the message
        std::u32string m = g.message;
        int width = s.w - 4;
        while (!m.empty() && y < s.h - 4) {
            int cut = (int)m.size() <= width ? (int)m.size() : width;
            if (cut < (int)m.size()) {
                int sp = (int)m.rfind(U' ', cut);
                if (sp > 0) cut = sp;
            }
            s.text(2, y++, m.substr(0, cut), C.text);
            m = cut < (int)m.size() ? m.substr(cut + 1) : U("");
        }
        y++;
        if (!g.suggestion.empty() && y < s.h - 3) {
            std::u32string sg = g.suggestion == U("\x7f") ? U("(delete)") : g.suggestion;
            s.text(2, y, U("Suggestion: "), C.text);
            s.text(14, y, sg, C.under, s.w - 16);
        }
        if (pr.type != Prompt::NONE) {
            drawStatus(s, s.h - 1);
            return;
        }
        s.fill(0, s.h - 2, s.w, 1, 0x2550, C.ruler);
        std::string menu = g.suggestion.empty() ? "2 Skip; 3 Ignore Rule; 4 Edit; 5 Statistics: 0"
                                                : "1 Replace; 2 Skip; 3 Ignore Rule; 4 Edit; 5 Statistics: 0";
        s.text(0, s.h - 1, menu.c_str(), C.text);
        s.curOn = true;
        s.curX = (int)menu.size() - 1;
        s.curY = s.h - 1;
    }

    void gramKey(const Key& k) {
        if (k.vk == FK(1) || k.vk == FK(7) || k.vk == VK_ESCAPE) gramFinish();
        else if (k.vk == VK_RETURN) gramNext();
    }

    void gramChar(char32_t c) {
        if (gIdx >= gi.size()) return;
        const GrammarIssue g = gi[gIdx];
        switch (c) {
            case U'1':
                if (!g.suggestion.empty()) {
                    gramReplace(g.suggestion);
                    gramNext();
                }
                break;
            case U'0': case U'2': case U' ': gramNext(); break;
            case U'3':
                gopt.ignoredRules.push_back(g.rule);
                gramNext();
                break;
            case U'4':
                ask("Edit: ", E().doc->text(Pos{g.p, g.start}, Pos{g.p, g.start + g.len}), [this](const std::u32string& v) {
                    if (gIdx < gi.size()) {
                        gramReplace(v.empty() ? U("\x7f") : v);
                        gramNext();
                    }
                });
                break;
            case U'5':
                gAfterStats = false;
                mode = M_GSTATS;
                break;
            default: break;
        }
    }

    void drawGStats(Screen& s) {
        const Scheme& C = sch();
        s.clear(C.text);
        lastW = s.w;
        lastH = s.h;
        Editor& e = E();
        s.text(0, 0, "Grammar Statistics", C.bold);
        std::u32string fn = e.doc->path.empty() ? U("(untitled)") : upper(fileNameOf(e.doc->path));
        s.text(s.w - (int)fn.size() - 1, 0, fn, C.text);
        s.fill(0, 1, s.w, 1, 0x2550, C.ruler);
        auto num = [](double v, int dec) {
            char b[32];
            snprintf(b, sizeof b, "%.*f", dec, v);
            return U(b);
        };
        int y = 3, x2 = 40;
        s.text(1, y, "Counts", C.bold);
        s.text(x2, y, "Averages", C.bold);
        s.text(3, y + 1, U("Paragraphs ") + itou(gst.paragraphs), C.text);
        s.text(3, y + 2, U("Sentences  ") + itou(gst.sentences), C.text);
        s.text(3, y + 3, U("Words      ") + itou(gst.words), C.text);
        s.text(3, y + 4, U("Syllables  ") + itou(gst.syllables), C.text);
        s.text(x2 + 2, y + 1, U("Words per sentence    ") + num(gst.wordsPerSentence(), 1), C.text);
        s.text(x2 + 2, y + 2, U("Syllables per word    ") + num(gst.syllablesPerWord(), 2), C.text);
        s.text(x2 + 2, y + 3, U("Letters per word      ") + num(gst.lettersPerWord(), 1), C.text);
        s.text(x2 + 2, y + 4, U("Longest sentence      ") + itou(gst.longest) + U(" words"), C.text);
        y += 6;
        double fe = gst.fleschEase();
        const char* feTxt = fe >= 90 ? "very easy" : fe >= 80 ? "easy" : fe >= 70 ? "fairly easy" : fe >= 60 ? "standard"
                          : fe >= 50 ? "fairly difficult" : fe >= 30 ? "difficult" : "very difficult";
        s.text(1, y, "Readability", C.bold);
        s.text(3, y + 1, U("Flesch Reading Ease      ") + num(fe, 1) + U("   (") + U(feTxt) + U(")"), C.text);
        s.text(3, y + 2, U("Flesch-Kincaid Grade     ") + num(gst.fleschKincaid(), 1), C.text);
        s.text(3, y + 3, U("Gunning Fog Index        ") + num(gst.fog(), 1), C.text);
        y += 5;
        s.text(1, y, "Style", C.bold);
        int pct = gst.sentences ? gst.passive * 100 / gst.sentences : 0;
        s.text(3, y + 1, U("Passive sentences  ") + itou(gst.passive) + U("  (") + itou(pct) + U("%)"), C.text);
        s.text(3, y + 2, U("Long sentences     ") + itou(gst.longSentences) + U("  (over ") + itou(gopt.longSentence) + U(" words)"), C.text);
        y += 4;
        if (y < s.h - 3) {
            s.text(1, y, gAfterStats ? "Problems remaining" : "Problems found", C.bold);
            std::u32string pr_ = U("Grammar ") + itou(gst.issues[0]) + U("   Punctuation ") + itou(gst.issues[1]) +
                                 U("   Usage ") + itou(gst.issues[2]) + U("   Style ") + itou(gst.issues[3]);
            s.text(3, y + 1, pr_, C.text);
            if (gAfterStats && gFixed) s.text(3, y + 2, itou(gFixed) + U(" correction(s) made this session"), C.text);
        }
        if (!msg.empty()) s.text(0, s.h - 2, fitMsg(msg, s.w), C.bold);
        s.text(0, s.h - 1, "Press any key to continue.", C.text);
    }

    // ================================================================ tables, columns, tabs, notes
    // ---- footnote editor
    std::unique_ptr<Editor> noteEd;
    enum { NK_FOOT = 0, NK_HEADER, NK_FOOTER, NK_COMMENT };
    int noteKind = NK_FOOT;  // what the note editor holds: footnote, header, footer, comment
    int noteId = 0;   // note / comment being edited (0 = a new one)
    std::u32string noteMsg;  // shown when the editor closes
    int noteNum = 1;  // the number shown at the top of the note screen
    // ---- tab ruler
    std::vector<TabStop> tabEd, tabOrig;  // positions relative to the left margin
    std::vector<int> tabLeaders;          // stops shown with a dot leader (display only)
    int tabCur = 0;                       // cursor (relative column)
    int tabScroll = 0;
    std::u32string tabNum;                // number being typed
    bool tabRel = true;                   // 5.1 Type: relative to the margin
    bool tabFromForm = false;
    // ---- columns
    int colDefN = 2;                      // number of columns of the last Column Def

    // "B2" for the table cell the cursor is in ("" outside tables)
    std::u32string cellName(Editor& e) {
        const Para& P = e.doc->paras[e.cur.p];
        int t0, t1;
        if (!P.table || !e.doc->tableRange(e.cur.p, t0, t1)) return U("");
        int r = 0;
        for (int q = t0 + 1; q <= e.cur.p; ++q)
            if (e.doc->paras[q].row != e.doc->paras[q - 1].row) ++r;
        std::u32string o;
        int c = P.col;
        if (c >= 26) o += (char32_t)(U'A' + c / 26 - 1);
        o += (char32_t)(U'A' + c % 26);
        return o + itou(r + 1);
    }
    // newspaper column the cursor is in (1-based, 0 = not in columns)
    int colNumber(Editor& e) {
        const Para& P = e.doc->paras[e.cur.p];
        if (P.table || P.ncols < 2) return 0;
        e.ensureLayout();
        LSeg sg;
        if (!e.lay.segOf(e.lay.lineOf(e.cur), e.cur, sg)) return 1;
        return std::clamp(sg.x0 / (colWidth(e, P.ncols) + Layout::kColGap) + 1, 1, (int)P.ncols);
    }
    // paragraphs [p0,p1] of the cell the cursor is in, and its width
    void tblCell(Editor& e, int& p0, int& p1, int& w) {
        p0 = p1 = -1;
        w = 0;
        const Para& P = e.doc->paras[e.cur.p];
        if (!P.table) return;
        auto same = [&](int q) {
            const Para& Q = e.doc->paras[q];
            return Q.table == P.table && Q.row == P.row && Q.col == P.col;
        };
        p0 = p1 = e.cur.p;
        while (p0 > 0 && same(p0 - 1)) --p0;
        while (p1 + 1 < (int)e.doc->paras.size() && same(p1 + 1)) ++p1;
        const TableDef* d = e.doc->tableOf(P);
        w = d && P.col < d->widths.size() ? std::max(2, (int)d->widths[P.col]) : 10;
    }

    // ------------------------------------------------------------ footnotes
    void footnoteMenu() {
        if (v51) {
            menu51("1 ~F~ootnote; 2 ~E~ndnote; 3 Endnote ~P~lacement: 0", [this](char32_t c) {
                if (c == U'1')
                    menu51("Footnote: 1 ~C~reate; 2 ~E~dit; 3 ~N~ew Number; 4 ~O~ptions: 0", [this](char32_t d) { noteAction(d); });
                else if (c == U'2' || c == U'3') na("Endnotes");
            });
        } else {
            menu("1 Create; 2 Edit; 3 New #; 4 Options; 5 Create Endnote; 6 Edit Endnote: ", [this](char32_t d) {
                if (d == U'5' || d == U'6') say("Endnotes are not available");
                else noteAction(d);
            });
        }
    }
    int noteIdForNumber(Editor& e, int n) {
        e.ensureLayout();
        for (auto& kv : e.doc->notes)
            if (e.lay.noteNumber(kv.first) == n) return kv.first;
        return 0;
    }
    void noteAction(char32_t d) {
        Editor& e = A.ed();
        e.ensureLayout();
        if (d == U'1') {
            openNote(0);
        } else if (d == U'2') {
            // default: the next footnote at or after the cursor
            int def = 0;
            for (int p = e.cur.p; p < (int)e.doc->paras.size() && !def; ++p) {
                const auto& t = e.doc->paras[p].t;
                for (int i = p == e.cur.p ? std::max(0, e.cur.o - 1) : 0; i < (int)t.size(); ++i)
                    if (isNoteRef(t[i].c)) { def = e.lay.noteNumber((int)(t[i].c - NOTE_BASE)); break; }
            }
            if (!def) def = 1;
            ask(v51 ? "Footnote number? " : "Ftn #? ", itou(def), [this](const std::u32string& v) {
                int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                int id = noteIdForNumber(A.ed(), n);
                if (!id) { say(v51 ? "ERROR: Footnote not found" : "ERROR: Not found"); return; }
                openNote(id);
            });
        } else if (d == U'3') {
            ask(v51 ? "Footnote number? " : "Ftn #? ", U("1"), [this](const std::u32string&) {
                if (v51) na("Footnote New Number");
                else say("New footnote numbers are not available");
            });
        } else if (d == U'4') {
            if (v51) na("Footnote Options");
            else say("Footnote options are not available");
        }
    }
    // header / footer / comment text in the same full-screen editor
    void openTextEd(int kind, const Frag& text, int id = 0) {
        Editor& e = A.ed();
        auto d = std::make_shared<Document>();
        d->set = e.doc->set;
        d->number = e.doc->number;
        d->paras = text;
        if (d->paras.empty()) d->paras.resize(1);
        for (Para& P : d->paras) P.table = 0, P.ncols = 0, P.pageBefore = false;
        d->dirty = false;
        noteEd = std::make_unique<Editor>(d);
        noteEd->enterEndsFormat = true;
        noteEd->autoIndent = false;
        noteEd->cur = d->end();
        noteKind = kind;
        noteId = id;
        noteNum = 0;
        reveal = false;
        msg.clear();
        mode = M_NOTE;
    }
    void openNote(int id) {
        noteKind = NK_FOOT;
        Editor& e = A.ed();
        e.ensureLayout();
        auto d = std::make_shared<Document>();
        d->set = e.doc->set;
        d->set.marginR = std::max(d->set.marginL + 12, d->set.marginR - 3);  // room for the note number
        d->number = e.doc->number;
        if (id) {
            auto it = e.doc->notes.find(id);
            if (it != e.doc->notes.end()) d->paras = it->second;
            noteNum = e.lay.noteNumber(id);
        } else {
            int n = 1;  // references before the cursor
            for (int p = 0; p <= e.cur.p; ++p) {
                const auto& t = e.doc->paras[p].t;
                int end = p == e.cur.p ? std::min(e.cur.o, (int)t.size()) : (int)t.size();
                for (int i = 0; i < end; ++i)
                    if (isNoteRef(t[i].c)) ++n;
            }
            noteNum = n;
        }
        if (d->paras.empty()) d->paras.resize(1);
        for (Para& P : d->paras) P.table = 0, P.ncols = 0;
        d->dirty = false;
        noteEd = std::make_unique<Editor>(d);
        noteEd->enterEndsFormat = true;
        noteEd->autoIndent = false;
        noteEd->cur = id ? d->end() : Pos{0, 0};
        noteId = id;
        reveal = false;
        msg.clear();
        mode = M_NOTE;
    }
    void finishNote() {
        Frag f = noteEd ? noteEd->doc->paras : Frag(1);
        while (f.size() > 1 && f.back().t.empty()) f.pop_back();
        mode = M_EDIT;
        reveal = false;
        Editor& e = A.ed();
        bool blank = true;
        for (const Para& P : f)
            if (!P.t.empty()) blank = false;
        switch (noteKind) {
            case NK_HEADER:
            case NK_FOOTER:
                e.setHeader(noteKind == NK_FOOTER, blank ? Frag() : f);
                break;
            case NK_COMMENT:
                if (noteId) e.setCommentText(noteId, f);
                else if (!blank) e.insertComment(f, fromW(A.set.userName));
                break;
            default:
                if (noteId) e.setFootnoteText(noteId, f);
                else e.insertFootnote(f);
                break;
        }
        noteEd.reset();
        noteKind = NK_FOOT;
        if (!noteMsg.empty()) msg = noteMsg;
        noteMsg.clear();
    }
    void noteKey(const Key& k) {
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            int n = k.vk - FK(1) + 1, mod = k.ctrl ? 1 : k.shift ? 2 : k.alt ? 3 : 0;
            if (n == 7 && mod == 0) { finishNote(); return; }
            static const int ok[] = {10, 20, 22, 33, 40, 41, 42, 43, 60, 62, 63, 80, 110, 120};
            if (std::find(std::begin(ok), std::end(ok), n * 10 + mod) == std::end(ok)) {
                if (v51) na(noteKind == NK_FOOT ? "This feature in the footnote editor" : "This feature here");
                else say(noteKind == NK_FOOT ? "Not available in a footnote" : "Not available here");
                return;
            }
        }
        editKey(k);
    }
    void drawNote(Screen& s) {
        const Scheme& C = sch();
        int textRows = s.h - 1;
        if (reveal) textRows = v51 ? std::max(2, s.h - 2 - revealSize) : (s.h - 2) / 2;
        bool foot = noteKind == NK_FOOT;
        drawText(s, 0, textRows, foot ? 3 : 0);
        if (foot && E().top == 0) s.text(0, 0, itou(noteNum), v51 ? supAttr() : C.text);
        drawStatus(s, textRows);
        if (reveal) drawReveal(s, textRows + 1);
    }

    // ------------------------------------------------------------ tab ruler
    int tabMaxRel() { return std::max(160, A.ed().doc->set.marginR + 20) - A.ed().doc->set.marginL; }
    void openTabs(bool fromForm) {
        Editor& e = A.ed();
        e.ensureLayout();
        tabEd.clear();
        tabLeaders.clear();
        if (const std::vector<TabStop>* ts = e.tabStops()) tabEd = *ts;
        if (tabEd.empty()) {
            int t = std::max(1, e.doc->set.tab);
            if (v51)  // 5.1 initial codes: Rel; -1", every 0.5"
                for (int p = -t; p >= -e.doc->set.marginL; p -= t) tabEd.insert(tabEd.begin(), TabStop{(int16_t)p, TAB_LEFT});
            for (int p = t; p <= tabMaxRel(); p += t) tabEd.push_back(TabStop{(int16_t)p, TAB_LEFT});
        }
        tabOrig = tabEd;
        tabCur = 0;
        tabScroll = e.leftCol;
        tabNum.clear();
        tabFromForm = fromForm;
        msg.clear();
        mode = M_TABS;
    }
    void closeTabs(bool apply) {
        mode = tabFromForm && !forms.empty() ? M_FORM : M_EDIT;
        if (!apply || tabEd == tabOrig) return;
        A.ed().setTabStops(tabEd, true);
    }
    int tabAt(int rel) {
        for (int i = 0; i < (int)tabEd.size(); ++i)
            if (tabEd[i].pos == rel) return i;
        return -1;
    }
    void setTab(int rel, uint8_t kind) {
        int i = tabAt(rel);
        if (i >= 0) tabEd[i].kind = kind;
        else {
            tabEd.push_back(TabStop{(int16_t)rel, kind});
            std::sort(tabEd.begin(), tabEd.end(), [](const TabStop& a, const TabStop& b) { return a.pos < b.pos; });
        }
    }
    void delTab(int rel) {
        int i = tabAt(rel);
        if (i >= 0) tabEd.erase(tabEd.begin() + i);
        tabLeaders.erase(std::remove(tabLeaders.begin(), tabLeaders.end(), rel), tabLeaders.end());
    }
    // "n" or "n,m" (every m from n): 4.2 positions, 5.1 measurements
    void tabNumber(const std::u32string& v) {
        Editor& e = A.ed();
        int mL = e.doc->set.marginL;
        auto conv = [&](const std::u32string& t, bool isStart, int& out) {
            if (!v51) {
                char* end = nullptr;
                std::string u = toUtf8(t);
                long n = strtol(u.c_str(), &end, 10);
                if (end == u.c_str()) return false;
                out = (int)n - (isStart ? mL : 0);
                return true;
            }
            double in, sign = 1;
            std::u32string m = t;
            if (!m.empty() && (m[0] == U'-' || m[0] == U'+')) {
                sign = m[0] == U'-' ? -1 : 1;
                m = m.substr(1);
            }
            if (!parseMeas(m, unitE, true, in)) return false;
            in *= sign;
            int cols = (int)(in * 10 + (in < 0 ? -0.5 : 0.5));
            out = isStart && !tabRel ? cols - mL : cols;
            return true;
        };
        size_t comma = v.find(U',');
        int start = 0, step = 0;
        if (!conv(v.substr(0, comma), true, start)) { say("ERROR: Invalid entry"); return; }
        if (comma != std::u32string::npos) {
            if (!conv(v.substr(comma + 1), false, step) || step < 1) { say("ERROR: Invalid entry"); return; }
            for (int p = start; p <= tabMaxRel(); p += step)
                if (p >= -mL) setTab(p, TAB_LEFT);
        } else if (start >= -mL && start <= tabMaxRel()) setTab(start, TAB_LEFT);
        else { say("ERROR: Invalid entry"); return; }
        tabCur = std::clamp(start, -mL, tabMaxRel());
    }
    void tabKey(const Key& k) {
        Editor& e = A.ed();
        int mL = e.doc->set.marginL;
        if (k.vk == FK(7) && !k.ctrl && !k.alt && !k.shift) { closeTabs(true); return; }
        if (k.vk == FK(1) || k.vk == VK_ESCAPE) {
            if (!tabNum.empty()) tabNum.clear();
            else closeTabs(false);
            return;
        }
        if (k.vk == VK_RETURN) {
            if (!tabNum.empty()) {
                std::u32string v = tabNum;
                tabNum.clear();
                tabNumber(v);
            }
            return;
        }
        if (k.vk == VK_BACK && !tabNum.empty()) { tabNum.pop_back(); return; }
        bool printable = !k.ctrl && !k.alt && (k.vk == VK_SPACE || (k.vk >= 0x30 && k.vk <= 0x5A) || (k.vk >= 0xBA && k.vk <= 0xDF));
        if (printable) return;  // the character arrives in tabChar
        tabNum.clear();
        switch (k.vk) {
            case VK_LEFT: tabCur = k.ctrl ? std::max(-mL, tabCur - 10) : std::max(-mL, tabCur - 1); break;
            case VK_RIGHT: tabCur = k.ctrl ? std::min(tabMaxRel(), tabCur + 10) : std::min(tabMaxRel(), tabCur + 1); break;
            case VK_HOME: tabCur = k.ctrl ? -mL : 0; break;
            case VK_UP:  // previous / next tab stop
                for (int i = (int)tabEd.size() - 1; i >= 0; --i)
                    if (tabEd[i].pos < tabCur) { tabCur = tabEd[i].pos; break; }
                break;
            case VK_DOWN:
                for (const TabStop& t : tabEd)
                    if (t.pos > tabCur) { tabCur = t.pos; break; }
                break;
            case VK_END:
                if (k.ctrl) {  // Delete EOL: clear the tabs from the cursor on
                    tabEd.erase(std::remove_if(tabEd.begin(), tabEd.end(), [this](const TabStop& t) { return t.pos >= tabCur; }),
                                tabEd.end());
                } else if (!tabEd.empty()) tabCur = tabEd.back().pos;
                break;
            case VK_DELETE: delTab(tabCur); break;
            case VK_BACK:
                if (tabCur > -mL) delTab(--tabCur);
                break;
            default: break;
        }
    }
    void tabChar(char32_t c) {
        char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
        bool numCh = (c >= U'0' && c <= U'9') || (!tabNum.empty() && (c == U',' || (v51 && (c == U'.' || c == U'"' || u == U'C' ||
                                                                      u == U'I' || u == U'P' || u == U'W' || u == U'U')))) ||
                     (v51 && tabNum.empty() && (c == U'-' || c == U'+'));
        if (numCh) {
            if (tabNum.size() < 20) tabNum += c;
            return;
        }
        switch (u) {
            case U'L': setTab(tabCur, TAB_LEFT); break;
            case U'R': setTab(tabCur, TAB_RIGHT); break;
            case U'C': setTab(tabCur, TAB_CENTER); break;
            case U'D': setTab(tabCur, TAB_DECIMAL); break;
            case U'.':
                if (tabAt(tabCur) >= 0) {
                    auto it = std::find(tabLeaders.begin(), tabLeaders.end(), tabCur);
                    if (it == tabLeaders.end()) tabLeaders.push_back(tabCur);
                    else tabLeaders.erase(it);
                    say(v51 ? "Dot leaders print as spaces in RetroWrite" : "Dot leaders are printed as spaces");
                }
                break;
            case U'T':
                if (v51)
                    menu51("Tab Type: 1 ~A~bsolute; 2 ~R~elative to Margin: 0", [this](char32_t d) {
                        if (d == U'1') tabRel = false;
                        else if (d == U'2') tabRel = true;
                    });
                break;
            default: break;
        }
    }
    void drawTabs(Screen& s) {
        const Scheme& C = sch();
        Editor& e = A.ed();
        int mL = e.doc->set.marginL;
        int textRows = s.h - 4;
        drawText(s, 0, textRows);
        // keep the cursor on screen
        if (tabCur < tabScroll) tabScroll = tabCur;
        if (tabCur >= tabScroll + s.w) tabScroll = tabCur - s.w + 1;
        int y1 = s.h - 4, y2 = s.h - 3;
        s.fill(0, y1, s.w, 2, U' ', C.text);
        auto modp = [](int a, int m) { return ((a % m) + m) % m; };
        for (int x = 0; x < s.w; ++x) {
            int rel = tabScroll + x, abs = mL + rel;
            if (abs < 0) continue;
            if (!v51) {  // 4.2: position scale 0    ^    1    ^    2
                char32_t g = abs % 10 == 0 ? (char32_t)(U'0' + (abs / 10) % 10) : abs % 5 == 0 ? U'^' : U' ';
                s.put(x, y2, g, C.text);
            } else {  // 5.1: inch ruler with labels above
                int r = tabRel ? rel : abs;
                char32_t g = modp(r, 10) == 0 ? U'|' : modp(r, 5) == 0 ? U'^' : U'.';
                s.put(x, y2, g, C.text);
                if (modp(r, 10) == 0) {
                    int in = r >= 0 ? r / 10 : -((-r) / 10);
                    std::u32string lab = (tabRel && in > 0 ? U("+") : U("")) + itou(in) + U("\"");
                    if (x + (int)lab.size() <= s.w) s.text(x, y1, lab, C.text);
                }
            }
        }
        int lineY = v51 ? y2 : y1;
        for (const TabStop& t : tabEd) {
            int x = t.pos - tabScroll;
            if (x < 0 || x >= s.w) continue;
            bool lead = std::find(tabLeaders.begin(), tabLeaders.end(), (int)t.pos) != tabLeaders.end();
            s.put(x, lineY, kindLetter(t.kind), lead ? C.block : C.bold);
        }
        int hy = s.h - 2;
        if (v51) {
            drawHot(s, 0, hy, "Delete ~EOL~ (clear tabs); Enter ~Number~ (set tab); ~Del~ (clear tab);", C.text);
            drawHot(s, 0, hy + 1, "~T~ype; ~L~eft; ~C~enter; ~R~ight; ~D~ecimal; ~.~=Dot Leader; Press Exit when done.", C.text);
        } else {
            s.text(0, hy, "Delete EOL (clear tabs); Enter number (set tab); Del (clear tab);", C.text);
            int x = 0;
            const char* parts[] = {"L", "eft; ", "C", "enter; ", "R", "ight; ", "D", "ecimal; ", ".", "= Dot leader; Press EXIT when done."};
            for (int i = 0; i < 10; ++i) x += s.text(x, hy + 1, parts[i], i % 2 == 0 ? C.bold : C.text);
        }
        if (pr.type != Prompt::NONE) {
            drawStatus(s, s.h - 1);
            return;
        }
        if (!msg.empty()) {
            s.fill(0, hy, s.w, 1, U' ', C.text);
            s.text(0, hy, msg, C.text);
        }
        if (!tabNum.empty()) {
            s.fill(0, hy + 1, s.w, 1, U' ', C.text);
            int x = s.text(0, hy + 1, v51 ? "Tab position: " : "Tab: ", C.text);
            s.text(x, hy + 1, tabNum, C.text);
            s.curX = x + (int)tabNum.size();
            s.curY = hy + 1;
        } else {
            s.curX = tabCur - tabScroll;
            s.curY = lineY;
        }
        s.curOn = true;
        s.curBlock = false;
    }

    // ------------------------------------------------------------ newspaper columns
    void columnsOn(int n) {
        Editor& e = A.ed();
        if (e.inTable()) { say(v51 ? "ERROR: Not allowed in a table" : "ERROR: Not allowed here"); return; }
        e.setColumns(n, true);
    }
    void mathColumns42() {
        menu("1 Math On; 2 Math Def; 3 Column Def; 4 Column On/Off; 5 Calculate; 6 Column Display: ", [this](char32_t c) {
            Editor& e = A.ed();
            switch (c) {
                case U'1': case U'2': case U'5': say("Math is not available"); break;
                case U'3': colDef42(); break;
                case U'4':
                    if (e.doc->paras[e.cur.p].ncols >= 2) e.setColumns(0, true);
                    else columnsOn(colDefN);
                    break;
                case U'6':
                    askYN(U("Display columns side by side? (Y/N)"), true, [this](bool y) {
                        if (!y) say("Columns are always displayed side by side");
                    });
                    break;
                default: break;
            }
        });
    }
    void colDef42() {
        askYN(U("Do you wish to have evenly spaced columns? (Y/N)"), true, [this](bool) {
            ask("If yes, number of spaces between columns: ", U("3"), [this](const std::u32string&) {
                menu("Type of columns: 1 Newspaper; 2 Parallel with Block Protect: ", [this](char32_t t) {
                    if (t == U'2') { say("Parallel columns are not available"); return; }
                    if (t != U'1') return;
                    ask("Number of text columns (2-24): ", itou(colDefN), [this](const std::u32string& v) {
                        int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                        if (n < 2 || n > 24) { say("ERROR: Invalid entry"); return; }
                        colDefN = std::min(n, 9);
                        msg = U("Column Def: ") + itou(colDefN) + U(" newspaper columns (Alt-F7, 4 turns them on)");
                    });
                });
            });
        });
    }
    void columnsMenu51() {
        menu51("Columns: 1 ~O~n; 2 O~f~f; 3 ~D~efine: 0", [this](char32_t c) {
            if (c == U'1') columnsOn(colDefN);
            else if (c == U'2') A.ed().setColumns(0, true);
            else if (c == U'3') openForm(FM_COLDEF);
        });
    }
    // Alt-F7 (5.1): in a table it goes straight to the table editor
    void columnsTables51() {
        if (A.ed().inTable()) { tblEditStart(); return; }
        menu51("1 ~C~olumns; 2 ~T~ables; 3 ~M~ath: 0", [this](char32_t c) {
            if (c == U'1') columnsMenu51();
            else if (c == U'2')
                menu51("Table: 1 ~C~reate; 2 ~E~dit: 0", [this](char32_t d) {
                    if (d == U'1') tblCreate();
                    else if (d == U'2') tblEditStart();
                });
            else if (c == U'3') na("Math");
        });
    }

    // ------------------------------------------------------------ tables (5.1)
    void tblCreate() {
        if (A.ed().inTable()) { tblEditStart(); return; }
        ask("Number of Columns: ", U("3"), [this](const std::u32string& v) {
            int c = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
            if (c < 1 || c > 32) { say("ERROR: Invalid entry"); return; }
            ask("Number of Rows: ", U("1"), [this, c](const std::u32string& w) {
                int r = (int)strtol(toUtf8(w).c_str(), nullptr, 10);
                if (r < 1 || r > 200) { say("ERROR: Invalid entry"); return; }
                A.ed().insertTable(r, std::min(c, 30));
                tblEditStart();
            });
        });
    }
    void tblEditStart() {
        Editor& e = A.ed();
        if (!e.inTable()) { say("ERROR: Not in a table"); return; }
        int p0, p1, w;
        tblCell(e, p0, p1, w);
        e.endSel();
        e.moveTo(Pos{p0, 0}, false);
        msg.clear();
        mode = M_TBL;
    }
    struct CellRef {
        int p, row, col;
    };
    void tblCells(Editor& e, std::vector<CellRef>& out) {
        out.clear();
        int t0, t1;
        if (!e.doc->tableRange(e.cur.p, t0, t1)) return;
        int r = 0;
        for (int p = t0; p <= t1; ++p) {
            const Para& P = e.doc->paras[p];
            bool rowStart = p > t0 && P.row != e.doc->paras[p - 1].row;
            if (rowStart) ++r;
            if (p == t0 || rowStart || P.col != e.doc->paras[p - 1].col) out.push_back({p, r, P.col});
        }
    }
    void tblMove(int dRow, int dCell) {
        Editor& e = A.ed();
        std::vector<CellRef> cs;
        tblCells(e, cs);
        if (cs.empty()) return;
        int at = 0;
        for (int i = 0; i < (int)cs.size(); ++i)
            if (cs[i].p <= e.cur.p) at = i;
        int to = at;
        if (dCell) to = std::clamp(at + dCell, 0, (int)cs.size() - 1);
        else {
            int want = cs[at].row + dRow, best = -1;
            for (int i = 0; i < (int)cs.size(); ++i)
                if (cs[i].row == want && cs[i].col <= cs[at].col) best = i;
            if (best >= 0) to = best;
        }
        e.moveTo(Pos{cs[to].p, 0}, false);
    }
    // n rows/columns, one at a time; leaves the table editor if the table goes away
    void tblRepeat(const char* label, std::function<void()> op) {
        ask(label, U("1"), [this, op](const std::u32string& v) {
            int n = std::clamp((int)strtol(toUtf8(v).c_str(), nullptr, 10), 0, 200);
            for (int i = 0; i < n && A.ed().inTable(); ++i) op();
            if (!A.ed().inTable()) mode = M_EDIT;
        });
    }
    void tblKey(const Key& k) {
        Editor& e = A.ed();
        if (!e.inTable()) { mode = M_EDIT; return; }
        if ((k.vk == FK(7) || k.vk == FK(1)) && !k.ctrl && !k.alt && !k.shift) { mode = M_EDIT; return; }
        if (k.ctrl && (k.vk == VK_LEFT || k.vk == VK_RIGHT)) {
            const TableDef* d = e.doc->tableOf(e.doc->paras[e.cur.p]);
            if (!d) return;
            std::vector<int16_t> w = d->widths;
            int c = e.doc->paras[e.cur.p].col;
            if (c >= (int)w.size()) return;
            int nw = w[c] + (k.vk == VK_RIGHT ? 1 : -1);
            if (nw < 2 || nw > 200) return;
            w[c] = (int16_t)nw;
            e.tableSetWidths(w);
            return;
        }
        if (k.ctrl && k.vk == FK(4)) { na("Move/Copy in a table"); return; }
        switch (k.vk) {
            case VK_LEFT: tblMove(0, -1); break;
            case VK_RIGHT: tblMove(0, 1); break;
            case VK_UP: tblMove(-1, 0); break;
            case VK_DOWN: tblMove(1, 0); break;
            case VK_TAB: tblMove(0, k.shift ? -1 : 1); break;
            case VK_INSERT:
                menu51("Insert: 1 ~R~ows; 2 ~C~olumns: 0", [this](char32_t c) {
                    if (c == U'1') tblRepeat("Number of Rows: ", [this]() { A.ed().tableInsertRow(false); });
                    else if (c == U'2') tblRepeat("Number of Columns: ", [this]() { A.ed().tableInsertCol(false); });
                });
                break;
            case VK_DELETE:
                menu51("Delete: 1 ~R~ows; 2 ~C~olumns; 3 C~o~ntents (text only): 0", [this](char32_t c) {
                    if (c == U'1') tblRepeat("Number of Rows: ", [this]() { A.ed().tableDeleteRow(); });
                    else if (c == U'2') tblRepeat("Number of Columns: ", [this]() { A.ed().tableDeleteCol(); });
                    else if (c == U'3') tblClearCell();
                });
                break;
            default: break;
        }
    }
    void tblClearCell() {
        Editor& e = A.ed();
        int p0, p1, w;
        tblCell(e, p0, p1, w);
        if (p0 < 0) return;
        Pos a{p0, 0}, b{p1, (int)e.doc->paras[p1].t.size()};
        if (a == b) return;
        e.anchor = a;
        e.cur = b;
        e.selOn = true;
        e.selSticky = false;
        e.deleteSel();
        e.endSel();
        e.moveTo(Pos{p0, 0}, false);
    }
    void tblChar(char32_t c) {
        char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
        static const char32_t hot[] = U"SFLHMOJP";
        for (int i = 0; i < 8; ++i)
            if (u == hot[i]) u = (char32_t)(U'1' + i);
        switch (u) {
            case U'1': na("Table Size"); break;
            case U'2': na("Table Format"); break;
            case U'3':
                menu51("1 ~L~eft; 2 ~R~ight; 3 ~T~op; 4 ~B~ottom; 5 ~I~nside; 6 ~O~utside; 7 ~A~ll; 8 ~S~hading: 0", [this](char32_t c) {
                    if (c == U'8') { na("Shading"); return; }
                    if (c < U'1' || c > U'7') return;
                    menu51("1 ~N~one; 2 ~S~ingle; 3 ~D~ouble; 4 Das~h~ed; 5 D~o~tted; 6 ~T~hick; 7 ~E~xtra Thick: 0", [this, c](char32_t d) {
                        if (d >= U'1' && d <= U'3') {
                            A.ed().tableSetBorder((int)(d - U'1'));
                            if (c != U'7') say("Lines apply to the whole table in RetroWrite");
                        } else if (d >= U'4' && d <= U'7') na("This line style");
                    });
                });
                break;
            case U'4': na("Table Header"); break;
            case U'5': na("Table Math"); break;
            case U'6': na("Table Options"); break;
            case U'7': na("Join cells"); break;
            case U'8': na("Split cells"); break;
            default: break;
        }
    }
    void drawTbl(Screen& s) {
        const Scheme& C = sch();
        Editor& e = A.ed();
        if (!e.inTable()) mode = M_EDIT;
        int textRows = s.h - 3;
        drawText(s, 0, textRows);
        s.curOn = false;
        int y = s.h - 3;
        s.fill(0, y, s.w, 3, U' ', C.text);
        s.text(0, y, msg.empty() ? U("Table Edit: Press Exit when done") : msg, C.text, s.w - 40);
        const VLine& v = e.lay.lines[e.lay.lineOf(e.cur)];
        int pos = e.doc->set.marginL + e.lay.colOf(*e.doc, e.cur);
        std::u32string right = U("Cell ") + cellName(e) + U("  Doc ") + itou(e.doc->number) + U(" Pg ") + itou(v.page) +
                               U(" Ln ") + (unitS == 'u' ? itou(v.lineInPage) : fmtMeas(topIn + (v.lineInPage - 1) / 6.0, unitS, false)) +
                               U(" Pos ") + (unitS == 'u' ? itou(pos) : fmtMeas(pos / 10.0, unitS, true));
        s.text(std::max(0, s.w - (int)right.size() - 1), y, right, C.text);
        s.text(0, y + 1, "Ctrl-Arrows Column Widths; Ins Insert; Del Delete; Move Copy;", C.text);
        if (pr.type != Prompt::NONE) {
            drawStatus51(s, s.h - 1);
            return;
        }
        int x = drawHot(s, 0, y + 2, U("1 ~S~ize; 2 ~F~ormat; 3 ~L~ines; 4 ~H~eader; 5 ~M~ath; 6 ~O~ptions; 7 ~J~oin; 8 S~p~lit: "), C.text);
        s.put(x, y + 2, U'0', C.text);
        s.curX = x;
        s.curY = y + 2;
        s.curOn = true;
        s.curBlock = false;
    }

    // ================================================================ WordPerfect 5.1
    // persisted options (A.opt "wp51.*")
    int c51 = 0;               // colour scheme
    bool barAlways = false;    // Menu Bar Remains Visible
    bool barSep = false;       // Menu Bar Separator Line
    bool fnStatus = true;      // Filename on the Status Line
    bool altKbd = false;       // ALTRNAT keyboard: F1 Help, Esc Cancel, F3 Repeat
    int letterAttr = 0;        // menu letter display: 0 bold, 1 underline, 2 normal
    int revealSize = 10;       // Reveal Codes window size (lines)
    int repeatN = 8;           // Esc repeat value
    char unitE = '"', unitS = '"';  // units for entry / status line
    char32_t hrtChar = U' ';   // Hard Return Display Character
    std::u32string datePat = U("3 1, 4");
    // session settings
    double topIn = 1.0, bindIn = 0;
    int copies = 1, gQual = 3, tQual = 4;
    bool copiesByPrinter = false, hyph = false, widow = false, centerPage = false;
    int hzL = 10, hzR = 4;
    bool sortDesc = false, sortNum = false;
    // pull-down menus
    bool barOn = false;
    int mBar = 0, mOpen = -1, mSel = 0, mSub = -1, mSubSel = 0;
    // full-screen menus
    enum Form {
        FM_FORMAT, FM_LINE, FM_PAGE, FM_DOC, FM_OTHER, FM_PRINT, FM_CTLPRN, FM_SETUP, FM_MOUSE, FM_DISPLAY,
        FM_COLORS, FM_MENUOPT, FM_VIEWOPT, FM_EDITSCR, FM_ENV, FM_UNITS, FM_INIT, FM_KBD, FM_LOC, FM_RW,
        FM_SUMMARY, FM_DATEFMT, FM_LOOK, FM_COLDEF,
        // 1.7
        FM_PAGE42, FM_PGPOS, FM_HF42, FM_PGNUM, FM_SUPPRESS, FM_GENERATE, FM_MARK42, FM_STYLES, FM_STYLEEDIT,
        FM_PARADEF, FM_BACKUP, FM_DOCMGMT, FM_SETUP42
    };
    std::vector<int> forms;
    struct Hit {
        int y;
        char32_t key, hot;
        int vx;
    };
    std::vector<Hit> hits;
    int fieldY = -1, fieldX = 0;
    int kbdSel = 0;
    // list files
    bool longList = false, nameSearch = false;
    std::u32string nameBuf;

    void load51() {
        c51 = A.opt(v60 ? "wp60.colors" : "wp51.colors", v60 ? 1 : 0);
        if (v60) {
            buttons60 = A.opt("wp60.buttonBar", 1) != 0;
            ribbon60 = A.opt("wp60.ribbon", 0) != 0;
            pull60 = A.opt("wp60.menuBar", 1) != 0;
        }
        barAlways = A.opt("wp51.menuBar", 0) != 0;
        barSep = A.opt("wp51.menuSep", 0) != 0;
        fnStatus = A.opt("wp51.fnStatus", 1) != 0;
        altKbd = A.opt("wp51.altKbd", 0) != 0;
        letterAttr = std::clamp(A.opt("wp51.letters", 0), 0, 2);
        revealSize = std::clamp(A.opt("wp51.reveal", 10), 1, 40);
        repeatN = std::clamp(A.opt("wp51.repeat", 8), 1, 9999);
        unitE = (char)A.opt("wp51.unitsEntry", '"');
        unitS = (char)A.opt("wp51.unitsStatus", '"');
        hrtChar = (char32_t)A.opt("wp51.hrt", ' ');
        int n = A.opt("wp51.dateLen", 0);
        if (n > 0 && n < 40) {
            std::u32string p;
            for (int i = 0; i < n; ++i) p += (char32_t)A.opt(("wp51.date" + std::to_string(i)).c_str(), ' ');
            datePat = p;
        }
    }
    void saveDatePat() {
        A.setOpt("wp51.dateLen", (int)datePat.size());
        for (size_t i = 0; i < datePat.size(); ++i) A.setOpt(("wp51.date" + std::to_string(i)).c_str(), (int)datePat[i]);
    }

    int barRows() const {
        if (v60) return (pull60 ? 1 : 0) + (buttons60 ? 1 : 0) + (ribbon60 ? 1 : 0);
        return barAlways ? (barSep ? 2 : 1) : 0;
    }
    // 6.0: View > Button Bar, Ribbon, Pull-Down Menus
    bool buttons60 = true, ribbon60 = false, pull60 = true;
    int zoom60 = 100;
    struct Button60 { const char* label; int cmd; };
    static const std::vector<Button60>& buttonList60() {
        static const std::vector<Button60> b = {
            {"FileMgr", C_FILEMGR}, {"Save As", C_SAVEAS}, {"Print", C_PRINT}, {"Search", C_S_FWD},
            {"Replace", C_S_REPL}, {"Speller", C_SPELL}, {"Thesaur", C_THES}, {"Grammatik", C_GRAMMAR},
            {"Font", C_F_BASE}, {"Styles", C_STYLES}, {"Tables", C_TBL_CREATE}, {"Reveal", C_REVEAL},
        };
        return b;
    }
    int buttonY60() const { return pull60 ? 1 : 0; }
    int ribbonY60() const { return buttonY60() + (buttons60 ? 1 : 0); }
    void drawButtons60(Screen& s) {
        const Scheme& C = sch();
        int y = buttonY60();
        s.fill(0, y, s.w, 1, U' ', C.text);
        int x = 1;
        for (const Button60& b : buttonList60()) {
            int w = (int)strlen(b.label);
            if (x + w + 2 > s.w) break;
            s.put(x, y, 0x25BA, C.bold);  // the button's arrow
            s.text(x + 1, y, b.label, C.menu);
            x += w + 3;
        }
    }
    int buttonAt60(int x) const {
        int bx = 1;
        for (int i = 0; i < (int)buttonList60().size(); ++i) {
            int w = (int)strlen(buttonList60()[i].label);
            if (x >= bx && x < bx + w + 1) return buttonList60()[i].cmd;
            bx += w + 3;
        }
        return 0;
    }
    std::u32string justName60() {
        Editor& e = E();
        switch (e.doc->paras[e.cur.p].align) {
            case AL_CENTER: return U("Center");
            case AL_RIGHT: return U("Right");
            case AL_JUSTIFY: return U("Full");
            default: return U("Left");
        }
    }
    void drawRibbon60(Screen& s) {
        const Scheme& C = sch();
        int y = ribbonY60();
        s.fill(0, y, s.w, 1, U' ', C.menu);
        int cols = std::max(1, (int)E().doc->paras[E().cur.p].ncols);
        std::u32string f[] = {itou(zoom60) + U("%"), U("Normal"), U("Col ") + itou(cols), justName60(), U("Courier 10cpi"), U("12pt")};
        int w[] = {6, 12, 7, 9, 20, 6};
        int x = 1;
        for (int i = 0; i < 6; ++i) {
            if (x + w[i] + 2 > s.w) break;
            s.fill(x, y, w[i], 1, U' ', C.text);
            s.text(x, y, f[i], C.text, w[i] - 1);
            s.put(x + w[i] - 1, y, 0x2193, C.text);  // the list arrow
            x += w[i] + 2;
        }
    }
    // the font on the status line
    std::u32string font60() {
        uint8_t a = E().attrAtCursor();
        std::u32string f = U("Courier 10cpi");
        if (a & A_BOLD) f += U(" Bold");
        if (a & A_ITALIC) f += U(" Italic");
        return f;
    }
    void quickSave60() {
        Editor& e = E();
        if (e.doc->path.empty()) { saveAs(nullptr); return; }
        std::wstring err;
        if (!A.save(e, e.doc->path, err)) sayErr(err);
        else say(U("Document saved: ") + upper(e.doc->path));
    }
    void about60() {
        menu51("WordPerfect 6.0 for DOS (look) - after WordPerfect Corporation, 1993.  RetroWrite: 1 ~O~K: 0",
               [](char32_t) {});
    }
    bool blockOn() { return E().selOn && E().selSticky; }
    void na(const char* what) { msg = U(what) + U(" is not available in RetroWrite"); }
    void na() { say("Not available in RetroWrite"); }

    uint8_t hotAttr(uint8_t base) const {
        const Scheme& C = sch();
        if (letterAttr == 1) return C.under;
        if (letterAttr == 2) return base;
        return C.bold;
    }
    // "1 ~S~ize" style text: chars between tildes in the menu letter attribute
    int drawHot(Screen& s, int x, int y, const std::u32string& t, uint8_t a, int maxw = -1) {
        const Scheme& C = sch();
        int n = 0;
        bool h = false;
        for (char32_t ch : t) {
            if (ch == U'~') { h = !h; continue; }
            if (maxw >= 0 && n >= maxw) break;
            uint8_t at = h ? hotAttr(a) : a;
            s.put(x + n, y, ch, at, (h && letterAttr == 1 && C.realUnderline) ? FX_UNDER : 0);
            ++n;
        }
        return n;
    }
    int drawHot(Screen& s, int x, int y, const char* t, uint8_t a) { return drawHot(s, x, y, U(t), a); }
    // menu-bar style hot text
    int drawMenuText(Screen& s, int x, int y, const char* t, uint8_t a, uint8_t ha) {
        int n = 0;
        bool h = false;
        for (; *t; ++t) {
            if (*t == '~') { h = !h; continue; }
            s.put(x + n++, y, (char32_t)(unsigned char)*t, h ? ha : a);
        }
        return n;
    }

    // bottom-line menu whose ~letters~ also choose
    void menu51(const char* label, std::function<void(char32_t)> done) {
        menu(label, done);
        if (pr.label.size() > 2 && pr.label.compare(pr.label.size() - 2, 2, U(" 0")) == 0) pr.label.pop_back();
        char32_t last = 0;
        for (int i = 0; label[i]; ++i) {
            char ch = label[i];
            if (isalnum((unsigned char)ch) && label[i + 1] == ' ' && (i == 0 || label[i - 1] == ' '))
                last = (char32_t)toupper((unsigned char)ch);
            if (ch == '~' && label[i + 1]) {
                pr.hotKeys += (char32_t)toupper((unsigned char)label[i + 1]);
                pr.hotFor += last;
                i += 2;
                if (!label[i]) break;
            }
        }
    }
    void menuX(const char* l42, const char* l51, std::function<void(char32_t)> done) {
        if (v51) menu51(l51, done);
        else menu(l42, done);
    }
    const char* L5(const char* a, const char* b) const { return v51 ? b : a; }
    void naMenu(const char* label, const char* what) {
        std::string w = what;
        menu51(label, [this, w](char32_t) { na(w.c_str()); });
    }

    // ------------------------------------------------------------ drawing
    void draw51(Screen& s) {
        const Scheme& C = sch();
        if (!A.notice.empty()) {
            msg = A.notice;
            A.notice.clear();
        }
        s.clear(C.text);
        s.curOn = false;
        lastH = s.h;
        lastW = s.w;
        switch (mode) {
            case M_HELP: drawHelp51(s); return;
            case M_LIST: drawList51(s); return;
            case M_LOOK: drawLook(s); return;
            case M_GSTATS: drawGStats(s); return;
            case M_FORM: drawForm(s); return;
            case M_NOTE: drawNote(s); return;
            case M_TABS: drawTabs(s); return;
            case M_TBL: drawTbl(s); return;
            default: break;
        }
        int y0 = mode == M_EDIT ? barRows() : 0;
        int textRows = s.h - 1 - y0;
        if (reveal && mode == M_EDIT) textRows = std::max(2, s.h - 2 - y0 - revealSize);
        if (mode == M_SPELL) textRows = (s.h - 2) / 2;
        if (mode == M_THES) textRows = std::max(4, s.h / 3);
        if (mode == M_GRAM) textRows = std::max(4, s.h / 2);
        drawText(s, y0, textRows);
        if (mode == M_THES) { drawThes(s, textRows); return; }
        if (mode == M_GRAM) { drawGram(s, textRows); return; }
        if (mode == M_SPELL) { drawSpell(s, textRows); return; }
        drawStatus(s, y0 + textRows);
        if (reveal) drawReveal(s, y0 + textRows + 1);
        if (v60 && mode == M_EDIT) {
            if (buttons60) drawButtons60(s);
            if (ribbon60) drawRibbon60(s);
        }
        if ((v60 ? pull60 && mode == M_EDIT : y0) || barOn) drawBar(s);
        if (barOn) {
            s.curOn = false;
            if (mOpen >= 0) {
                int x, y, w, h;
                const PMenu& M = bar51()[mOpen];
                pullRect(M, barX(mOpen) - 1, 1, x, y, w, h);
                drawPull(s, M, x, y, w, h, mSel);
                if (mSub >= 0) {
                    int sx, sy, sw, sh;
                    subRect(sx, sy, sw, sh);
                    drawPull(s, subs51()[mSub], sx, sy, sw, sh, mSubSel);
                }
            }
        }
    }

    void drawStatus51(Screen& s, int y) {
        const Scheme& C = sch();
        Editor& e = E();
        s.fill(0, y, s.w, 1, U' ', C.text);
        if (pr.type != Prompt::NONE) {
            int x = drawHot(s, 0, y, pr.label, C.text);
            if (!pr.hint.empty() && (pr.type != Prompt::TEXT || x + (int)pr.input.size() + (int)pr.hint.size() < s.w - 2))
                s.text(s.w - (int)pr.hint.size() - 1, y, pr.hint, C.text);
            if (pr.type == Prompt::TEXT || pr.type == Prompt::REPEAT) {
                s.text(x, y, pr.input, C.text, s.w - x);
                s.curX = x + pr.icur;
            } else if (pr.type == Prompt::YESNO) {
                if (pr.yn51) s.text(x, y, pr.yesDefault ? "Yes (No)" : "No (Yes)", C.text);
                else s.put(x, y, pr.yesDefault ? U'Y' : U'N', C.text);
                s.curX = x;
            } else {
                s.put(x, y, U'0', C.text);
                s.curX = x;
            }
            s.curY = y;
            s.curOn = true;
            s.curBlock = false;
            return;
        }
        std::u32string left;
        if (!msg.empty()) left = msg;
        else if (e.selOn && e.selSticky) left = U("Block on");
        else if (e.overwrite) left = U("Typeover");
        else if (movePending) left = U("Move cursor; press Enter to retrieve.");
        else if (mode == M_NOTE) left = noteTitle51() + U(": Press Exit when done");
        else if (!indicators().empty()) left = indicators();
        else if (v60) left = font60();
        else if (!e.doc->path.empty() && fnStatus) {
            left = upper(e.doc->path);
            if (e.doc->fmt == FMT_TXT || e.doc->follow) left += U("  ") + A.encLabel(e);
        }
        e.ensureLayout();
        const VLine& v = e.lay.lines[e.lay.lineOf(e.cur)];
        int pos = e.doc->set.marginL + e.lay.colOf(*e.doc, e.cur);
        std::u32string ln, ps;
        if (unitS == 'u') {
            ln = itou(v.lineInPage);
            ps = itou(pos);
        } else {
            ln = fmtMeas(topIn + (v.lineInPage - 1) / 6.0, unitS, false);
            ps = fmtMeas(pos / 10.0, unitS, true);
        }
        std::u32string right = U("Doc ") + itou(e.doc->number) + U(" Pg ") + itou(v.page) + U(" Ln ") + ln + U(" ");
        std::u32string cell = cellName(e);
        int cn = colNumber(e);
        if (cn) right = U("Col ") + itou(cn) + U(" ") + right;
        if (!cell.empty()) right = U("Cell ") + cell + U(" ") + right;
        std::u32string posw = U(A.capsLock() ? "POS" : "Pos");
        int total = (int)(right.size() + posw.size() + 1 + ps.size());
        int rx = std::max(0, s.w - total - 1);
        s.text(0, y, left, C.text, std::max(0, rx - 1));
        int x = rx + s.text(rx, y, right, C.text);
        uint8_t ta = e.typingAttr;
        s.text(x, y, posw, ta ? attrFor(ta) : C.text);
        if (fxFor(ta))
            for (size_t i = 0; i < posw.size(); ++i) s.c[(size_t)y * s.w + x + i].fx = FX_UNDER;
        s.text(x + (int)posw.size() + 1, y, ps, C.text);
    }

    // ------------------------------------------------------------ menu bar
    int barX(int i) const {
        int x = 1;
        for (int j = 0; j < i; ++j) x += plainLen(bar51()[j].title) + 2;
        return x;
    }
    int barAt(int x) const {
        for (int i = 0; i < (int)bar51().size(); ++i) {
            int bx = barX(i);
            if (x >= bx - 1 && x <= bx + plainLen(bar51()[i].title)) return i;
        }
        return -1;
    }
    void drawBar(Screen& s) {
        const Scheme& C = sch();
        const auto& m = bar51();
        s.fill(0, 0, s.w, 1, U' ', C.menu);
        for (int i = 0; i < (int)m.size(); ++i) {
            int x = barX(i);
            bool sel = barOn && (mOpen == i || (mOpen < 0 && mBar == i));
            int len = plainLen(m[i].title);
            uint8_t a = sel ? C.menuSel : C.menu;
            if (sel) s.fill(x - 1, 0, len + 2, 1, U' ', a);
            drawMenuText(s, x, 0, m[i].title, a, barOn ? (sel ? C.menuSelHot : C.menuHot) : a);
        }
        const char* h = "(Press F3 for Help)";
        int hx = s.w - (int)strlen(h) - 1;
        if (!v60 && hx > barX((int)m.size() - 1) + 10) s.text(hx, 0, h, C.menu);
        if (barSep && barAlways) s.fill(0, 1, s.w, 1, 0x2500, C.text);
    }
    void pullRect(const PMenu& M, int x0, int y0, int& x, int& y, int& w, int& h) const {
        int tw = 0;
        bool anySub = false;
        for (const PItem& it : M.items) {
            if (!it.text) continue;
            tw = std::max(tw, plainLen(it.text));
            anySub = anySub || it.sub >= 0;
        }
        w = tw + 4 + (anySub ? 3 : 0);
        h = (int)M.items.size() + 2;
        x = std::max(0, std::min(x0, lastW - w));
        y = std::max(0, std::min(y0, lastH - h));
    }
    void subRect(int& x, int& y, int& w, int& h) const {
        int mx, my, mw, mh;
        pullRect(bar51()[mOpen], barX(mOpen) - 1, 1, mx, my, mw, mh);
        pullRect(subs51()[mSub], mx + mw - 1, my + mSel, x, y, w, h);
    }
    bool itemAvail(const PItem& it) {
        if (!it.text) return false;
        if (it.blockOnly && !blockOn()) return false;
        return it.cmd != C_NA || it.sub >= 0;
    }
    void drawPull(Screen& s, const PMenu& M, int x, int y, int w, int h, int sel) {
        const Scheme& C = sch();
        s.fill(x, y, w, h, U' ', C.menu);
        s.box(x, y, w, h, C.menu, false);
        for (int i = 0; i < (int)M.items.size(); ++i) {
            const PItem& it = M.items[i];
            int yy = y + 1 + i;
            if (!it.text) {
                s.put(x, yy, 0x251C, C.menu);
                for (int k = x + 1; k < x + w - 1; ++k) s.put(k, yy, 0x2500, C.menu);
                s.put(x + w - 1, yy, 0x2524, C.menu);
                continue;
            }
            bool isSel = i == sel;
            bool ok = itemAvail(it);
            uint8_t a = isSel ? C.menuSel : C.menu;
            s.fill(x + 1, yy, w - 2, 1, U' ', a);
            if (ok) drawMenuText(s, x + 2, yy, it.text, a, isSel ? C.menuSelHot : C.menuHot);
            else {
                uint8_t d = isSel ? a : C.menuDim;
                s.put(x + 1, yy, U'[', d);
                int n = drawMenuText(s, x + 2, yy, it.text, d, d);
                s.put(x + 2 + n, yy, U']', d);
            }
            if (it.sub >= 0) s.put(x + w - 3, yy, 0x25BA, ok ? a : (isSel ? a : C.menuDim));
        }
    }
    void openBar() {
        barOn = true;
        mOpen = -1;
        mBar = 0;
        mSub = -1;
        homeCount = 0;
    }
    void closeBar() {
        barOn = false;
        mOpen = -1;
        mSub = -1;
    }
    static int firstItem(const PMenu& M) {
        for (int i = 0; i < (int)M.items.size(); ++i)
            if (M.items[i].text) return i;
        return 0;
    }
    void openMenu(int i) {
        mBar = i;
        mOpen = i;
        mSel = firstItem(bar51()[i]);
        mSub = -1;
    }
    void stepItem(const PMenu& M, int& sel, int d) {
        int n = (int)M.items.size();
        for (int k = 0; k < n; ++k) {
            sel = (sel + d + n) % n;
            if (M.items[sel].text) return;
        }
    }
    void activate(bool inSub, int i) {
        const PItem it = inSub ? subs51()[mSub].items[i] : bar51()[mOpen].items[i];
        if (!it.text) return;
        if (!inSub && it.sub >= 0) {
            if (it.blockOnly && !blockOn()) return;
            mSel = i;
            mSub = it.sub;
            mSubSel = firstItem(subs51()[mSub]);
            return;
        }
        if (!itemAvail(it)) {
            if (it.cmd == C_NA && it.sub < 0) {
                closeBar();
                std::string t;
                for (const char* p = it.text; *p; ++p) if (*p != '~') t += *p;
                na(t.c_str());
            }
            return;
        }
        closeBar();
        cmd51(it.cmd);
    }
    void menuKey51(const Key& k) {
        const auto& bar = bar51();
        int n = (int)bar.size();
        if (k.vk == VK_ESCAPE) {
            if (mSub >= 0) mSub = -1;
            else if (mOpen >= 0) { mBar = mOpen; mOpen = -1; }
            else closeBar();
            return;
        }
        if (k.vk == FK(1) || k.vk == FK(7) || (k.alt && k.vk == 0xBB)) { closeBar(); return; }
        if (k.vk == FK(3) && !k.alt && !k.ctrl && !k.shift) {
            closeBar();
            mode = M_HELP;
            helpPage = 0;
            return;
        }
        if (mOpen < 0) {
            switch (k.vk) {
                case VK_LEFT: mBar = (mBar + n - 1) % n; break;
                case VK_RIGHT: mBar = (mBar + 1) % n; break;
                case VK_HOME: mBar = 0; break;
                case VK_END: mBar = n - 1; break;
                case VK_DOWN: case VK_RETURN: case VK_UP: openMenu(mBar); break;
                default: break;
            }
            return;
        }
        bool inSub = mSub >= 0;
        const PMenu& M = inSub ? subs51()[mSub] : bar[mOpen];
        int& sel = inSub ? mSubSel : mSel;
        switch (k.vk) {
            case VK_UP: stepItem(M, sel, -1); break;
            case VK_DOWN: stepItem(M, sel, 1); break;
            case VK_HOME: sel = firstItem(M); break;
            case VK_END: sel = (int)M.items.size() - 1; break;
            case VK_LEFT:
                if (inSub) mSub = -1;
                else openMenu((mOpen + n - 1) % n);
                break;
            case VK_RIGHT:
                if (!inSub && M.items[sel].sub >= 0 && itemAvail(M.items[sel])) activate(false, sel);
                else openMenu((mOpen + 1) % n);
                break;
            case VK_RETURN: activate(inSub, sel); break;
            default: break;
        }
    }
    void menuChar51(char32_t c) {
        char u = (char)toupper((int)c);
        const auto& bar = bar51();
        if (mOpen < 0) {
            for (int i = 0; i < (int)bar.size(); ++i)
                if (hotOf51(bar[i].title) == u) { openMenu(i); return; }
            return;
        }
        bool inSub = mSub >= 0;
        const PMenu& M = inSub ? subs51()[mSub] : bar[mOpen];
        for (int i = 0; i < (int)M.items.size(); ++i)
            if (M.items[i].text && hotOf51(M.items[i].text) == u) {
                if (inSub) mSubSel = i;
                else mSel = i;
                activate(inSub, i);
                return;
            }
    }

    // ------------------------------------------------------------ keys
    bool key51(Key& k) {
        if (altKbd && !k.ctrl && !k.alt && !k.shift) {
            if (k.vk == FK(1)) k.vk = FK(3);
            else if (k.vk == VK_ESCAPE) k.vk = FK(1);
            else if (k.vk == FK(3)) k.vk = VK_ESCAPE;
        }
        if (barOn) {
            msg.clear();
            menuKey51(k);
            return true;
        }
        if (k.alt && !k.ctrl && k.vk == 0xBB && pr.type == Prompt::NONE && mode == M_EDIT) {
            msg.clear();
            openBar();
            return true;
        }
        if (v60 && pr.type == Prompt::NONE && mode == M_EDIT && !familyMove && key60(k)) {
            eatChar = true;
            return true;
        }
        if (mode == M_FORM && pr.type == Prompt::NONE) {
            msg.clear();
            formKey(k);
            return true;
        }
        if (mode == M_LIST && nameSearch && pr.type == Prompt::NONE) {
            if (k.vk == VK_BACK) {
                if (!nameBuf.empty()) nameBuf.pop_back();
                nameJump();
                return true;
            }
            bool printable = !k.ctrl && !k.alt &&
                             (k.vk == VK_SPACE || (k.vk >= 0x30 && k.vk <= 0x5A) || (k.vk >= 0xBA && k.vk <= 0xDF));
            if (printable) return true;  // the character arrives in onChar
            nameSearch = false;
            if (k.vk == VK_RETURN || k.vk == VK_ESCAPE || k.vk == FK(1)) {
                eatChar = false;
                return true;
            }
        }
        return false;
    }

    // WordPerfect 6.0's own keys: Ctrl+B/I/U, the Windows-style Ctrl+X/C/V/Z, F10 Save As,
    // Ctrl+F12 Save, Shift+F10 Open, F5 File Manager, Alt+letter opens that menu
    bool key60(const Key& k) {
        Editor& e = E();
        msg.clear();
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case 'B': cmd51(C_F_BOLD); return true;
                case 'I': cmd51(C_F_ITALIC); return true;
                case 'U': cmd51(C_F_UNDER); return true;
                case 'Z': e.undo(); return true;
                case 'X': if (e.hasSel()) { A.cut(e); } return true;
                case 'C': if (e.hasSel()) { A.copy(e); e.endSel(); } return true;
                case 'V': A.paste(e); return true;
                case 'N': cmd51(C_NEW); return true;
                case 'O': cmd51(C_OPEN); return true;
                case 'S': quickSave60(); return true;
                case 'P': cmd51(C_PRINT); return true;
                case 'F': cmd51(C_S_FWD); return true;
                case 'R': cmd51(C_S_REPL); return true;
                case 'G': cmd51(C_GOTO); return true;
                case 'A': selectAll60(); return true;
                default: break;
            }
            if (k.vk == FK(12) && !k.shift) { quickSave60(); return true; }
            return false;
        }
        if (k.alt && !k.ctrl && !k.shift && k.vk >= 'A' && k.vk <= 'Z' && pull60) {
            const auto& m = bar51();
            for (int i = 0; i < (int)m.size(); ++i)
                if (hotOf51(m[i].title) == (char)k.vk) {
                    openBar();
                    openMenu(i);
                    return true;
                }
            return false;
        }
        if (!k.ctrl && !k.alt) {
            if (k.vk == FK(10) && !k.shift) { saveAs(nullptr); return true; }
            if (k.vk == FK(10) && k.shift) { cmd51(C_OPEN); return true; }
            if (k.vk == FK(5) && !k.shift) { cmd51(C_FILEMGR); return true; }
            if (k.vk == FK(12) && !k.shift) { e.selOn && e.selSticky ? e.endSel() : e.startSel(true); return true; }
        }
        return false;
    }
    void selectAll60() {
        Editor& e = E();
        e.docHome(false);
        e.startSel(true);
        e.docEnd(true);
    }

    // F-keys that differ from 4.2; false = use the 4.2 behaviour
    bool fkey51(int n, int mod) {
        Editor& e = E();
        bool block = e.selOn && e.selSticky;
        switch (n * 10 + mod) {
            case 10:
                if (block || movePending) return false;
                menu51("Undelete: 1 ~R~estore; 2 ~P~revious Deletion: 0", [this](char32_t c) {
                    if (c == U'1' || c == U'2') E().undo();
                });
                return true;
            case 11: shell51(); return true;
            case 12: openForm(FM_SETUP); return true;
            case 31:
                menu51("0 ~R~ewrite; 1 ~W~indow; 2 ~L~ine Draw: 0", [this](char32_t c) {
                    if (c == U'1') na("Window");
                    else if (c == U'2') na("Line Draw");
                });
                return true;
            case 32:
                if (!block) return false;
                menu51("1 ~U~ppercase; 2 ~L~owercase: 0", [this](char32_t c) {
                    if (c == U'1' || c == U'2') convertCase(c == U'1');
                });
                return true;
            case 41: moveMenu51(); return true;
            case 51: textInOut51(); return true;
            case 52: dateMenu51(); return true;
            case 53: markText51(); return true;
            case 61: na("Tab Align"); return true;
            case 71: footnoteMenu(); return true;
            case 72: printMenu51(); return true;
            case 73: columnsTables51(); return true;
            case 81: fontMenu51(); return true;
            case 82: openForm(FM_FORMAT); return true;
            case 83:
                if (block) askYN(U("Protect block? (Y/N)"), false, [this](bool y) { if (y) na("Protect Block"); });
                else openStyles();
                return true;
            case 90: insCode(U("{END FIELD}"), 1); return true;
            case 91:
                if (block) { sortStart(); return true; }
                mergeSortMenu();
                return true;
            case 92: mergeCodes51(); return true;
            case 93:
                naMenu("1 ~F~igure; 2 ~T~able Box; 3 Te~x~t Box; 4 ~U~ser Box; 5 ~L~ine; 6 ~E~quation: 0", "Graphics");
                return true;
            case 101: macroDefine(); return true;
            case 103: macroPrompt(1); return true;
            default: return false;
        }
    }

    // ------------------------------------------------------------ commands (pull-down menus)
    void cmd51(int c) {
        Editor& e = E();
        bool block = blockOn();
        switch (c) {
            case C_RETRIEVE: retrievePrompt(); break;
            case C_SAVE: if (block) saveBlock(); else saveAs(nullptr); break;
            case C_TI_DOS: case C_TI_SRT: case C_TI_UTF8: {
                TextEnc enc = c == C_TI_UTF8 ? ENC_UTF8 : c == C_TI_DOS ? ENC_CP437 : ENC_AUTO;
                ask("Document to be retrieved: ", U(""), [this, enc](const std::u32string& v) {
                    if (!v.empty()) retrieve(A.fullPath(toW(v)), enc);
                });
                break;
            }
            case C_TO_DOS: exportAs("Document to be saved (DOS Text): ", L".txt", FMT_TXT, ENC_CP437); break;
            case C_TO_GEN: exportAs("Document to be saved (Generic): ", L".txt", FMT_TXT, ENC_UTF8); break;
            case C_TO_RTF: exportAs("Document to be saved (RTF): ", L".rtf", FMT_RTF, ENC_UTF8); break;
            case C_TO_DOCX: exportAs("Document to be saved (DOCX): ", L".docx", FMT_DOCX, ENC_UTF8); break;
            case C_TO_PDF: exportAs("Document to be saved (PDF): ", L".pdf", FMT_NONE, ENC_UTF8); break;
            case C_LISTFILES: listFilesPrompt(); break;
            case C_SUMMARY: openForm(FM_SUMMARY); break;
            case C_PRINT: printMenu51(); break;
            case C_SET_MOUSE: openForm(FM_MOUSE); break;
            case C_SET_DISPLAY: openForm(FM_DISPLAY); break;
            case C_SET_ENV: openForm(FM_ENV); break;
            case C_SET_INIT: openForm(FM_INIT); break;
            case C_SET_KBD: openForm(FM_KBD); break;
            case C_SET_LOC: openForm(FM_LOC); break;
            case C_SHELL: shell51(); break;
            case C_EXIT: exitSeq(); break;
            case C_MOVE: if (e.hasSel()) { A.cut(e); movePending = true; } break;
            case C_COPY: if (e.hasSel()) { A.copy(e); e.endSel(); movePending = true; } break;
            case C_PASTE: A.paste(e); break;
            case C_APPEND:
                if (e.hasSel()) ask("Append to: ", U(""), [this](const std::u32string& f) { appendBlock(f); });
                break;
            case C_DELETE:
                if (e.hasSel())
                    askYN(U("Delete Block? (Y/N)"), false, [this](bool y) {
                        if (y) E().deleteSel();
                        else E().endSel();
                    });
                break;
            case C_UNDELETE:
                menu51("Undelete: 1 ~R~estore; 2 ~P~revious Deletion: 0", [this](char32_t c) {
                    if (c == U'1' || c == U'2') E().undo();
                });
                break;
            case C_BLOCK: if (block) e.endSel(); else e.startSel(true); break;
            case C_SEL_SENT: selectUnit(1); moveOps51(); break;
            case C_SEL_PARA: selectUnit(2); moveOps51(); break;
            case C_SEL_PAGE: selectUnit(3); moveOps51(); break;
            case C_CASE_UP: convertCase(true); break;
            case C_CASE_LOW: convertCase(false); break;
            case C_SWITCH: switchDoc(); break;
            case C_REVEAL: reveal = !reveal; break;
            case C_S_FWD: searchPrompt(false); break;
            case C_S_BACK: searchPrompt(true); break;
            case C_S_NEXT: case C_S_PREV:
                if (e.find.text.empty()) searchPrompt(c == C_S_PREV);
                else { e.find.backward = c == C_S_PREV; doSearch(e.find.text); }
                break;
            case C_S_REPL: replacePrompt(); break;
            case C_GOTO: gotoPrompt(); break;
            case C_L_LINE: openForm(FM_LINE); break;
            case C_L_PAGE: openForm(FM_PAGE); break;
            case C_L_DOC: openForm(FM_DOC); break;
            case C_L_OTHER: openForm(FM_OTHER); break;
            case C_J_LEFT: justify51(AL_LEFT); break;
            case C_J_CENTER: justify51(AL_CENTER); break;
            case C_J_RIGHT: justify51(AL_RIGHT); break;
            case C_J_FULL: justify51(AL_JUSTIFY); break;
            case C_A_INDENT: e.indent(e.doc->set.tab, 0); break;
            case C_A_INDENT2: e.indent(e.doc->set.tab, e.doc->set.tab); break;
            case C_A_CENTER: e.setAlign(AL_CENTER); if (block) e.endSel(); break;
            case C_A_FLUSH: e.setAlign(AL_RIGHT); if (block) e.endSel(); break;
            case C_A_HPG: e.hardPage(); break;
            case C_SPELL: spellMenu(); break;
            case C_THES: thesStart(); break;
            case C_DATE_TEXT: insertDate(); break;
            case C_DATE_CODE: insertDate(); msg = U("Date code inserted as text"); break;
            case C_DATE_FMT: openForm(FM_DATEFMT); break;
            case C_SORT: sortStart(); break;
            case C_GRAMMAR: grammarMenu(); break;
            case C_F_BASE: say("Base Font: Courier 10cpi (screen); printing uses the Windows printer fonts"); break;
            case C_F_NORMAL: fontNormal(); break;
            case C_F_BOLD: boldOrUnder(A_BOLD); break;
            case C_F_UNDER: boldOrUnder(A_UNDER); break;
            case C_F_ITALIC: boldOrUnder(A_ITALIC); break;
            case C_HELP: mode = M_HELP; helpPage = 0; break;
            case C_HELP_INDEX: mode = M_HELP; helpPage = 2; helpLetter = U'A'; break;
            case C_HELP_TEMPLATE: mode = M_HELP; helpPage = 1; break;
            case C_COL_ON: columnsOn(colDefN); break;
            case C_COL_OFF: e.setColumns(0, true); break;
            case C_COL_DEF: openForm(FM_COLDEF); break;
            case C_TBL_CREATE: tblCreate(); break;
            case C_TBL_EDIT: tblEditStart(); break;
            case C_FN_CREATE: noteAction(U'1'); break;
            case C_FN_EDIT: noteAction(U'2'); break;
            case C_FN_NEWNUM: noteAction(U'3'); break;
            case C_FN_OPT: noteAction(U'4'); break;
            case C_STYLES: openStyles(); break;
            case C_MARK_DEFINE: case C_OUT_DEFINE: openForm(FM_PARADEF); break;
            case C_MARK_GENERATE: openForm(FM_GENERATE); break;
            case C_CMP_ADD: compareDisk(); break;
            case C_CMP_REMOVE: removeRedline(); break;
            case C_TRACK: revisionsMenu(); break;
            case C_CMT_CREATE: commentAction(U'A'); break;
            case C_CMT_EDIT: commentAction(U'B'); break;
            case C_CMT_CONVERT: commentAction(U'D'); break;
            case C_MACRO_DEF: macroDefine(); break;
            case C_MACRO_EXEC: macroPrompt(1); break;
            case C_OUT_ON: case C_OUT_OFF: case C_OUT_MOVE: case C_OUT_COPY: case C_OUT_DELETE:
                outlineAction((char32_t)(U'1' + (c - C_OUT_ON)));
                break;
            case C_PARANUM: paraNumPrompt(); break;
            case C_MC_FIELD: case C_MC_ENDREC: case C_MC_INPUT: case C_MC_PAGEOFF: case C_MC_NEXT:
                mergeCodeAction((char32_t)(U'1' + (c - C_MC_FIELD)));
                break;
            case C_MC_MORE: mergeCodeAction(U'6'); break;
            case C_MERGE: mergePrompt(); break;
            case C_F_REDLN: redlineStrike(A_INS); break;
            case C_F_STKOUT: redlineStrike(A_DEL); break;
            case C_NEW: A.newDoc(); break;
            case C_OPEN: case C_FILEMGR: listFilesPrompt(); break;
            case C_CLOSE: exitSeq(); break;
            case C_SAVEAS: saveAs(nullptr); break;
            case C_EXITWP: exitSeq(); break;
            case C_UNDO: e.undo(); break;
            case C_V_BUTTONS: buttons60 = !buttons60; A.setOpt("wp60.buttonBar", buttons60); break;
            case C_V_RIBBON: ribbon60 = !ribbon60; A.setOpt("wp60.ribbon", ribbon60); break;
            case C_V_PULL: pull60 = !pull60; A.setOpt("wp60.menuBar", pull60); break;
            case C_W_NEXT: case C_W_PREV: switchDoc(); break;
            case C_ABOUT: about60(); break;
            case C_F_DBLUND: boldOrUnder(A_UNDER); break;
            case C_ZOOM:
                menu51("Zoom: 1 ~5~0%; 2 ~7~5%; 3 ~1~00%; 4 1~2~5%; 5 1~5~0%; 6 ~2~00%: 0", [this](char32_t c) {
                    static const int z[] = {50, 75, 100, 125, 150, 200};
                    if (c >= U'1' && c <= U'6') {
                        zoom60 = z[c - U'1'];
                        say(U("Zoom ") + itou(zoom60) + U("% (shown in the ribbon; the text mode screen stays 80 columns)"));
                    }
                });
                break;
            default: na(); break;
        }
    }

    void exportAs(const char* label, const wchar_t* ext, FileFmt fmt, TextEnc enc) {
        std::wstring base = E().doc->path;
        if (!base.empty()) base = base.substr(0, base.size() - extOf(base).size());
        ask(label, base.empty() ? U("") : fromW(base + ext), [this, fmt, enc](const std::u32string& v) {
            if (v.empty()) return;
            std::wstring path = A.fullPath(toW(v)), err;
            bool ok = fmt == FMT_NONE ? A.pdf(E(), path, err) : A.save(E(), path, err, fmt, enc, true);
            if (!ok) sayErr(err);
            else msg = U("Saved ") + upper(path);
        });
    }

    void shell51() {
        menu51("1 ~G~o to DOS; 2 ~D~OS Command: 0", [this](char32_t c) {
            if (c == U'1') A.minimize();
            else if (c == U'2')
                ask("DOS command: ", U(""), [this](const std::u32string& v) {
                    if (!v.empty()) A.runCommand(toW(v));
                });
        });
    }

    void fontNormal() {
        Editor& e = E();
        if (e.hasSel()) {
            e.setAttr(A_BOLD | A_UNDER | A_ITALIC, false);
            e.endSel();
        }
        e.typingAttr = 0;
    }
    void appearance51() {
        menu51("1 ~B~old 2 ~U~ndln 3 ~D~bl Und 4 ~I~talc 5 ~O~utln 6 Sh~a~dw 7 Sm ~C~ap 8 ~R~edln 9 ~S~tkout: 0",
               [this](char32_t c) {
                   switch (c) {
                       case U'1': boldOrUnder(A_BOLD); break;
                       case U'2': boldOrUnder(A_UNDER); break;
                       case U'4': boldOrUnder(A_ITALIC); break;
                       case U'3': na("Double Underline"); break;
                       case U'5': na("Outline"); break;
                       case U'6': na("Shadow"); break;
                       case U'7': na("Small Caps"); break;
                       case U'8': redlineStrike(A_INS); break;
                       case U'9': redlineStrike(A_DEL); break;
                       default: break;
                   }
               });
    }
    void size51() {
        naMenu("1 Su~p~rscpt; 2 Su~b~scpt; 3 ~F~ine; 4 ~S~mall; 5 ~L~arge; 6 ~V~ry Large; 7 ~E~xt Large: 0",
               "Font size");
    }
    void fontMenu51() {
        if (blockOn()) {
            menu51("1 ~S~ize; 2 ~A~ppearance: 0", [this](char32_t c) {
                if (c == U'1') size51();
                else if (c == U'2') appearance51();
            });
            return;
        }
        menu51("1 ~S~ize; 2 ~A~ppearance; 3 ~N~ormal; 4 ~B~ase Font; 5 Print ~C~olor: 0", [this](char32_t c) {
            switch (c) {
                case U'1': size51(); break;
                case U'2': appearance51(); break;
                case U'3': fontNormal(); break;
                case U'4': cmd51(C_F_BASE); break;
                case U'5': na("Print Color"); break;
                default: break;
            }
        });
    }

    void textInOut51() {
        menu51("1 ~D~OS Text; 2 ~P~assword; 3 ~S~ave As; 4 ~C~omment; 5 Spreads~h~eet: 0", [this](char32_t c) {
            switch (c) {
                case U'1':
                    menu51("1 ~S~ave; 2 ~R~etrieve (CR/LF to [HRt]); 3 Retrieve (CR/LF to [SRt] in HZone); "
                           "4 ~E~ncoding; 5 ~L~ines; 6 ~F~ollow: 0",
                           [this](char32_t d) {
                               switch (d) {
                                   case U'1': cmd51(C_TO_DOS); break;
                                   case U'2': cmd51(C_TI_DOS); break;
                                   case U'3': cmd51(C_TI_SRT); break;
                                   case U'4': encodingMenu(); break;
                                   case U'5': lineEndMenu(); break;
                                   case U'6': {
                                       Editor& e = E();
                                       if (e.doc->path.empty()) { msg = U("ERROR: Document has no file name"); break; }
                                       A.setFollow(e, !e.doc->follow);
                                       msg = e.doc->follow ? U("Following ") + upper(e.doc->path) : U("Follow mode off");
                                       break;
                                   }
                                   default: break;
                               }
                           });
                    break;
                case U'2': naMenu("Password: 1 ~A~dd/Change; 2 ~R~emove: 0", "Password"); break;
                case U'3':
                    menu51("Save As: 1 ~G~eneric; 2 ~R~TF; 3 ~D~OCX; 4 ~P~DF; 5 WP 5.0; 6 WP 4.2: 0",
                           [this](char32_t d) {
                               switch (d) {
                                   case U'1': cmd51(C_TO_GEN); break;
                                   case U'2': cmd51(C_TO_RTF); break;
                                   case U'3': cmd51(C_TO_DOCX); break;
                                   case U'4': cmd51(C_TO_PDF); break;
                                   case U'5': case U'6': na("WordPerfect file format"); break;
                                   default: break;
                               }
                           });
                    break;
                case U'4':
                    menu51("Comment: 1 ~C~reate; 2 ~E~dit; 3 Con~v~ert to Text: 0", [this](char32_t d) {
                        if (d >= U'1' && d <= U'3') commentAction((char32_t)(U'A' + (d == U'3' ? 3 : d - U'1')));
                    });
                    break;
                case U'5':
                    naMenu("Spreadsheet: 1 ~I~mport; 2 Create ~L~ink; 3 ~E~dit Link; 4 Link ~O~ptions: 0", "Spreadsheet");
                    break;
                default: break;
            }
        });
    }

    void dateMenu51() {
        menu51("1 Date ~T~ext; 2 Date ~C~ode; 3 Date ~F~ormat; 4 ~O~utline; 5 ~P~ara Num; 6 ~D~efine: 0",
               [this](char32_t c) {
                   if (c == U'1') insertDate();
                   else if (c == U'2') cmd51(C_DATE_CODE);
                   else if (c == U'3') openForm(FM_DATEFMT);
                   else if (c == U'4') outlineMenu51();
                   else if (c == U'5') paraNumPrompt();
                   else if (c == U'6') openForm(FM_PARADEF);
               });
    }
    std::u32string fmtDate51(const std::u32string& pat) {
        time_t t = time(nullptr);
        struct tm lt = *localtime(&t);
        static const char* mon[] = {"January", "February", "March", "April", "May", "June", "July",
                                    "August", "September", "October", "November", "December"};
        static const char* wd[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
        std::u32string o;
        for (size_t i = 0; i < pat.size(); ++i) {
            char32_t c = pat[i];
            int mod = 0;
            if ((c == U'%' || c == U'$') && i + 1 < pat.size() && pat[i + 1] >= U'0' && pat[i + 1] <= U'9') {
                mod = c == U'%' ? 1 : 2;
                c = pat[++i];
            }
            char b[32];
            auto num = [&](int v) {
                snprintf(b, sizeof b, mod == 1 ? "%02d" : mod == 2 ? "%2d" : "%d", v);
                o += U(b);
            };
            switch (c) {
                case U'1': num(lt.tm_mday); break;
                case U'2': num(lt.tm_mon + 1); break;
                case U'3': o += mod ? U(std::string(mon[lt.tm_mon], 3).c_str()) : U(mon[lt.tm_mon]); break;
                case U'4': num(lt.tm_year + 1900); break;
                case U'5': snprintf(b, sizeof b, "%02d", lt.tm_year % 100); o += U(b); break;
                case U'6': o += mod ? U(std::string(wd[lt.tm_wday], 3).c_str()) : U(wd[lt.tm_wday]); break;
                case U'7': num(lt.tm_hour); break;
                case U'8': num(lt.tm_hour % 12 ? lt.tm_hour % 12 : 12); break;
                case U'9': snprintf(b, sizeof b, "%02d", lt.tm_min); o += U(b); break;
                case U'0': o += U(lt.tm_hour < 12 ? "am" : "pm"); break;
                default: o += c; break;
            }
        }
        return o;
    }

    void moveOps51() {
        menu51("1 ~M~ove; 2 ~C~opy; 3 ~D~elete; 4 ~A~ppend: 0", [this](char32_t c) {
            Editor& e = E();
            if (!e.hasSel()) return;
            Pos a, b;
            e.selRange(a, b);
            switch (c) {
                case U'1': A.cut(e); movePending = true; break;
                case U'2': A.copy(e); e.endSel(); e.cur = a; movePending = true; break;
                case U'3': e.deleteSel(); break;
                case U'4': ask("Append to: ", U(""), [this](const std::u32string& f) { appendBlock(f); }); break;
                default: e.endSel(); break;
            }
        });
        pr.onCancel = [this]() { E().endSel(); };
    }
    // 1 sentence, 2 paragraph, 3 page
    void selectUnit(int kind) {
        Editor& e = E();
        Pos a, b;
        if (kind == 1) sentenceRange(a, b);
        else if (kind == 2) {
            a = Pos{e.cur.p, 0};
            b = e.cur.p + 1 < (int)e.doc->paras.size() ? Pos{e.cur.p + 1, 0} : e.doc->end();
        } else {
            e.ensureLayout();
            int pg = e.lay.lines[e.lay.lineOf(e.cur)].page;
            int f = e.lay.firstLineOfPage(pg), l = f;
            for (int i = f; i < (int)e.lay.lines.size() && e.lay.lines[i].page == pg; ++i)
                if (e.lay.lines[i].kind == LK_TEXT) l = i;
            a = Pos{e.lay.lines[f].p, e.lay.lines[f].s};
            const VLine& L = e.lay.lines[l];
            b = (L.lastOfPara && L.p + 1 < (int)e.doc->paras.size()) ? Pos{L.p + 1, 0} : Pos{L.p, L.e};
        }
        e.anchor = a;
        e.cur = b;
        e.selOn = true;
        e.selSticky = false;
    }
    void moveMenu51() {
        if (E().hasSel()) {
            menu51("Move: 1 ~B~lock; 2 ~T~abular Column; 3 ~R~ectangle: 0", [this](char32_t c) {
                if (c == U'1') moveOps51();
                else if (c == U'2' || c == U'3') na("Column/Rectangle move");
            });
            return;
        }
        menu51("Move: 1 ~S~entence; 2 ~P~aragraph; 3 Pa~g~e; 4 ~R~etrieve: 0", [this](char32_t c) {
            if (c >= U'1' && c <= U'3') {
                selectUnit((int)(c - U'0'));
                moveOps51();
            } else if (c == U'4') {
                menu51("Retrieve: 1 ~B~lock; 2 ~T~abular Column; 3 ~R~ectangle: 0", [this](char32_t d) {
                    if (d == U'1') { movePending = false; A.paste(E()); }
                    else if (d == U'2' || d == U'3') na("Column/Rectangle retrieve");
                });
            }
        });
    }

    void convertCase(bool up) {
        Editor& e = E();
        if (!e.hasSel()) return;
        Pos a, b;
        e.selRange(a, b);
        e.doc->pushUndo(e.cur, a.p, b.p);
        for (int p = a.p; p <= b.p; ++p) {
            auto& t = e.doc->paras[p].t;
            int s0 = p == a.p ? a.o : 0, s1 = p == b.p ? b.o : (int)t.size();
            for (int i = s0; i < s1 && i < (int)t.size(); ++i) {
                char32_t c = t[i].c;
                t[i].c = (char32_t)(up ? towupper((wint_t)c) : towlower((wint_t)c));
            }
        }
        e.doc->touchParas(a.p, b.p);
        e.endSel();
    }

    void justify51(uint8_t al) {
        Editor& e = E();
        int p0 = e.cur.p, p1 = (int)e.doc->paras.size() - 1;
        bool sel = e.hasSel();
        if (sel) {
            Pos a, b;
            e.selRange(a, b);
            p0 = a.p;
            p1 = b.p;
            e.endSel();
        }
        uint8_t was = e.doc->paras[p0].align;
        e.doc->pushUndo(e.cur, p0, p1);
        for (int p = p0; p <= p1; ++p) {
            Para& P = e.doc->paras[p];
            if (sel || P.align == was || P.align == AL_LEFT || P.align == AL_JUSTIFY || al == AL_CENTER || al == AL_RIGHT)
                P.align = al;
        }
        e.doc->touchParas(p0, p1);
    }

    // ------------------------------------------------------------ sort
    void sortStart() {
        Editor& e = E();
        if (e.hasSel()) {
            Pos a, b;
            e.selRange(a, b);
            int p1 = (b.o == 0 && b.p > a.p) ? b.p - 1 : b.p;
            sortMenu(a.p, p1);
            return;
        }
        ask("Input file to sort: ", U("(Screen)"), [this](const std::u32string& v) {
            if (!v.empty() && v != U("(Screen)")) { na("Sorting a file on disk"); return; }
            ask("Output file for sort: ", U("(Screen)"), [this](const std::u32string& w) {
                if (!w.empty() && w != U("(Screen)")) { na("Sorting to a file on disk"); return; }
                sortMenu(0, (int)E().doc->paras.size() - 1);
            });
        });
    }
    void sortMenu(int p0, int p1) {
        std::string l = std::string("Sort by Line: 1 ~P~erform Action; 6 ~O~rder (") +
                        (sortDesc ? "Descending" : "Ascending") + "); 7 ~T~ype (" +
                        (sortNum ? "Numeric" : "Alphanumeric") + "): 0";
        menu51(l.c_str(), [this, p0, p1](char32_t c) {
            if (c == U'1') doSort(p0, p1);
            else if (c == U'6') { sortDesc = !sortDesc; sortMenu(p0, p1); }
            else if (c == U'7') { sortNum = !sortNum; sortMenu(p0, p1); }
        });
        pr.onCancel = [this]() { E().endSel(); };
    }
    void doSort(int p0, int p1) {
        Editor& e = E();
        if (p1 <= p0) { e.endSel(); return; }
        std::vector<Para> v(e.doc->paras.begin() + p0, e.doc->paras.begin() + p1 + 1);
        auto key = [](const Para& P) {
            std::wstring s;
            for (const Ch& c : P.t) s += (wchar_t)towlower((wint_t)c.c);
            size_t i = s.find_first_not_of(L" \t");
            return i == std::wstring::npos ? std::wstring() : s.substr(i);
        };
        bool num = sortNum, desc = sortDesc;
        std::stable_sort(v.begin(), v.end(), [&](const Para& x, const Para& y) {
            if (num) {
                double a = wcstod(key(x).c_str(), nullptr), b = wcstod(key(y).c_str(), nullptr);
                return desc ? a > b : a < b;
            }
            return desc ? key(y) < key(x) : key(x) < key(y);
        });
        e.endSel();
        e.doc->pushUndo(e.cur, p0, p1);
        for (int p = p0; p <= p1; ++p) {
            bool pb = e.doc->paras[p].pageBefore;
            e.doc->paras[p] = v[p - p0];
            e.doc->paras[p].pageBefore = pb;
        }
        e.doc->touchParas(p0, p1);
        e.cur = e.doc->clamp(e.cur);
        msg = U("Sorted ") + itou(p1 - p0 + 1) + U(" lines");
    }

    // ------------------------------------------------------------ print
    void printMenu51() {
        if (E().hasSel()) { printMenu(); return; }
        openForm(FM_PRINT);
    }
    static const char* qualName(int q) {
        static const char* n[] = {"", "Do Not Print", "Draft", "Medium", "High"};
        return n[std::clamp(q, 1, 4)];
    }
    void printPages(Editor& e, int from, int to) {
        std::wstring err;
        say("* Please Wait *");
        int n = copiesByPrinter ? 1 : std::max(1, copies);
        for (int i = 0; i < n; ++i)
            if (!A.print(e, from, to, false, err)) { sayErr(err); return; }
        msg = U("Printing to ") + fromW(A.printerName());
    }
    void printAction(char32_t c) {
        Editor& e = E();
        switch (c) {
            case U'1': printPages(e, 0, 0); break;
            case U'2': {
                e.ensureLayout();
                int pg = e.lay.lines[e.lay.lineOf(e.cur)].page;
                printPages(e, pg, pg);
                break;
            }
            case U'3':
                ask("Document name: ", U(""), [this](const std::u32string& v) {
                    if (v.empty()) return;
                    std::wstring path = A.fullPath(toW(v));
                    ask("Page(s): ", U("(All)"), [this, path](const std::u32string& pg) {
                        Editor tmp(std::make_unique<Document>());
                        std::wstring err;
                        if (!loadDocument(path, *tmp.doc, err)) { sayErr(err); return; }
                        int a = 0, b = 0;
                        parsePages(pg, a, b);
                        printPages(tmp, a, b);
                    });
                });
                break;
            case U'4': pushForm(FM_CTLPRN); break;
            case U'5':
                ask("Page(s): ", U(""), [this](const std::u32string& v) {
                    if (v.empty()) return;
                    int a = 0, b = 0;
                    parsePages(v, a, b);
                    printPages(E(), a, b);
                });
                break;
            case U'6': {
                std::wstring t = tempPdf(), err;
                say("* Please Wait *");
                if (!A.pdf(e, t, err)) sayErr(err);
                else {
                    msg.clear();
                    A.openWithShell(t);
                }
                break;
            }
            case U'7':
                askYN(U("Proceed with printer initialization? (Y/N)"), false, [this](bool y) {
                    if (y) msg = U("Printer initialized: ") + fromW(A.printerName());
                });
                break;
            case U'S':
                A.printerSetup();
                break;
            case U'B':
                askField(U'B', 0, fmtMeas(bindIn, unitE, true), [this](const std::u32string& v) {
                    double d;
                    if (parseMeas(v, unitE, true, d)) bindIn = d;
                });
                break;
            case U'N':
                askField(U'N', 0, itou(copies), [this](const std::u32string& v) {
                    int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                    if (n >= 1 && n <= 999) copies = n;
                });
                break;
            case U'U':
                menu51("1 ~W~ordPerfect; 2 ~P~rinter: 0", [this](char32_t d) {
                    if (d == U'1' || d == U'2') copiesByPrinter = d == U'2';
                });
                break;
            case U'G': case U'T': {
                bool g = c == U'G';
                std::string l = std::string(g ? "Graphics" : "Text") +
                                " Quality: 1 Do ~N~ot Print; 2 ~D~raft; 3 ~M~edium; 4 ~H~igh: 0";
                menu51(l.c_str(), [this, g](char32_t d) {
                    if (d >= U'1' && d <= U'4') (g ? gQual : tQual) = (int)(d - U'0');
                });
                break;
            }
            default: break;
        }
    }
    static void parsePages(const std::u32string& v, int& a, int& b) {
        std::string s = toUtf8(v);
        a = b = 0;
        if (s.empty() || s[0] == '(') return;
        char* end = nullptr;
        a = (int)strtol(s.c_str(), &end, 10);
        if (end && *end == '-') {
            const char* r = end + 1;
            b = *r ? (int)strtol(r, nullptr, 10) : 9999;
        } else b = a;
        if (a < 1) a = 1;
        if (b < a) b = a;
    }

    // ------------------------------------------------------------ full-screen menus
    void openForm(int f) {
        forms.clear();
        forms.push_back(f);
        mode = M_FORM;
        msg.clear();
        if (f == FM_DATEFMT) dateFmtPrompt();
    }
    void pushForm(int f) {
        forms.push_back(f);
        mode = M_FORM;
        if (f == FM_DATEFMT) dateFmtPrompt();
    }
    void formBack() {
        if (!forms.empty()) forms.pop_back();
        if (forms.empty()) mode = M_EDIT;
    }
    void formExit() {
        forms.clear();
        mode = M_EDIT;
    }
    void dateFmtPrompt() {
        ask("Date Format: ", datePat, [this](const std::u32string& v) {
            if (!v.empty() && v.size() < 40) {
                datePat = v;
                saveDatePat();
            }
            formBack();
        });
        pr.onCancel = [this]() { formBack(); };
    }
    // edit a value in place (line = 0 first line of the item, 1 the second)
    void askField(char32_t key, int line, const std::u32string& def, std::function<void(const std::u32string&)> done) {
        int y = -1, x = 40;
        for (const Hit& h : hits)
            if (h.key == key) { y = h.y + line; x = h.vx; }
        ask("", def, done);
        fieldY = y;
        fieldX = x;
    }
    void askYNField(char32_t key, bool def, std::function<void(bool)> done) {
        int y = -1, x = 40;
        for (const Hit& h : hits)
            if (h.key == key) { y = h.y; x = h.vx; }
        pr = Prompt{};
        pr.type = Prompt::YESNO;
        pr.yesDefault = def;
        pr.yn51 = true;
        pr.onYes = done;
        fieldY = y;
        fieldX = x;
    }

    // one numbered line: "     1 - ~L~abel                   value"
    void fRow(Screen& s, int y, char32_t key, const char* label, const std::u32string& val = U(""), int vx = 40,
              int x = 5) {
        const Scheme& C = sch();
        std::u32string k(1, key);
        s.text(x, y, k + U(" - "), C.text);
        drawHot(s, x + 4, y, label, C.text);
        if (!val.empty()) s.text(vx, y, val, C.text);
        const char* t = strchr(label, '~');
        char32_t hot = t ? (char32_t)toupper((unsigned char)t[1]) : key;
        hits.push_back({y, key, hot, vx});
    }
    void fVal(Screen& s, int x, int y, const char* label, const std::u32string& val, int vx = 40) {
        const Scheme& C = sch();
        s.text(x, y, label, C.text);
        if (!val.empty()) s.text(vx, y, val, C.text);
    }
    static std::u32string yesNo(bool b) { return U(b ? "Yes" : "No"); }
    std::u32string measH(double in) const { return fmtMeas(in, unitE, true); }
    std::u32string measV(double in) const { return fmtMeas(in, unitE, false); }
    double leftIn() { return E().doc->set.marginL / 10.0; }
    double rightIn() { return 8.5 - (E().doc->set.marginR + 1) / 10.0; }
    double bottomIn() { return std::max(0.0, 11.0 - topIn - E().doc->set.linesPerPage / 6.0); }
    static const char* alignName(int al) {
        return al == AL_CENTER ? "Center" : al == AL_RIGHT ? "Right" : al == AL_JUSTIFY ? "Full" : "Left";
    }
    static const char* colorName(int c) {
        static const char* n[] = {"Black", "Blue", "Green", "Cyan", "Red", "Magenta", "Brown", "Gray",
                                  "Dark Gray", "Light Blue", "Light Green", "Light Cyan", "Light Red",
                                  "Light Magenta", "Yellow", "White"};
        return n[c & 15];
    }
    static std::u32string unitName(char u) {
        std::u32string s(1, (char32_t)u);
        return s;
    }

    void drawForm(Screen& s) {
        const Scheme& C = sch();
        hits.clear();
        if (forms.empty()) { mode = M_EDIT; return; }
        Editor& e = E();
        std::string bottom = "Selection: ";
        int f = forms.back();
        switch (f) {
            case FM_FORMAT: {
                s.text((s.w - 6) / 2, 0, "Format", C.text);
                auto two = [&](int y, const char* a, const char* b) {
                    s.text(14, y, a, C.text);
                    s.text(49, y, b, C.text);
                };
                fRow(s, 2, U'1', "~L~ine");
                two(3, "Hyphenation", "Line Spacing");
                two(4, "Justification", "Margins Left/Right");
                two(5, "Line Height", "Tab Set");
                two(6, "Line Numbering", "Widow/Orphan Protection");
                fRow(s, 8, U'2', "~P~age");
                two(9, "Center Page (top to bottom)", "Page Numbering");
                two(10, "Force Odd/Even Page", "Paper Size/Type");
                two(11, "Headers and Footers", "Suppress");
                two(12, "Margins Top/Bottom", "");
                fRow(s, 14, U'3', "~D~ocument");
                two(15, "Display Pitch", "Redline Method");
                two(16, "Initial Codes/Font", "Summary");
                fRow(s, 18, U'4', "~O~ther");
                two(19, "Advance", "Overstrike");
                two(20, "Conditional End of Page", "Printer Functions");
                two(21, "Decimal Characters", "Underline Spaces/Tabs");
                two(22, "Language", "Border Options");
                two(23, "", "End Centering/Alignment");
                break;
            }
            case FM_LINE: {
                s.text(0, 0, "Format: Line", C.text);
                fRow(s, 2, U'1', "~H~yphenation", yesNo(hyph));
                fRow(s, 4, U'2', "Hyphenation ~Z~one - Left", itou(hzL) + U("%"));
                fVal(s, 28, 5, "Right", itou(hzR) + U("%"));
                fRow(s, 7, U'3', "~J~ustification", U(alignName(e.doc->paras[e.cur.p].align)));
                fRow(s, 9, U'4', "~L~ine Height", U("Auto"));
                fRow(s, 11, U'5', "Line ~N~umbering", U("No"));
                fRow(s, 13, U'6', "Line ~S~pacing", U("1"));
                fRow(s, 15, U'7', "~M~argins - Left", measH(leftIn()));
                fVal(s, 19, 16, "Right", measH(rightIn()));
                {
                    std::u32string ts = tabSetCode(e, e.tabStops());  // "[Tab Set:Rel; ...]"
                    ts = ts.substr(9, ts.size() - 10);
                    if ((int)ts.size() > s.w - 41) ts = ts.substr(0, std::max(0, s.w - 44)) + U("...");
                    fRow(s, 18, U'8', "~T~ab Set", ts);
                }
                fRow(s, 20, U'9', "~W~idow/Orphan Protection", yesNo(widow));
                break;
            }
            case FM_PAGE: {
                s.text(0, 0, "Format: Page", C.text);
                fRow(s, 2, U'1', "~C~enter Page (top to bottom)", yesNo(centerPage));
                fRow(s, 4, U'2', "~F~orce Odd/Even Page");
                fRow(s, 6, U'3', "~H~eaders", e.doc->set.header.empty() ? U("") : U("HA Every page"));
                fRow(s, 8, U'4', "F~o~oters", e.doc->set.footer.empty() ? U("") : U("FA Every page"));
                fRow(s, 10, U'5', "~M~argins - Top", measV(topIn));
                fVal(s, 19, 11, "Bottom", measV(bottomIn()));
                fRow(s, 13, U'6', "~P~age Numbering", e.doc->set.pageNumPos ? U(pgPosName(e.doc->set.pageNumPos)) : U(""));
                fRow(s, 15, U'7', "Paper ~S~ize", U("8.5\" x 11\""));
                fVal(s, 15, 16, "Type", U("Standard"));
                fRow(s, 18, U'8', "S~u~ppress (this page only)", e.doc->set.hfSkipFirst ? U("Page 1") : U(""));
                break;
            }
            case FM_DOC: {
                s.text(0, 0, "Format: Document", C.text);
                fRow(s, 2, U'1', "~D~isplay Pitch - Automatic", U("Yes"));
                fVal(s, 25, 3, "Width", measH(0.1));
                fRow(s, 5, U'2', "Initial ~C~odes");
                fRow(s, 7, U'3', "Initial Base ~F~ont", U("Courier 10cpi"));
                fRow(s, 9, U'4', "~R~edline Method", U("Printer Dependent"));
                fRow(s, 11, U'5', "~S~ummary");
                break;
            }
            case FM_OTHER: {
                s.text(0, 0, "Format: Other", C.text);
                fRow(s, 2, U'1', "~A~dvance");
                fRow(s, 4, U'2', "~C~onditional End of Page");
                fRow(s, 6, U'3', "~D~ecimal/Align Character", U("."));
                fVal(s, 9, 7, "Thousands' Separator", U(","));
                fRow(s, 9, U'4', "~L~anguage", U("US"));
                fRow(s, 11, U'5', "~O~verstrike");
                fRow(s, 13, U'6', "~P~rinter Functions");
                fRow(s, 15, U'7', "~U~nderline - Spaces", U("Yes"));
                fVal(s, 21, 16, "Tabs", U("No"));
                fRow(s, 18, U'8', "~B~order Options");
                fRow(s, 20, U'9', "~E~nd Centering/Alignment");
                break;
            }
            case FM_PRINT: {
                s.text(0, 0, "Print", C.text);
                fRow(s, 2, U'1', "~F~ull Document");
                fRow(s, 3, U'2', "~P~age");
                fRow(s, 4, U'3', "~D~ocument on Disk");
                fRow(s, 5, U'4', "~C~ontrol Printer");
                fRow(s, 6, U'5', "~M~ultiple Pages");
                fRow(s, 7, U'6', "~V~iew Document");
                fRow(s, 8, U'7', "~I~nitialize Printer");
                s.text(0, 10, "Options", C.text);
                std::u32string pn = fromW(A.printerName());
                if ((int)pn.size() > s.w - 41) pn.resize(std::max(0, s.w - 41));
                fRow(s, 12, U'S', "Select Printer", pn);
                fRow(s, 13, U'B', "Binding Offset", measH(bindIn));
                fRow(s, 14, U'N', "Number of Copies", itou(copies));
                fRow(s, 15, U'U', "Multiple Copies Generated by", U(copiesByPrinter ? "Printer" : "WordPerfect"));
                fRow(s, 16, U'G', "Graphics Quality", U(qualName(gQual)));
                fRow(s, 17, U'T', "Text Quality", U(qualName(tQual)));
                for (int i = 7; i < (int)hits.size(); ++i) hits[i].hot = hits[i].key;
                break;
            }
            case FM_CTLPRN: {
                s.text(0, 0, "Print: Control Printer", C.text);
                s.text(0, 2, "Current Job", C.bold);
                s.text(0, 4, "Job Number: None", C.text);
                s.text(40, 4, "Page Number: None", C.text);
                s.text(0, 5, "Status:     No print jobs", C.text);
                s.text(40, 5, "Current Copy: None", C.text);
                s.text(0, 6, "Message:    None", C.text);
                s.text(0, 7, "Paper:      None", C.text);
                s.text(0, 8, "Location:   None", C.text);
                s.text(0, 9, "Action:     None", C.text);
                s.text(0, 11, "Job  Document              Destination          Print Options", C.under);
                s.text(0, 16, "Additional Jobs Not Shown: 0", C.text);
                s.text(0, 18, "(RetroWrite hands print jobs to Windows - see the Windows print queue.)", C.text);
                bottom = "1 Cancel Job(s); 2 Rush Job; 3 Display Jobs; 4 Go (start printer); 5 Stop: ";
                break;
            }
            case FM_SETUP: {
                s.text(0, 0, "Setup", C.text);
                fRow(s, 2, U'1', "~M~ouse");
                fRow(s, 4, U'2', "~D~isplay");
                fRow(s, 6, U'3', "~E~nvironment");
                fRow(s, 8, U'4', "~I~nitial Settings");
                fRow(s, 10, U'5', "~K~eyboard Layout", U(altKbd ? "ALTRNAT" : ""));
                fRow(s, 12, U'6', "~L~ocation of Files");
                fRow(s, 16, U'7', "~R~etroWrite (Windows, Look, Screen)");
                break;
            }
            case FM_MOUSE: {
                s.text(0, 0, "Setup: Mouse", C.text);
                fRow(s, 2, U'1', "~T~ype", U("Windows Mouse"));
                fRow(s, 4, U'2', "~P~ort");
                fRow(s, 6, U'3', "~D~ouble-click Interval (1=.01 sec)", U("50"), 45);
                fRow(s, 8, U'4', "~S~ubmenu Delay Time (1=.01 sec)", U("0"), 45);
                fRow(s, 10, U'5', "~A~cceleration Factor (1-1000)", U("Windows"), 45);
                fRow(s, 12, U'6', "~L~eft-Handed Mouse", U("No"), 45);
                fRow(s, 14, U'7', "Assisted ~M~ouse Pointer Movement", U("No"), 45);
                break;
            }
            case FM_DISPLAY: {
                s.text(0, 0, "Setup: Display", C.text);
                fRow(s, 2, U'1', "~C~olors/Fonts/Attributes");
                fRow(s, 4, U'2', "~G~raphics Screen Type", U("VGA 640x480 16 color"), 45);
                std::string ts = std::string(A.set.fixed80 ? "80x25" : "Fills the window") +
                                 (A.set.nineDot ? ", 9-dot" : ", 8-dot") + (A.set.fullscreen ? ", full screen" : "");
                fRow(s, 6, U'3', "~T~ext Screen Type", U(ts.c_str()), 45);
                fRow(s, 8, U'4', "~M~enu Options");
                fRow(s, 10, U'5', "~V~iew Document Options");
                fRow(s, 12, U'6', "~E~dit-Screen Options");
                break;
            }
            case FM_COLORS: {
                s.text(0, 0, "Setup: Colors", C.text);
                for (int i = 0; i < kNumSchemes51; ++i) {
                    int y = 2 + i;
                    fRow(s, y, (char32_t)(U'1' + i), kSchemes51[i].name);
                    if (i == c51) s.put(3, y, 0x25BA, C.bold);
                }
                int y = 3 + kNumSchemes51;
                s.text(2, y, "Attribute", C.under, 20);
                s.text(24, y, "Foreground", C.under);
                s.text(38, y, "Background", C.under);
                s.text(52, y, "Sample", C.under);
                struct R { const char* n; uint8_t a; uint8_t fx; };
                R rows[] = {{"Normal", C.text, 0},
                            {"Blocked", C.block, 0},
                            {"Underline", C.under, (uint8_t)(C.realUnderline ? FX_UNDER : 0)},
                            {"Bold", C.bold, 0},
                            {"Italics", C.italic, 0},
                            {"Bold & Underline", C.boldUnder, (uint8_t)(C.realUnderline ? FX_UNDER : 0)},
                            {"Reveal Codes", C.codes, 0},
                            {"Pull-Down Menu", C.menu, 0},
                            {"Pull-Down Letter", C.menuHot, 0}};
                for (int i = 0; i < 9 && y + 1 + i < s.h - 1; ++i) {
                    int yy = y + 1 + i;
                    s.text(2, yy, rows[i].n, C.text);
                    s.text(24, yy, colorName(rows[i].a), C.text);
                    s.text(38, yy, colorName(rows[i].a >> 4), C.text);
                    for (int k = 0; k < 6; ++k) s.put(52 + k, yy, (char32_t)"Sample"[k], rows[i].a, rows[i].fx);
                }
                bottom = "Press a number or Up/Down to choose; Exit when done: ";
                break;
            }
            case FM_MENUOPT: {
                s.text(0, 0, "Setup: Menu Options", C.text);
                static const char* la[] = {"Bold", "Underline", "Normal"};
                fRow(s, 2, U'1', "~M~enu Letter Display");
                s.text(45, 2, la[letterAttr], letterAttr == 0 ? C.bold : letterAttr == 1 ? C.under : C.text);
                fRow(s, 4, U'2', "~P~ull-Down Menu");
                s.text(45, 4, " Reverse ", C.menu);
                fRow(s, 6, U'3', "Pull-~D~own Letter");
                s.text(45, 6, " Bold ", C.menuHot);
                fRow(s, 8, U'4', "~A~lt Key Selects Pull-Down Menu", U("No"), 45);
                fRow(s, 10, U'5', "Menu Bar ~S~eparator Line", yesNo(barSep), 45);
                fRow(s, 12, U'6', "Menu Bar ~R~emains Visible", yesNo(barAlways), 45);
                break;
            }
            case FM_VIEWOPT: {
                s.text(0, 0, "Setup: View Document Options", C.text);
                fRow(s, 2, U'1', "~T~ext in Black & White", U("No"), 45);
                fRow(s, 4, U'2', "~G~raphics in Black & White", U("No"), 45);
                fRow(s, 6, U'3', "~B~old Displayed with Color", U("Yes"), 45);
                s.text(5, 9, "(View Document opens a PDF preview in your PDF viewer.)", C.text);
                break;
            }
            case FM_EDITSCR: {
                s.text(0, 0, "Setup: Edit-Screen Options", C.text);
                fRow(s, 2, U'1', "~A~utomatic Format and Rewrite", U("Yes"), 45);
                fRow(s, 4, U'2', "~C~omments Display", yesNo(showComments), 45);
                fRow(s, 6, U'3', "~F~ilename on the Status Line", yesNo(fnStatus), 45);
                fRow(s, 8, U'4', "~H~ard Return Display Character", std::u32string(1, hrtChar), 45);
                fRow(s, 10, U'5', "~M~erge Codes Display", U("Yes"), 45);
                fRow(s, 12, U'6', "~R~eveal Codes Window Size", itou(revealSize), 45);
                fRow(s, 14, U'7', "~S~ide-by-side Columns Display", U("Yes"), 45);
                break;
            }
            case FM_ENV: {
                s.text(0, 0, "Setup: Environment", C.text);
                fRow(s, 2, U'1', "~B~ackup Options");
                fRow(s, 4, U'2', "B~e~ep Options");
                fRow(s, 19, U'9', "~S~pell as You Type (RetroWrite)", yesNo(A.set.liveSpell), 45);
                fRow(s, 6, U'3', "~C~ursor Speed", U(A.set.blink ? "Normal (blinking)" : "Normal (steady)"), 45);
                fRow(s, 8, U'4', "~D~ocument Management/Summary");
                fRow(s, 10, U'5', "~H~yphenation", U("External Dictionary/Rules"), 45);
                fRow(s, 12, U'6', "~P~rompt for Hyphenation", U("When Required"), 45);
                fRow(s, 14, U'7', "~U~nits of Measure");
                fRow(s, 16, U'8', "~A~lternate Keyboard (F1 = Help, Esc = Cancel,", yesNo(altKbd), 60);
                s.text(9, 17, "F3 = Repeat)", C.text);
                break;
            }
            case FM_UNITS: {
                s.text(0, 0, "Setup: Units of Measure", C.text);
                fRow(s, 2, U'1', "~D~isplay and Entry of Numbers", U(""), 45);
                fVal(s, 9, 3, "for Margins, Tabs, etc.", unitName(unitE), 45);
                fRow(s, 5, U'2', "~S~tatus Line Display", unitName(unitS), 45);
                s.text(0, 8, "Legend:", C.text);
                s.text(5, 10, "\" = inches", C.text);
                s.text(5, 11, "i = inches", C.text);
                s.text(5, 12, "c = centimeters", C.text);
                s.text(5, 13, "p = points", C.text);
                s.text(5, 14, "w = 1200ths of an inch", C.text);
                s.text(5, 15, "u = WordPerfect 4.2 Units (Lines/Columns)", C.text);
                break;
            }
            case FM_INIT: {
                s.text(0, 0, "Setup: Initial Settings", C.text);
                fRow(s, 2, U'1', "M~e~rge");
                fRow(s, 4, U'2', "~D~ate Format", datePat, 50);
                fRow(s, 6, U'3', "E~q~uations");
                fRow(s, 8, U'4', "~F~ormat Retrieved Documents for Default Printer", U("No"), 60);
                fRow(s, 10, U'5', "~I~nitial Codes");
                fRow(s, 12, U'6', "~R~epeat Value", itou(repeatN), 50);
                fRow(s, 14, U'7', "~T~able of Authorities");
                fRow(s, 16, U'8', "~P~rint Options");
                break;
            }
            case FM_KBD: {
                s.text(0, 0, "Setup: Keyboard Layout", C.text);
                static const char* kb[] = {"ALTRNAT", "ENHANCED", "EQUATION", "MACROS", "SHORTCUT"};
                kbdSel = std::clamp(kbdSel, 0, 4);
                for (int i = 0; i < 5; ++i) {
                    uint8_t a = i == kbdSel ? C.block : C.text;
                    s.fill(3, 2 + i, 30, 1, U' ', a);
                    s.text(5, 2 + i, kb[i], a);
                    if (i == 0 && altKbd) s.put(3, 2 + i, U'*', a);
                }
                s.text(0, 9, altKbd ? "Current: ALTRNAT  (F1 = Help, Esc = Cancel, F3 = Repeat)"
                                    : "Current: ORIGINAL (WordPerfect 5.1 keyboard)", C.text);
                bottom = "1 Select; 2 Delete; 3 Rename; 4 Create; 5 Copy; 6 Original; 7 Edit; 8 Map; N Name Search: ";
                break;
            }
            case FM_LOC: {
                s.text(0, 0, "Setup: Location of Files", C.text);
                fRow(s, 2, U'1', "~B~ackup Files");
                fRow(s, 4, U'2', "~K~eyboard/Macro Files");
                fRow(s, 6, U'3', "~T~hesaurus/Spell/Hyphenation", U(""), 45);
                fVal(s, 15, 7, "Main", U("(Windows spell checker, WordNet)"), 45);
                fVal(s, 15, 8, "Supplementary", U("(Windows user dictionary)"), 45);
                fRow(s, 10, U'4', "~P~rinter Files", U("(Windows printers)"), 45);
                fRow(s, 12, U'5', "~S~tyle Files");
                fRow(s, 14, U'6', "~G~raphic Files");
                std::u32string d = upper(A.cwd());
                if ((int)d.size() > s.w - 46) d = U("...") + d.substr(d.size() - (s.w - 49));
                fRow(s, 16, U'7', "~D~ocuments", d, 45);
                break;
            }
            case FM_RW: {
                s.text(0, 0, "Setup: RetroWrite", C.text);
                fRow(s, 2, U'1', "~E~xplorer \"Edit with RetroWrite\" Menu", yesNo(A.shellRegistered()), 50);
                fRow(s, 4, U'2', "Replace ~N~otepad", yesNo(A.notepadReplaced()), 50);
                fRow(s, 6, U'3', "~O~pen Files in One Window", yesNo(A.set.singleInstance), 50);
                fRow(s, 8, U'4', "~R~eopen Last Files at Start", yesNo(A.set.restoreSession), 50);
                fRow(s, 10, U'5', "~W~atch Files for Changes on Disk", yesNo(A.set.watchFiles), 50);
                fRow(s, 12, U'6', "~B~linking Cursor", yesNo(A.set.blink), 50);
                fRow(s, 14, U'7', "~F~ull Screen (Alt-Enter)", yesNo(A.set.fullscreen), 50);
                fRow(s, 16, U'8', "~L~ook", U("WordPerfect 5.1"), 50);
                break;
            }
            case FM_LOOK: {
                s.text(0, 0, "Setup: RetroWrite Look", C.text);
                for (int i = 0; i < TH_COUNT && 2 + i < s.h - 2; ++i) {
                    char32_t k = i < 9 ? (char32_t)(U'1' + i) : (char32_t)(U'A' + i - 9);
                    std::string n = std::string(themeName(i)) + " (" + themeYear(i) + ")";
                    std::string lab = n;
                    fRow(s, 2 + i, k, "", U(""));
                    s.text(9, 2 + i, lab.c_str(), i == A.set.theme ? C.bold : C.text);
                    hits.back().hot = k;
                }
                break;
            }
            case FM_COLDEF: {
                s.text(0, 0, "Text Column Definition", C.text);
                fRow(s, 2, U'1', "~T~ype", U("Newspaper"), 45);
                fRow(s, 4, U'2', "~N~umber of Columns", itou(colDefN), 45);
                fRow(s, 6, U'3', "~D~istance Between Columns", measH(0.3), 45);
                fRow(s, 8, U'4', "~M~argins", U(""), 45);
                s.text(5, 10, "Column    Left      Right          Column    Left      Right", C.text);
                int w = colWidth(e, colDefN);
                for (int c = 0; c < 24; ++c) {
                    int x = c < 12 ? 7 : 39, y = 11 + c % 12;
                    if (y >= s.h - 1) continue;
                    std::u32string n = itou(c + 1) + U(":");
                    s.text(x + 2 - (int)n.size() + 1, y, n, C.text);
                    if (c < colDefN) {
                        int l = e.doc->set.marginL + c * (w + 3);
                        s.text(x + 6, y, measH(l / 10.0), C.text);
                        s.text(x + 16, y, measH((l + w) / 10.0), C.text);
                    }
                }
                break;
            }
            case FM_SUMMARY: {
                s.text(0, 0, "Document Summary", C.text);
                std::u32string rev = e.doc->diskMtime ? fmtFileTime(e.doc->diskMtime, true) : U("(not saved)");
                fVal(s, 5, 2, "Revision Date", rev, 30);
                fRow(s, 4, U'1', "~C~reation Date", rev, 30);
                std::u32string fn = e.doc->path.empty() ? U("") : upper(fileNameOf(e.doc->path));
                fRow(s, 6, U'2', "Document ~N~ame", fn, 30);
                std::wstring ext = extOf(e.doc->path);
                fVal(s, 9, 7, "Document Type", ext.empty() ? U("") : upper(ext.substr(1)), 30);
                fRow(s, 9, U'3', "~A~uthor", U(""), 30);
                fVal(s, 9, 10, "Typist", U(""), 30);
                fRow(s, 12, U'4', "~S~ubject", U(""), 30);
                fRow(s, 14, U'5', "Accou~n~t", U(""), 30);
                fRow(s, 16, U'6', "~K~eywords", U(""), 30);
                fRow(s, 18, U'7', "A~b~stract", U(""), 30);
                int w, c, p;
                e.stats(w, c, p);
                e.ensureLayout();
                std::u32string st = U("Words ") + itou(w) + U("   Characters ") + itou(c) + U("   Paragraphs ") +
                                    itou(p) + U("   Pages ") + itou(e.lay.pages());
                s.fill(0, 20, s.w, 1, 0x2500, C.text);
                s.text(5, 21, st, C.text);
                break;
            }
            case FM_DATEFMT: {
                s.text(0, 0, "Date Format", C.text);
                s.text(5, 2, "Character  Meaning", C.text);
                const char* L[] = {"1      Day of the Month", "2      Month (number)", "3      Month (word)",
                                   "4      Year (all four digits)", "5      Year (last two digits)",
                                   "6      Day of the Week (word)", "7      Hour (24-hour clock)",
                                   "8      Hour (12-hour clock)", "9      Minute", "0      am / pm",
                                   "%, $   Used before a number, will:"};
                for (int i = 0; i < 11; ++i) s.text(9, 3 + i, L[i], C.text);
                s.text(18, 14, "Pad numbers less than 10 with a leading zero or space", C.text);
                s.text(18, 15, "Abbreviate the month or day of the week", C.text);
                s.text(5, 17, "Examples:  3 1, 4        = December 25, 1984", C.text);
                s.text(16, 18, "%2/%1/5 (6)   = 01/01/85 (Tuesday)", C.text);
                s.text(16, 19, "$2/$1/5 ($6)  =  1/ 1/85 (Tue)", C.text);
                s.text(16, 20, "8:90          = 10:55am", C.text);
                s.text(5, 22, U("Today:     ") + fmtDate51(pr.type == Prompt::TEXT ? pr.input : datePat), C.text);
                break;
            }
            case FM_PAGE42: {
                const DocSettings& d = e.doc->set;
                s.text(0, 0, "Page Format", C.text);
                fRow(s, 2, U'1', "Page Number Position", d.pageNumPos ? itou(d.pageNumPos) : U(""), 45);
                fRow(s, 3, U'2', "New Page Number", pgNumText(d.pageNumStart, d.pageNumFmt), 45);
                fRow(s, 4, U'3', "Center Page Top to Bottom");
                fRow(s, 5, U'4', "Page Length", itou(d.linesPerPage) + U(" lines"), 45);
                fRow(s, 6, U'5', "Top Margin");
                std::u32string hf;
                if (!d.header.empty()) hf += U("Header A");
                if (!d.footer.empty()) hf += (hf.empty() ? U("") : U(", ")) + U("Footer A");
                fRow(s, 7, U'6', "Headers or Footers", hf, 45);
                fRow(s, 8, U'7', "Page Number Column Positions");
                fRow(s, 9, U'8', "Suppress for Current page only", d.hfSkipFirst ? U("Page 1") : U(""), 45);
                fRow(s, 10, U'9', "Conditional End of Page");
                fRow(s, 11, U'A', "Widow/Orphan");
                break;
            }
            case FM_PGPOS: {
                const DocSettings& d = e.doc->set;
                s.text(0, 0, v51 ? "Format: Page Number Position" : "Position of Page Number on Page", C.text);
                s.text(5, 2, "Every Page", C.text);
                s.text(42, 2, "Alternating Pages", C.text);
                auto page = [&](int x, int y, const char* top, const char* bot) {
                    s.box(x, y, 15, 8, C.text, false);
                    for (int i = 0; top[i]; ++i)
                        if (top[i] != ' ') {
                            int n = top[i] - '0';
                            s.put(x + 2 + i, y + 1, (char32_t)top[i], n == d.pageNumPos ? C.block : C.bold);
                        }
                    for (int i = 0; bot[i]; ++i)
                        if (bot[i] != ' ') {
                            int n = bot[i] - '0';
                            s.put(x + 2 + i, y + 6, (char32_t)bot[i], n == d.pageNumPos ? C.block : C.bold);
                        }
                };
                page(5, 3, "1    2    3", "5    6    7");
                page(42, 3, "4          ", "8          ");
                page(60, 3, "          4", "          8");
                s.text(47, 11, "Even", C.text);
                s.text(66, 11, "Odd", C.text);
                for (int i = 1; i <= 8; ++i) {
                    int y = 13 + (i - 1) % 4, x = i <= 4 ? 5 : 42;
                    std::u32string t = itou(i) + U(" - ") + U(pgPosName(i));
                    s.text(x, y, t, i == d.pageNumPos ? C.bold : C.text);
                }
                fRow(s, 18, v51 ? U'9' : U'0', v51 ? "None" : "No page numbers");
                hits.back().hot = v51 ? U'N' : U'0';
                break;
            }
            case FM_HF42: {
                const DocSettings& d = e.doc->set;
                s.text(0, 0, "Headers or Footers", C.text);
                s.text(5, 2, "Type", C.under);
                s.text(45, 2, "Occurrence", C.under);
                fRow(s, 4, U'1', "Header A", d.header.empty() ? U("") : U("Every page: ") + hfText(d.header, 14), 20);
                fRow(s, 5, U'2', "Header B");
                fRow(s, 6, U'3', "Footer A", d.footer.empty() ? U("") : U("Every page: ") + hfText(d.footer, 14), 20);
                fRow(s, 7, U'4', "Footer B");
                const char* occ[] = {"0 - Discontinue", "1 - Every Page", "2 - Odd Pages", "3 - Even Pages", "4 - Edit"};
                for (int i = 0; i < 5; ++i) s.text(45, 4 + i, occ[i], C.text);
                s.text(5, 11, "In a header or footer, Ctrl-B prints the page number (^B).", C.text);
                bottom = "Selection: ";
                break;
            }
            case FM_PGNUM: {
                const DocSettings& d = e.doc->set;
                s.text(0, 0, "Format: Page Numbering", C.text);
                fRow(s, 2, U'1', "~N~ew Page Number", pgNumText(d.pageNumStart, d.pageNumFmt));
                fRow(s, 4, U'2', "Page Number ~S~tyle", U("^B"));
                fRow(s, 6, U'3', "~I~nsert Page Number");
                fRow(s, 8, U'4', "Page Number ~P~osition", U(pgPosName(d.pageNumPos)));
                s.text(5, 11, "In a header or footer, Ctrl-B inserts the page number (^B).", C.text);
                break;
            }
            case FM_SUPPRESS: {
                bool sk = e.doc->set.hfSkipFirst;
                s.text(0, 0, "Format: Suppress (this page only)", C.text);
                s.text(5, 2, "To temporarily turn off multiple items, choose the items below.", C.text);
                fRow(s, 4, U'1', "Suppress ~A~ll Page Numbering, Headers and Footers", yesNo(sk), 60);
                fRow(s, 6, U'2', "Suppress ~H~eaders and Footers", yesNo(sk), 60);
                fRow(s, 8, U'3', "Print Page Number at ~B~ottom Center", U("No"), 60);
                fRow(s, 10, U'4', "Suppress ~P~age Numbering", yesNo(sk), 60);
                s.text(5, 13, "(RetroWrite suppresses the first page only: move to page 1 first.)", C.text);
                break;
            }
            case FM_GENERATE: {
                s.text(0, 0, "Mark Text: Generate", C.text);
                fRow(s, 2, U'1', "~R~emove Redline Markings and Strikeout Text from Document");
                fRow(s, 4, U'2', "~C~ompare Screen and Disk Documents and Add Redline and Strikeout");
                fRow(s, 6, U'3', "~E~xpand Master Document");
                fRow(s, 8, U'4', "C~o~ndense Master Document");
                fRow(s, 10, U'5', "~G~enerate Tables, Indexes, Automatic References, etc.");
                s.text(5, 13, U("Redline / strikeout runs in this document: ") + itou(A.ed().revisionCount()), C.text);
                break;
            }
            case FM_MARK42: {
                s.text(0, 0, "Other Mark Text Options", C.text);
                fRow(s, 2, U'1', "Define Paragraph/Outline Numbering");
                fRow(s, 3, U'2', "Define Table of Contents");
                fRow(s, 4, U'3', "Define List");
                fRow(s, 5, U'4', "Define Index");
                fRow(s, 6, U'5', "Define Table of Authorities");
                fRow(s, 8, U'6', "Remove all Redline Markings and all Strikeout text from document");
                fRow(s, 10, U'7', "Edit Table of Authorities Full Form");
                fRow(s, 11, U'8', "Generate Tables and Index (renumbers the outline)");
                fRow(s, 13, U'9', "Compare Screen and Disk Documents (RetroWrite)");
                break;
            }
            case FM_STYLES: {
                s.text(0, 0, "Styles", C.text);
                s.text(0, 2, "Name", C.text);
                s.text(17, 2, "Type", C.text);
                s.text(29, 2, "Description", C.text);
                int n = (int)e.doc->styles.size();
                styleSel = std::clamp(styleSel, 1, std::max(1, n - 1));
                int rows = s.h - 6, top = std::max(1, styleSel - rows + 1);
                for (int i = top, y = 3; i < n && y < 3 + rows; ++i, ++y) {
                    const StyleDef& sd = e.doc->styles[i];
                    uint8_t a = i == styleSel ? C.block : C.text;
                    s.fill(0, y, s.w, 1, U' ', a);
                    s.text(0, y, sd.name, a, 16);
                    s.text(17, y, "Paired", a);
                    s.text(29, y, styleDesc(sd), a, s.w - 30);
                    if (i == e.styleAt()) s.put(s.w - 1, y, U'*', a);
                }
                bottom = "1 ~O~n; 2 O~f~f; 3 ~C~reate; 4 ~E~dit; 5 ~D~elete; 6 ~S~ave; 7 ~R~etrieve; 8 ~U~pdate: ";
                const char* hk = "OFCEDSRU";
                for (int i = 0; i < 8; ++i) hits.push_back({-1, (char32_t)(U'1' + i), (char32_t)hk[i], 0});
                break;
            }
            case FM_STYLEEDIT: {
                int n = (int)e.doc->styles.size();
                if (styleSel <= 0 || styleSel >= n) { formBack(); return; }
                const StyleDef& sd = e.doc->styles[styleSel];
                s.text(0, 0, "Styles: Edit", C.text);
                fRow(s, 2, U'1', "~N~ame", sd.name, 30);
                fRow(s, 4, U'2', "~T~ype", U("Paired"), 30);
                fRow(s, 6, U'3', "~D~escription", styleDesc(sd), 30);
                std::u32string cd = styleCodes(sd);
                fRow(s, 8, U'4', "~C~odes", cd.empty() ? U("(none)") : cd, 30);
                fRow(s, 10, U'5', "~E~nter", U("HRt"), 30);
                fRow(s, 12, U'6', "~O~utline Level", sd.level ? itou(sd.level) : U("None (body text)"), 30);
                break;
            }
            case FM_PARADEF: {
                s.text(0, 0, v51 ? "Paragraph Number Definition" : "Paragraph Numbering Definition", C.text);
                fRow(s, 2, U'1', "Starting Paragraph Number", U("1"), 50);
                s.text(9, 3, "(in legal style)", C.text);
                s.text(38, 5, "Levels:  1  2  3  4  5  6  7  8", C.text);
                fRow(s, 6, U'2', "Paragraph", U("1. a. i. (1) (a) (i) 1) a)"), 47);
                fRow(s, 7, U'3', "Outline", U("I. A. 1. a. (1) (a) i) a)"), 47);
                fRow(s, 8, U'4', "Legal (1.1.1)", U("1  .1 .1 .1 .1 .1 .1 .1"), 47);
                fRow(s, 9, U'5', "Bullets", U("•  o  -  •  *  +  •  x"), 47);
                fRow(s, 10, U'6', "User-defined");
                s.text(5, 12, "Current Definition", C.text);
                s.text(47, 12, outNum ? "Legal (1. 1.1 1.1.1)" : "None (no numbers)", C.bold);
                fRow(s, 14, U'7', "Attach Previous Level", U("Yes"), 50);
                fRow(s, 16, U'8', "Enter Inserts Paragraph Number", U("Yes"), 50);
                fRow(s, 18, U'9', "Automatically Adjust to Current Level", U("Yes"), 50);
                fRow(s, 20, U'N', "No Numbers (RetroWrite: remove the outline numbers)");
                break;
            }
            case FM_BACKUP: {
                s.text(0, 0, v51 ? "Setup: Backup" : "Backup Options", C.text);
                s.text(5, 2, "Timed backup files are deleted when you exit normally.  If you have a", C.text);
                s.text(5, 3, "power or machine failure, RetroWrite offers the backup file the next", C.text);
                s.text(5, 4, "time it starts.", C.text);
                fRow(s, 6, U'1', "~T~imed Document Backup", yesNo(A.set.backupMinutes > 0), 45);
                fVal(s, 11, 7, "Minutes Between Backups", A.set.backupMinutes > 0 ? itou(A.set.backupMinutes) : U(""), 45);
                s.text(5, 10, "Original backup will save the original document with a .BAK extension", C.text);
                s.text(5, 11, "whenever you replace it during a Save or Exit.", C.text);
                fRow(s, 13, U'2', "~O~riginal Document Backup", yesNo(A.set.keepBak), 45);
                break;
            }
            case FM_DOCMGMT: {
                s.text(0, 0, "Setup: Document Management/Summary", C.text);
                fRow(s, 2, U'1', "~C~reate Summary on Save/Exit", U("No"), 45);
                fRow(s, 4, U'2', "~S~ubject Search Text", U("RE:"), 45);
                fRow(s, 6, U'3', "~L~ong Document Names", U("Yes"), 45);
                fRow(s, 8, U'4', "~D~efault Document Type", U(""), 45);
                std::u32string un = fromW(A.set.userName);
                if ((int)un.size() > s.w - 46) un.resize(std::max(0, s.w - 46));
                fRow(s, 10, U'5', "~A~uthor/Typist (redline, comments)", un, 45);
                break;
            }
            case FM_SETUP42: {
                s.text(0, 0, "Setup", C.text);
                fRow(s, 2, U'1', "Explorer \"Edit with RetroWrite\" Menu", yesNo(A.shellRegistered()), 50);
                fRow(s, 3, U'2', "Replace Notepad", yesNo(A.notepadReplaced()), 50);
                fRow(s, 4, U'3', "Open Files in One Window", yesNo(A.set.singleInstance), 50);
                fRow(s, 5, U'4', "Reopen Last Files at Start", yesNo(A.set.restoreSession), 50);
                fRow(s, 6, U'5', "Watch Files for Changes on Disk", yesNo(A.set.watchFiles), 50);
                fRow(s, 8, U'6', "Backup Options",
                     U("Timed ") + (A.set.backupMinutes > 0 ? itou(A.set.backupMinutes) + U(" min") : U("off")) +
                         U(", Original ") + (A.set.keepBak ? U("on") : U("off")),
                     50);
                fRow(s, 9, U'7', "Spell as You Type", yesNo(A.set.liveSpell), 50);
                std::u32string un = fromW(A.set.userName);
                if ((int)un.size() > s.w - 51) un.resize(std::max(0, s.w - 51));
                fRow(s, 10, U'8', "User Name (Redline, Comments)", un, 50);
                break;
            }
            default: break;
        }
        // bottom line / prompt
        if (pr.type != Prompt::NONE) {
            if (fieldY >= 0 && (pr.type == Prompt::TEXT || pr.type == Prompt::YESNO)) {
                s.fill(fieldX, fieldY, s.w - fieldX, 1, U' ', C.text);
                if (pr.type == Prompt::TEXT) {
                    s.text(fieldX, fieldY, pr.input, C.text, s.w - fieldX);
                    s.curX = fieldX + pr.icur;
                } else {
                    s.text(fieldX, fieldY, pr.yesDefault ? "Yes" : "No", C.text);
                    s.curX = fieldX;
                }
                s.curY = fieldY;
                s.curOn = true;
                s.curBlock = false;
            } else {
                drawStatus(s, s.h - 1);
            }
            return;
        }
        fieldY = -1;
        int x = drawHot(s, 0, s.h - 1, U(bottom.c_str()), C.text);
        char32_t def = f == FM_KBD || f == FM_STYLES ? U'1' : U'0';
        s.put(x, s.h - 1, def, C.text);
        s.curX = x;
        s.curY = s.h - 1;
        s.curOn = true;
        s.curBlock = false;
        if (!msg.empty()) s.text(std::min(x + 3, s.w - 1), s.h - 1, fitMsg(msg, s.w - x - 4), C.bold, s.w - x - 4);
    }

    void formKey(const Key& k) {
        int f = forms.empty() ? -1 : forms.back();
        if (k.vk == FK(7)) {
            formExit();
            if (f == FM_COLDEF) columnsMenu51();  // back to "Columns: 1 On; 2 Off; 3 Define"
            return;
        }
        if (f == FM_STYLES && k.vk == VK_RETURN) { formAction(f, U'1'); eatChar = true; return; }
        if (k.vk == VK_ESCAPE || k.vk == FK(1) || k.vk == VK_RETURN) { formBack(); return; }
        if (k.vk == FK(3) && !k.shift && !k.alt && !k.ctrl) { formExit(); mode = M_HELP; helpPage = 0; return; }
        if (k.vk == VK_UP || k.vk == VK_DOWN) {
            int d = k.vk == VK_UP ? -1 : 1;
            if (f == FM_COLORS) {
                c51 = (c51 + d + kNumSchemes51) % kNumSchemes51;
                A.setOpt(v60 ? "wp60.colors" : "wp51.colors", c51);
            } else if (f == FM_KBD) kbdSel = std::clamp(kbdSel + d, 0, 4);
            else if (f == FM_STYLES) styleSel = std::clamp(styleSel + d, 1, std::max(1, (int)A.ed().doc->styles.size() - 1));
        }
    }

    void formChar(char32_t c) {
        if (forms.empty()) { mode = M_EDIT; return; }
        int f = forms.back();
        char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
        if (f != FM_KBD && (c == U' ' || (c == U'0' && !(f == FM_PGPOS && !v51)))) { formBack(); return; }
        if (f != FM_LOOK)
            for (const Hit& h : hits)
                if (h.hot == u && !(u >= U'0' && u <= U'9')) { u = h.key; break; }
        formAction(f, u);
    }

    void formAction(int f, char32_t u) {
        switch (f) {
            case FM_FORMAT:
                if (u == U'1') pushForm(FM_LINE);
                else if (u == U'2') pushForm(FM_PAGE);
                else if (u == U'3') pushForm(FM_DOC);
                else if (u == U'4') pushForm(FM_OTHER);
                break;
            case FM_LINE:
                switch (u) {
                    case U'1': askYNField(u, hyph, [this](bool y) { hyph = y; }); break;
                    case U'2':
                        askField(u, 0, itou(hzL), [this](const std::u32string& v) {
                            int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                            if (n >= 0 && n <= 100) hzL = n;
                            askField(U'2', 1, itou(hzR), [this](const std::u32string& w) {
                                int m = (int)strtol(toUtf8(w).c_str(), nullptr, 10);
                                if (m >= 0 && m <= 100) hzR = m;
                            });
                            fieldX = 40;
                        });
                        break;
                    case U'3':
                        menu51("Justification: 1 ~L~eft; 2 ~C~enter; 3 ~R~ight; 4 ~F~ull: 0", [this](char32_t c) {
                            static const uint8_t al[] = {AL_LEFT, AL_CENTER, AL_RIGHT, AL_JUSTIFY};
                            if (c >= U'1' && c <= U'4') justify51(al[c - U'1']);
                        });
                        break;
                    case U'4':
                        menu51("1 ~F~ixed; 2 ~A~uto: 0", [this](char32_t c) { if (c == U'1') na("Fixed line height"); });
                        break;
                    case U'5': askYNField(u, false, [this](bool y) { if (y) na("Line Numbering"); }); break;
                    case U'6':
                        askField(u, 0, U("1"), [this](const std::u32string& v) {
                            if (strtod(toUtf8(v).c_str(), nullptr) != 1.0) na("Line spacing other than 1");
                        });
                        break;
                    case U'7':
                        askField(u, 0, measH(leftIn()), [this](const std::u32string& l) {
                            double L;
                            if (!parseMeas(l, unitE, true, L)) L = leftIn();
                            askField(U'7', 1, measH(rightIn()), [this, L](const std::u32string& r) {
                                double R;
                                if (!parseMeas(r, unitE, true, R)) R = rightIn();
                                int ml = (int)(L * 10 + 0.5), mr = 85 - (int)(R * 10 + 0.5) - 1;
                                Editor& e = E();
                                if (ml >= 0 && mr > ml + 10 && mr < 250) {
                                    if (ml != e.doc->set.marginL || mr != e.doc->set.marginR) {
                                        e.doc->pushUndo(e.cur);
                                        e.doc->set.marginL = ml;
                                        e.doc->set.marginR = mr;
                                        e.doc->touch();
                                    }
                                } else say("ERROR: Invalid margins");
                            });
                        });
                        break;
                    case U'8': openTabs(true); break;
                    case U'9': askYNField(u, widow, [this](bool y) { widow = y; }); break;
                    default: break;
                }
                break;
            case FM_PAGE:
                switch (u) {
                    case U'1': askYNField(u, centerPage, [this](bool y) { centerPage = y; }); break;
                    case U'2': naMenu("1 ~O~dd; 2 ~E~ven: 0", "Force Odd/Even Page"); break;
                    case U'3': case U'4': {
                        bool foot = u == U'4';
                        menu51(foot ? "1 Footer ~A~; 2 Footer ~B~: 0" : "1 Header ~A~; 2 Header ~B~: 0", [this, foot](char32_t c) {
                            if (c == U'1') hfOccurrence(foot);
                            else if (c == U'2') na(foot ? "Footer B (use Footer A)" : "Header B (use Header A)");
                        });
                        break;
                    }
                    case U'5':
                        askField(u, 0, measV(topIn), [this](const std::u32string& t) {
                            double T;
                            if (!parseMeas(t, unitE, false, T)) T = topIn;
                            askField(U'5', 1, measV(bottomIn()), [this, T](const std::u32string& b) {
                                double B;
                                if (!parseMeas(b, unitE, false, B)) B = bottomIn();
                                int lines = (int)((11.0 - T - B) * 6 + 0.5);
                                if (T < 0 || B < 0 || lines < 10 || lines > 200) { say("ERROR: Invalid margins"); return; }
                                topIn = T;
                                Editor& e = E();
                                if (lines != e.doc->set.linesPerPage) {
                                    e.doc->pushUndo(e.cur);
                                    e.doc->set.linesPerPage = lines;
                                    e.doc->touch();
                                }
                            });
                        });
                        break;
                    case U'6': pushForm(FM_PGNUM); break;
                    case U'7': na("Paper Size/Type"); break;
                    case U'8': pushForm(FM_SUPPRESS); break;
                    default: break;
                }
                break;
            case FM_DOC:
                if (u == U'5') pushForm(FM_SUMMARY);
                else if (u >= U'1' && u <= U'4') na("This document setting");
                break;
            case FM_OTHER:
                if (u >= U'1' && u <= U'9') na("This format option");
                break;
            case FM_PRINT: printAction(u); break;
            case FM_CTLPRN:
                if (u >= U'1' && u <= U'5') say("Use the Windows print queue to control print jobs");
                break;
            case FM_SETUP: {
                static const int to[] = {FM_MOUSE, FM_DISPLAY, FM_ENV, FM_INIT, FM_KBD, FM_LOC, FM_RW};
                if (u >= U'1' && u <= U'7') pushForm(to[u - U'1']);
                break;
            }
            case FM_MOUSE:
                if (u >= U'1' && u <= U'7') say("The mouse is set up in Windows Settings");
                break;
            case FM_DISPLAY:
                switch (u) {
                    case U'1': pushForm(FM_COLORS); break;
                    case U'2': say("RetroWrite always uses a VGA text screen"); break;
                    case U'3':
                        menu51("Text Screen: 1 ~8~0x25 On/Off; 2 9-~D~ot/8-Dot Font; 3 ~F~ull Screen: 0", [this](char32_t c) {
                            if (c == U'1') A.setFixed80(!A.set.fixed80);
                            else if (c == U'2') A.setFont9(!A.set.nineDot);
                            else if (c == U'3') A.toggleFullscreen();
                        });
                        break;
                    case U'4': pushForm(FM_MENUOPT); break;
                    case U'5': pushForm(FM_VIEWOPT); break;
                    case U'6': pushForm(FM_EDITSCR); break;
                    default: break;
                }
                break;
            case FM_COLORS:
                if (u >= U'1' && u < (char32_t)(U'1' + kNumSchemes51)) {
                    c51 = (int)(u - U'1');
                    A.setOpt(v60 ? "wp60.colors" : "wp51.colors", c51);
                }
                break;
            case FM_MENUOPT:
                switch (u) {
                    case U'1':
                        menu51("Menu Letter: 1 ~B~old; 2 ~U~nderline; 3 ~N~ormal: 0", [this](char32_t c) {
                            if (c >= U'1' && c <= U'3') {
                                letterAttr = (int)(c - U'1');
                                A.setOpt("wp51.letters", letterAttr);
                            }
                        });
                        break;
                    case U'2': case U'3': say("Menu colors come with the color scheme (Display, Colors)"); break;
                    case U'4': na("Alt key alone"); break;
                    case U'5':
                        askYNField(u, barSep, [this](bool y) { barSep = y; A.setOpt("wp51.menuSep", y); });
                        break;
                    case U'6':
                        askYNField(u, barAlways, [this](bool y) { barAlways = y; A.setOpt("wp51.menuBar", y); });
                        break;
                    default: break;
                }
                break;
            case FM_VIEWOPT:
                if (u >= U'1' && u <= U'3') say("View Document uses your PDF viewer");
                break;
            case FM_EDITSCR:
                switch (u) {
                    case U'3':
                        askYNField(u, fnStatus, [this](bool y) { fnStatus = y; A.setOpt("wp51.fnStatus", y); });
                        break;
                    case U'4':
                        askField(u, 0, std::u32string(1, hrtChar), [this](const std::u32string& v) {
                            hrtChar = v.empty() ? U' ' : v[0];
                            A.setOpt("wp51.hrt", (int)hrtChar);
                        });
                        break;
                    case U'6':
                        askField(u, 0, itou(revealSize), [this](const std::u32string& v) {
                            int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                            if (n >= 1 && n <= std::max(1, lastH - 6)) {
                                revealSize = n;
                                A.setOpt("wp51.reveal", n);
                            } else say("ERROR: Invalid window size");
                        });
                        break;
                    case U'2':
                        askYNField(u, showComments, [this](bool y) {
                            showComments = y;
                            A.setOpt("wp.comments", y);
                        });
                        break;
                    case U'1': case U'5': case U'7': say("Always on in RetroWrite"); break;
                    default: break;
                }
                break;
            case FM_ENV:
                switch (u) {
                    case U'3':
                        A.set.blink = !A.set.blink;
                        A.saveSettings();
                        break;
                    case U'7': pushForm(FM_UNITS); break;
                    case U'8':
                        askYNField(u, altKbd, [this](bool y) { altKbd = y; A.setOpt("wp51.altKbd", y); });
                        break;
                    case U'1': pushForm(FM_BACKUP); break;
                    case U'2': na("Beep Options"); break;
                    case U'4': pushForm(FM_DOCMGMT); break;
                    case U'9':
                        askYNField(u, A.set.liveSpell, [this](bool y) {
                            A.set.liveSpell = y;
                            A.saveSettings();
                        });
                        break;
                    case U'5': case U'6': na("Hyphenation"); break;
                    default: break;
                }
                break;
            case FM_UNITS:
                if (u == U'1' || u == U'2') {
                    bool st = u == U'2';
                    askField(u, st ? 0 : 1, unitName(st ? unitS : unitE), [this, st](const std::u32string& v) {
                        if (v.empty()) return;
                        char ch = (char)tolower((int)v[0]);
                        if (!strchr("\"icpwu", ch)) { say("ERROR: Invalid unit"); return; }
                        if (st) { unitS = ch; A.setOpt("wp51.unitsStatus", ch); }
                        else { unitE = ch; A.setOpt("wp51.unitsEntry", ch); }
                    });
                }
                break;
            case FM_INIT:
                switch (u) {
                    case U'2': pushForm(FM_DATEFMT); break;
                    case U'6':
                        askField(u, 0, itou(repeatN), [this](const std::u32string& v) {
                            int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                            if (n >= 1 && n <= 9999) { repeatN = n; A.setOpt("wp51.repeat", n); }
                        });
                        break;
                    case U'1': case U'3': case U'4': case U'5': case U'7': case U'8': na("This initial setting"); break;
                    default: break;
                }
                break;
            case FM_KBD:
                if (u == U'1' || u == U' ') {
                    if (kbdSel == 0) { altKbd = true; A.setOpt("wp51.altKbd", 1); say("Keyboard: ALTRNAT"); }
                    else say("Only the ALTRNAT keyboard is available in RetroWrite");
                } else if (u == U'6') {
                    altKbd = false;
                    A.setOpt("wp51.altKbd", 0);
                    say("Keyboard: ORIGINAL");
                } else if (u == U'0') formBack();
                else if ((u >= U'2' && u <= U'8') || u == U'N') na("Keyboard editing");
                break;
            case FM_LOC:
                if (u == U'7') {
                    askField(u, 0, fromW(A.cwd()), [this](const std::u32string& v) {
                        std::wstring w = A.fullPath(toW(v));
                        if (!isDir(w)) { say("ERROR: Invalid drive/path specification"); return; }
                        A.setCwd(w);
                    });
                } else if (u >= U'1' && u <= U'6') say("RetroWrite keeps these files with Windows");
                break;
            case FM_RW:
                switch (u) {
                    case U'1': {
                        bool on = !A.shellRegistered();
                        if (!A.shellRegister(on)) say("ERROR: Couldn't change the Explorer menu");
                        break;
                    }
                    case U'2': {
                        bool on = !A.notepadReplaced();
                        if (!A.notepadReplace(on)) say("ERROR: Not changed (needs administrator approval)");
                        break;
                    }
                    case U'3': A.set.singleInstance = !A.set.singleInstance; A.saveSettings(); break;
                    case U'4': A.set.restoreSession = !A.set.restoreSession; A.saveSettings(); break;
                    case U'5': A.set.watchFiles = !A.set.watchFiles; A.saveSettings(); break;
                    case U'6': A.set.blink = !A.set.blink; A.saveSettings(); break;
                    case U'7': A.toggleFullscreen(); break;
                    case U'8': pushForm(FM_LOOK); break;
                    default: break;
                }
                break;
            case FM_PAGE42: {
                Editor& e = A.ed();
                switch (u) {
                    case U'1': pushForm(FM_PGPOS); break;
                    case U'2':
                        ask("New Page #: ", itou(e.doc->set.pageNumStart), [this](const std::u32string& v) {
                            int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                            if (n < 1 || n > 9999) { say("ERROR: Invalid page number"); return; }
                            menu("Numbering Style: 1 Arabic; 2 Roman: ", [this, n](char32_t c) {
                                if (c == U'1' || c == U'2') {
                                    const DocSettings& d = A.ed().doc->set;
                                    A.ed().setPageNumbers(d.pageNumPos, n, c == U'2' ? 1 : 0);
                                }
                            });
                        });
                        break;
                    case U'4':
                        ask("Single Spaced Text Lines = ", itou(e.doc->set.linesPerPage), [this](const std::u32string& v) {
                            int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                            Editor& e = A.ed();
                            if (n >= 10 && n <= 200 && n != e.doc->set.linesPerPage) {
                                e.doc->pushUndo(e.cur);
                                e.doc->set.linesPerPage = n;
                                e.doc->touch();
                            }
                        });
                        break;
                    case U'6': pushForm(FM_HF42); break;
                    case U'8': suppressFirst(); break;
                    case U'3': case U'5': case U'7': case U'9': case U'A': say("Not available"); break;
                    default: break;
                }
                break;
            }
            case FM_PGPOS: {
                Editor& e = A.ed();
                int pos = -1;
                if (u >= U'1' && u <= U'8') pos = (int)(u - U'0');
                else if (u == (v51 ? U'9' : U'0') || (v51 && u == U'N')) pos = 0;
                if (pos < 0) break;
                const DocSettings& d = e.doc->set;
                e.setPageNumbers(pos, d.pageNumStart, d.pageNumFmt);
                formBack();
                break;
            }
            case FM_HF42:
                if (u == U'1' || u == U'3') hfOccurrence(u == U'3');
                else if (u == U'2' || u == U'4') say("ERROR: Header B and Footer B are not available - use A");
                break;
            case FM_PGNUM: {
                Editor& e = A.ed();
                switch (u) {
                    case U'1':
                        askField(u, 0, pgNumText(e.doc->set.pageNumStart, e.doc->set.pageNumFmt),
                                 [this](const std::u32string& v) { newPageNumber(v); });
                        break;
                    case U'2': na("Page Number Style (always ^B)"); break;
                    case U'3': na("Insert Page Number in the text (use Ctrl-B in a header or footer)"); break;
                    case U'4': pushForm(FM_PGPOS); break;
                    default: break;
                }
                break;
            }
            case FM_SUPPRESS:
                if (u == U'1' || u == U'2' || u == U'4') {
                    suppressFirst();
                    if (pr.type == Prompt::YESNO) {  // the answer goes on the chosen line
                        for (const Hit& h : hits)
                            if (h.key == u) fieldY = h.y;
                    }
                } else if (u == U'3') na("Page number at bottom center for one page");
                break;
            case FM_GENERATE:
                switch (u) {
                    case U'1': removeRedline(); break;
                    case U'2': compareDisk(); break;
                    case U'3': case U'4': na("Master documents"); break;
                    case U'5':
                        askYN(U("Existing tables, lists, and indexes will be replaced.  Continue? (Y/N)"), true, [this](bool y) {
                            if (!y) return;
                            formExit();
                            int n = outNum ? A.ed().renumberHeadings(true) : 0;
                            msg = U("Generation complete") + (n ? U(" (") + itou(n) + U(" paragraph numbers)") : U(""));
                        });
                        break;
                    default: break;
                }
                break;
            case FM_MARK42:
                switch (u) {
                    case U'1': pushForm(FM_PARADEF); break;
                    case U'6': removeRedline(); break;
                    case U'8': {
                        int n = outNum ? A.ed().renumberHeadings(true) : 0;
                        formExit();
                        msg = U("Generation complete") + (n ? U(" (") + itou(n) + U(" paragraph numbers)") : U(""));
                        break;
                    }
                    case U'9': compareDisk(); break;
                    case U'2': case U'3': case U'4': case U'5': case U'7': say("Not available"); break;
                    default: break;
                }
                break;
            case FM_STYLES: {
                Editor& e = A.ed();
                int n = (int)e.doc->styles.size();
                switch (u) {
                    case U'1':
                        if (styleSel > 0 && styleSel < n) {
                            formExit();
                            e.setStyle(styleSel);
                            if (blockOn()) e.endSel();
                        }
                        break;
                    case U'2':
                        formExit();
                        e.setStyle(STY_NORMAL);
                        if (blockOn()) e.endSel();
                        break;
                    case U'3':
                        ask("Style name: ", U(""), [this](const std::u32string& v) {
                            if (v.empty()) return;
                            Editor& e = A.ed();
                            int i = e.doc->findStyle(v);
                            if (i < 0) {
                                StyleDef sd;
                                sd.name = v;
                                i = e.doc->addStyle(sd);
                                if (i <= 0) { say("ERROR: Too many styles"); return; }
                                e.doc->dirty = true;
                            }
                            styleSel = i;
                            pushForm(FM_STYLEEDIT);
                        });
                        break;
                    case U'4': if (styleSel > 0 && styleSel < n) pushForm(FM_STYLEEDIT); break;
                    case U'5': na("Deleting a style"); break;
                    case U'6': case U'7': na("Style files (styles are saved with the document)"); break;
                    case U'8': na("Update"); break;
                    default: break;
                }
                break;
            }
            case FM_STYLEEDIT: {
                Editor& e = A.ed();
                if (styleSel <= 0 || styleSel >= (int)e.doc->styles.size()) break;
                switch (u) {
                    case U'1':
                        if (styleSel < STY_BUILTIN) { say("ERROR: The built-in styles keep their names"); break; }
                        askField(u, 0, e.doc->styles[styleSel].name, [this](const std::u32string& v) {
                            Editor& e = A.ed();
                            if (v.empty()) return;
                            int other = e.doc->findStyle(v);
                            if (other >= 0 && other != styleSel) { say("ERROR: Style already exists"); return; }
                            e.doc->styles[styleSel].name = v;
                            e.doc->dirty = true;
                            ++e.doc->version;
                        });
                        break;
                    case U'2': na("Open styles (RetroWrite styles are paired)"); break;
                    case U'3': say("The description follows the codes"); break;
                    case U'4': styleCodesMenu(); break;
                    case U'5': na("Enter key action"); break;
                    case U'6':
                        askField(u, 0, itou(e.doc->styles[styleSel].level), [this](const std::u32string& v) {
                            int lv = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                            if (lv < 0 || lv > 9) { say("ERROR: Invalid level"); return; }
                            A.ed().doc->styles[styleSel].level = (uint8_t)lv;
                            styleChanged(styleSel);
                        });
                        break;
                    default: break;
                }
                break;
            }
            case FM_PARADEF:
                switch (u) {
                    case U'4':
                        outNum = true;
                        A.ed().renumberHeadings(true);
                        msg = U("Paragraph numbering: Legal (1. 1.1 1.1.1)");
                        break;
                    case U'N':
                        outNum = false;
                        A.ed().renumberHeadings(false);
                        msg = U("Paragraph numbers removed");
                        break;
                    case U'2': case U'3': case U'5': case U'6':
                        if (v51) na("This numbering style (RetroWrite numbers outlines in legal style)");
                        else say("Not available - RetroWrite numbers outlines in legal style (4)");
                        break;
                    case U'1': case U'7': case U'8': case U'9': say("Always on in RetroWrite"); break;
                    default: break;
                }
                break;
            case FM_BACKUP:
                if (u == U'1') {
                    askYNField(u, A.set.backupMinutes > 0, [this](bool y) {
                        if (!y) {
                            A.set.backupMinutes = 0;
                            A.saveSettings();
                            return;
                        }
                        askField(U'1', 1, itou(A.set.backupMinutes > 0 ? A.set.backupMinutes : 10), [this](const std::u32string& v) {
                            int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                            if (n < 1 || n > 999) { say("ERROR: Invalid entry"); return; }
                            A.set.backupMinutes = n;
                            A.saveSettings();
                        });
                    });
                } else if (u == U'2') {
                    askYNField(u, A.set.keepBak, [this](bool y) {
                        A.set.keepBak = y;
                        A.saveSettings();
                    });
                }
                break;
            case FM_DOCMGMT:
                if (u == U'5') {
                    askField(u, 0, fromW(A.set.userName), [this](const std::u32string& v) {
                        if (v.empty()) return;
                        A.set.userName = toW(v);
                        A.saveSettings();
                    });
                } else if (u >= U'1' && u <= U'4') na("This document management option");
                break;
            case FM_SETUP42:
                switch (u) {
                    case U'1': {
                        bool on = !A.shellRegistered();
                        if (!A.shellRegister(on)) say("ERROR: Couldn't change the Explorer menu");
                        break;
                    }
                    case U'2': {
                        bool on = !A.notepadReplaced();
                        if (!A.notepadReplace(on)) say("ERROR: Not changed (needs administrator approval)");
                        break;
                    }
                    case U'3': A.set.singleInstance = !A.set.singleInstance; A.saveSettings(); break;
                    case U'4': A.set.restoreSession = !A.set.restoreSession; A.saveSettings(); break;
                    case U'5': A.set.watchFiles = !A.set.watchFiles; A.saveSettings(); break;
                    case U'6': pushForm(FM_BACKUP); break;
                    case U'7': A.set.liveSpell = !A.set.liveSpell; A.saveSettings(); break;
                    case U'8':
                        askField(u, 0, fromW(A.set.userName), [this](const std::u32string& v) {
                            if (v.empty()) return;
                            A.set.userName = toW(v);
                            A.saveSettings();
                        });
                        break;
                    default: break;
                }
                break;
            case FM_LOOK: {
                int i = (u >= U'1' && u <= U'9') ? (int)(u - U'1') : (u >= U'A' && u <= U'Z') ? 9 + (int)(u - U'A') : -1;
                if (i >= 0 && i < TH_COUNT && i != A.set.theme) {
                    A.switchTheme(i);  // destroys this theme: nothing may follow
                    return;
                }
                break;
            }
            case FM_SUMMARY:
                if (u >= U'1' && u <= U'7') na("Editing the document summary");
                break;
            case FM_COLDEF:
                switch (u) {
                    case U'1':
                        menu51("Column Type: 1 ~N~ewspaper; 2 ~B~alanced Newspaper; 3 ~P~arallel; 4 Parallel with Block Protect: 0",
                               [this](char32_t c) {
                                   if (c >= U'2' && c <= U'4') na("This column type");
                               });
                        break;
                    case U'2':
                        askField(u, 0, itou(colDefN), [this](const std::u32string& v) {
                            int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                            if (n < 2 || n > 24) { say("ERROR: Invalid entry"); return; }
                            if (n > 9) say("RetroWrite shows at most 9 columns");
                            colDefN = std::min(n, 9);
                        });
                        break;
                    case U'3': na("Changing the distance between columns"); break;
                    case U'4': na("Column margins"); break;
                    default: break;
                }
                break;
            default: break;
        }
    }

    // ------------------------------------------------------------ mouse
    void mouse51(int x, int y, MouseEv ev) {
        if (mode == M_FORM) {
            if (pr.type != Prompt::NONE) {
                if (ev == ME_RDOWN) cancelPrompt();
                return;
            }
            if (ev == ME_RDOWN) { formBack(); return; }
            if (ev == ME_DOWN)
                for (const Hit& h : hits)
                    if (h.y == y && x < s_w()) { formChar(h.key); return; }
            return;
        }
        if (mode == M_HELP) { if (ev == ME_DOWN || ev == ME_RDOWN) { helpPage = 0; mode = M_EDIT; } return; }
        if (mode == M_LOOK) { if (ev == ME_DOWN || ev == ME_RDOWN) mode = M_LIST; return; }
        if (mode == M_GSTATS) { if (ev == ME_DOWN || ev == ME_RDOWN) gstatsDone(); return; }
        if (mode == M_LIST && pr.type == Prompt::NONE) {
            if (ev == ME_RDOWN) { mode = M_EDIT; return; }
            int cols = listCols(), cw = lastW / cols;
            if ((ev == ME_DOWN || ev == ME_DBL) && y >= 4 && y < lastH - 3) {
                int idx = (listTop + (y - 4)) * cols + std::min(cols - 1, x / std::max(1, cw));
                if (idx >= 0 && idx < (int)entries.size()) {
                    listSel = idx;
                    if (ev == ME_DBL) listAction(entries[idx].dir ? U'6' : U'1');
                }
            }
            return;
        }
        if (pr.type != Prompt::NONE) {
            if (ev == ME_RDOWN) cancelPrompt();
            return;
        }
        if (mode != M_EDIT) return;
        if (ev == ME_RDOWN) {
            if (barOn) closeBar();
            else openBar();
            return;
        }
        if (barOn) {
            if (ev != ME_DOWN && ev != ME_MOVE && ev != ME_UP) return;
            if (mOpen >= 0 && mSub >= 0) {
                int sx, sy, sw, sh;
                subRect(sx, sy, sw, sh);
                if (x > sx && x < sx + sw - 1 && y > sy && y < sy + sh - 1) {
                    int i = y - sy - 1;
                    if (subs51()[mSub].items[i].text) {
                        mSubSel = i;
                        if (ev == ME_UP) activate(true, i);
                    }
                    return;
                }
            }
            if (mOpen >= 0) {
                int mx, my, mw, mh;
                pullRect(bar51()[mOpen], barX(mOpen) - 1, 1, mx, my, mw, mh);
                if (x > mx && x < mx + mw - 1 && y > my && y < my + mh - 1) {
                    int i = y - my - 1;
                    const PItem& it = bar51()[mOpen].items[i];
                    if (!it.text) return;
                    if (mSel != i) mSub = -1;
                    mSel = i;
                    if (it.sub >= 0) { if (ev == ME_DOWN && mSub < 0) activate(false, i); }
                    else if (ev == ME_UP) activate(false, i);
                    return;
                }
            }
            if (y == 0) {
                int i = barAt(x);
                if (i >= 0 && (ev == ME_DOWN || (ev == ME_MOVE && mOpen != i))) openMenu(i);
                else if (i < 0 && ev == ME_DOWN) closeBar();
                return;
            }
            if (ev == ME_DOWN) closeBar();
            return;
        }
        int y0 = barRows();
        if (y < y0) {
            if (ev == ME_DOWN) {
                int i = barAt(x);
                openBar();
                if (i >= 0) openMenu(i);
            }
            return;
        }
        int textRows = reveal ? std::max(2, lastH - 2 - y0 - revealSize) : lastH - 1 - y0;
        y -= y0;
        if (y >= textRows) return;
        Editor& e = E();
        if (ev == ME_DOWN || (ev == ME_MOVE && dragging)) {
            e.ensureLayout();
            Pos p = e.lay.posAt(*e.doc, e.top + y, x + e.leftCol);
            if (ev == ME_DOWN) {
                if (e.selOn && e.selSticky) e.endSel();
                e.moveTo(p, false);
                dragging = true;
            } else {
                if (!e.selOn) e.startSel(true);
                e.moveTo(p, true);
            }
        } else if (ev == ME_UP) {
            dragging = false;
        } else if (ev == ME_DBL) {
            e.wordLeft(false);
        }
    }
    int s_w() const { return lastW; }

    // ------------------------------------------------------------ help (5.1)
    void drawHelp51(Screen& s) {
        const Scheme& C = sch();
        s.clear(C.text);
        if (helpPage == 1) { drawTemplate51(s); return; }
        s.text(0, 0, "Help", C.text);
        s.text(s.w - 16, 0, "WP 5.1 11/06/89", C.text);
        if (helpPage == 2) {
            std::string h = std::string("Features [") + (char)helpLetter + "]";
            s.text(0, 2, h.c_str(), C.under);
            s.text(34, 2, "WordPerfect Key", C.under);
            s.text(58, 2, "Keystrokes", C.under);
            int y = 3;
            for (const Feature51& f : kFeatures51) {
                if (toupper((unsigned char)f.name[0]) != (int)helpLetter) continue;
                s.text(0, y, f.name, C.text, 33);
                s.text(34, y, f.key, C.text);
                s.text(58, y, f.keys, C.text);
                if (++y >= s.h - 2) break;
            }
            if (y == 3) s.text(0, y, "(none)", C.text);
            s.text(0, s.h - 2, "Type a letter for more features, or press a function key for a description.", C.text);
            s.text(0, s.h - 1, "Selection: 0", C.text);
            s.text(s.w - 27, s.h - 1, "(Press ENTER to exit Help)", C.text);
            return;
        }
        if (helpPage == 3) {
            int n = helpKeyN;
            const FKey& f = kTemplate51[n - 1];
            const char* names[4] = {f.plain, f.shift, f.alt, f.ctrl};
            const char* mods[4] = {"", "Shft-", "Alt-", "Ctrl-"};
            int y = 2;
            for (int i = 0; i < 4; ++i) {
                if (!*names[i]) continue;
                std::string line = std::string(mods[i]) + "F" + std::to_string(n);
                s.text(0, y, names[i], C.bold);
                s.text(18, y, line.c_str(), C.text);
                s.text(5, y + 1, keyBlurb51(n, i), C.text, s.w - 6);
                y += 3;
            }
            s.text(0, s.h - 1, "Selection: 0", C.text);
            s.text(s.w - 27, s.h - 1, "(Press ENTER to exit Help)", C.text);
            return;
        }
        const char* lines[] = {
            "Press any letter to get an alphabetical list of features.",
            "",
            "     The list will include the features that start with that letter,",
            "     along with the name of the key where the feature can be found.",
            "     You can then press that key to get a description of how it works.",
            "",
            "Press any function key to get information about the use of the key.",
            "",
            "     Some keys may invoke several different features.  You will see",
            "     a menu on the screen that will explain which key to press next.",
            "",
            "Press HELP again to display the template for your keyboard.",
            "",
            "Press Alt-= (or click the right mouse button) for the pull-down menus.",
            "",
            "Files: F10 saves .docx, .rtf, .txt or .pdf by the extension you type.",
            "",
            "Headers/page numbers: Shft-F8, 2.  Styles: Alt-F8.  Outline: Shft-F5, 4.",
            "Merge: Ctrl-F9, 1 (codes: Shft-F9, F9).  Macros: Ctrl-F10, Alt-F10.",
        };
        int y = 2;
        for (const char* l : lines) s.text(0, y++, l, C.text);
        s.text(0, s.h - 3, "License #: RetroWrite", C.text);
        s.text(0, s.h - 1, "Selection: 0", C.text);
        s.text(s.w - 27, s.h - 1, "(Press ENTER to exit Help)", C.text);
        s.curOn = true;
        s.curX = 11;
        s.curY = s.h - 1;
    }
    const char* keyBlurb51(int n, int m) {
        static const char* b[12][4] = {
            {"Cancels a prompt or menu; with nothing to cancel, restores deleted text (Undelete).",
             "Setup: mouse, display, environment (backup, spell as you type, author), units.",
             "Thesaurus: synonyms and antonyms for the word at the cursor.",
             "Shell: go to DOS (minimize) or run a DOS command."},
            {"Searches forward for text; Up/Down arrow changes the direction.", "Searches backward for text.",
             "Replaces text, with or without confirmation.",
             "Spell: checks a word, page or document; 6 counts words; 7 grammar."},
            {"Help: this screen.  Press F3 twice for the keyboard template.",
             "Switches between Doc 1 and Doc 2.  With Block on: converts case.",
             "Reveal Codes: shows the hidden codes in a window at the bottom.",
             "Screen: rewrite the screen, window, line draw."},
            {"Indents the paragraph one tab stop.", "Indents both sides of the paragraph.",
             "Block on/off.", "Move: cut, copy, delete or append a sentence, paragraph, page or block."},
            {"List Files: retrieve, delete, move/rename, print, look, copy, find.",
             "Date/Outline: date text/code/format; 4 outline, 5 paragraph number, 6 define.",
             "Mark Text: 5 define numbering, 6 generate (remove redline, compare), 7 track changes.",
             "Text In/Out: DOS text, Save As generic text, RTF, DOCX or PDF; 4 comments."},
            {"Bold on/off, or bolds the block.", "Centers the line.", "Aligns text flush right.", "Tab Align."},
            {"Exit: saves the document, then clears the screen or exits WordPerfect.",
             "Print: full document, page, multiple pages, view document, select printer.",
             "Columns/Table: text columns on/off/define, create and edit tables.",
             "Footnote: create or edit a footnote."},
            {"Underline on/off, or underlines the block.",
             "Format: line, page (headers, footers, page numbering), document and other settings.",
             "Style: create, edit and turn on paragraph styles (Heading 1-4, Title, your own).",
             "Font: size, appearance (bold, underline, italics, redline, strikeout), normal."},
            {"End Field: ends a field in a secondary merge file ({END FIELD}).",
             "Merge Codes: field, end record, input, page off, next record, more.", "Graphics.",
             "Merge/Sort: 1 merges a primary and a secondary file into a new document; 2 sorts."},
            {"Saves the document (.docx, .rtf, .txt or .pdf).", "Retrieves a document.",
             "Macro: runs a macro by name (Alt-letter runs ALTx; Esc n repeats).",
             "Macro Define: records keystrokes; press Ctrl-F10 again to end."},
            {"Reveal Codes.", "-", "-", "-"},
            {"Block on/off.", "-", "-", "-"},
        };
        return b[n - 1][m];
    }
    void drawTemplate51(Screen& s) {
        const Scheme& C = sch();
        s.clear(C.text);
        s.text(0, 0, "Template - IBM Enhanced Keyboard", C.text);
        const uint8_t card = AT(BLACK, LIGHTGRAY);
        const uint8_t cC = AT(RED, LIGHTGRAY), cS = AT(GREEN, LIGHTGRAY), cA = AT(BLUE, LIGHTGRAY),
                      cP = AT(BLACK, LIGHTGRAY);
        int cw = std::min(18, (s.w - 4) / 4);
        int x0 = (s.w - cw * 4) / 2;
        for (int row = 0; row < 3; ++row) {
            int y0 = 2 + row * 7;
            s.fill(x0 - 1, y0, cw * 4 + 2, 6, U' ', card);
            for (int k = 0; k < 4; ++k) {
                int n = row * 4 + k + 1;
                int x = x0 + k * cw;
                const FKey& f = kTemplate51[n - 1];
                std::string title = "F" + std::to_string(n);
                s.text(x + (cw - (int)title.size()) / 2, y0, title.c_str(), AT(WHITE, DARKGRAY));
                s.text(x + 1, y0 + 1, f.ctrl, cC, cw - 1);
                s.text(x + 1, y0 + 2, f.shift, cS, cw - 1);
                s.text(x + 1, y0 + 3, f.alt, cA, cw - 1);
                s.text(x + 1, y0 + 4, f.plain, cP, cw - 1);
                if (k) for (int j = 0; j < 6; ++j) s.put(x, y0 + j, 0x2502, card);
            }
        }
        int y = 23;
        uint8_t bg = C.text >> 4;
        s.text(x0, y, "Ctrl", AT(LIGHTRED, bg));
        s.text(x0 + 6, y, "Shift", AT(LIGHTGREEN, bg));
        s.text(x0 + 13, y, "Alt", AT(LIGHTCYAN, bg));
        s.text(x0 + 18, y, "Key alone", AT(WHITE, bg));
        s.text(x0 + 30, y, "Alt-= Menu Bar   Esc Repeat", C.text);
        s.text(0, s.h - 1, "Press any key to continue.", C.text);
    }

    // ------------------------------------------------------------ list files (5.1)
    static std::u32string shortName(const std::wstring& name, bool dir) {
        std::wstring base = name, ext;
        size_t dot = name.rfind(L'.');
        if (dot != std::wstring::npos && dot > 0) {
            base = name.substr(0, dot);
            ext = name.substr(dot + 1);
        }
        std::u32string b = upper(base), x = upper(ext);
        if (b.size() > 8) b = b.substr(0, 7) + U("~");
        if (x.size() > 3) x = x.substr(0, 3);
        (void)dir;
        return padTo(b, 8) + U(".") + padTo(x, 3);
    }
    void drawList51(Screen& s) {
        const Scheme& C = sch();
        s.clear(C.text);
        std::u32string now = fromW(A.dateTime(true, true));
        s.text(1, 0, now, C.text, 28);
        std::wstring shown = listDirPath;
        if (!shown.empty() && shown.back() != L'\\') shown += L'\\';
        shown += listPat;
        std::u32string dirLine = U("Directory ") + upper(shown);
        s.text(std::max(30, (s.w - (int)dirLine.size()) / 2), 0, dirLine, C.text, s.w - 30);
        Editor& e = E();
        unsigned long long docSize = 0, used = 0;
        int files = 0;
        for (auto& P : e.doc->paras) docSize += P.t.size() + 2;
        for (auto& d : entries)
            if (!d.dir) { used += d.size; ++files; }
        s.text(1, 1, U("Document size: ") + padTo(std::u32string(std::max(0, 9 - (int)commas(docSize).size()), U' ') + commas(docSize), 9), C.text);
        int fx = 27 + s.text(27, 1, U("Free: ") + commas(freeSpace(listDirPath)), C.text) + 3;
        fx = std::max(fx, 48);
        std::u32string uf = U("Used: ") + commas(used) + U("   Files: ") + itou(files);
        if (fx + (int)uf.size() <= s.w) s.text(fx, 1, uf, C.text);
        int top = 3, bottom = s.h - 3;
        int cols = listCols();
        int cw = s.w / cols;
        int rows = bottom - top - 1;
        s.fill(0, top, s.w, 1, 0x2500, C.text);
        s.fill(0, bottom, s.w, 1, 0x2500, C.text);
        if (cols == 2) {
            s.put(cw - 1, top, 0x252C, C.text);
            s.put(cw - 1, bottom, 0x2534, C.text);
            for (int r = top + 1; r < bottom; ++r) s.put(cw - 1, r, 0x2502, C.text);
        }
        int selRow = listSel / cols;
        if (selRow < listTop) listTop = selRow;
        if (selRow >= listTop + rows) listTop = selRow - rows + 1;
        if (longList) {
            s.text(1, top, U(" Descriptive Name "), C.text);
        }
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                int idx = (listTop + r) * cols + c;
                if (idx >= (int)entries.size()) break;
                const DirEntry& d = entries[idx];
                std::u32string line;
                if (d.name == L".") line = U(" .    Current     <Dir>");
                else if (d.name == L"..") line = U(" ..   Parent      <Dir>");
                else if (longList) {
                    std::u32string nm = fromW(d.name);
                    if ((int)nm.size() > 38) nm = nm.substr(0, 37) + U("~");
                    std::wstring ext = extOf(d.name);
                    line = U(" ") + padTo(nm, 39) + padTo(ext.empty() ? U("") : upper(ext.substr(1)), 6);
                    if (d.dir) line += U("    <Dir>   ");
                    else {
                        std::u32string sz = commas(d.size);
                        line += std::u32string(std::max(0, 11 - (int)sz.size()), U' ') + sz + U(" ");
                    }
                    line += U(" ") + fmtFileTime(d.mtime, true);
                } else {
                    line = U(" ") + shortName(d.name, d.dir);
                    if (d.dir) line += U("    <Dir>");
                    else {
                        std::u32string sz = commas(d.size);
                        line += std::u32string(std::max(0, 9 - (int)sz.size()), U' ') + sz;
                    }
                    line += U("  ") + fmtFileTime(d.mtime, true);
                }
                uint8_t at = idx == listSel ? C.block : C.text;
                s.fill(c * cw, top + 1 + r, cw - 1, 1, U' ', at);
                s.text(c * cw, top + 1 + r, line, at, cw - 1);
            }
        }
        if (pr.type != Prompt::NONE) {
            drawStatus51(s, s.h - 1);
            return;
        }
        if (nameSearch) {
            s.text(0, s.h - 2, "(Name Search; Enter or arrows to Exit)", C.text);
            s.text(0, s.h - 1, nameBuf, C.text);
            s.curX = (int)nameBuf.size();
            s.curY = s.h - 1;
            s.curOn = true;
            return;
        }
        drawHot(s, 0, s.h - 2, "1 ~R~etrieve; 2 ~D~elete; 3 ~M~ove/Rename; 4 ~P~rint; 5 ~S~hort/Long Display;", C.text);
        int x = drawHot(s, 0, s.h - 1, "6 ~L~ook; 7 ~O~ther Directory; 8 ~C~opy; 9 ~F~ind; ~N~ Name Search: ", C.text);
        s.put(x, s.h - 1, U'6', C.text);
        if (!msg.empty()) s.text(x + 3, s.h - 1, fitMsg(msg, s.w - x - 4), C.bold, s.w - x - 4);
        s.curX = x;
        s.curY = s.h - 1;
        s.curOn = true;
    }
    void nameJump() {
        for (int i = 0; i < (int)entries.size(); ++i) {
            std::u32string n = upper(entries[i].name);
            std::wstring b;
            for (char32_t c : nameBuf) b += (wchar_t)c;
            if (n.compare(0, nameBuf.size(), upper(b)) == 0 && entries[i].name != L"." && entries[i].name != L"..") {
                listSel = i;
                return;
            }
        }
    }
    void listChar51(char32_t c) {
        if (nameSearch) {
            nameBuf += c;
            nameJump();
            return;
        }
        if (c == U' ') { mode = M_EDIT; return; }
        char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
        switch (u) {
            case U'R': u = U'1'; break;
            case U'D': u = U'2'; break;
            case U'M': u = U'3'; break;
            case U'P': u = U'4'; break;
            case U'S': u = U'5'; break;
            case U'L': u = U'6'; break;
            case U'O': u = U'7'; break;
            case U'C': u = U'8'; break;
            case U'F': u = U'9'; break;
            case U'N': nameSearch = true; nameBuf.clear(); return;
            default: break;
        }
        if (u == U'0') { mode = M_EDIT; return; }
        if (u == U'5') { longList = !longList; listTop = 0; return; }
        if (u == U'9') { findMenu51(); return; }
        if (u >= U'1' && u <= U'8') listAction(u);
    }
    void findMenu51() {
        menu51("Find: 1 ~N~ame; 2 ~D~oc Summary; 3 ~F~irst Page; 4 ~E~ntire Doc; 5 ~C~onditions; 6 ~U~ndo: 0",
               [this](char32_t c) {
                   if (c == U'6') { openList(listDirPath, listPat); return; }
                   if (c == U'2' || c == U'5') { na("This kind of Find"); return; }
                   if (c != U'1' && c != U'3' && c != U'4') return;
                   bool content = c != U'1';
                   ask("Word pattern: ", U(""), [this, content](const std::u32string& w) {
                       if (w.empty()) return;
                       std::wstring pat = lowerW(toW(w));
                       std::vector<DirEntry> keep;
                       say("* Please Wait *");
                       for (const DirEntry& d : entries) {
                           if (d.name == L"." || d.name == L"..") { keep.push_back(d); continue; }
                           if (d.dir) continue;
                           bool hit = false;
                           if (!content) hit = lowerW(d.name).find(pat) != std::wstring::npos;
                           else if (d.size < 8u * 1024 * 1024) {
                               std::wstring base = listDirPath;
                               if (!base.empty() && base.back() != L'\\') base += L'\\';
                               Document doc;
                               std::wstring err;
                               if (loadDocument(base + d.name, doc, err)) {
                                   std::wstring t = lowerW(toW(Document::fragText(doc.paras, U"\n")));
                                   hit = t.find(pat) != std::wstring::npos;
                               }
                           }
                           if (hit) keep.push_back(d);
                       }
                       entries = keep;
                       listSel = 0;
                       listTop = 0;
                       msg = itou((long long)entries.size() - 2 < 0 ? 0 : (long long)entries.size() - 2) + U(" file(s) found");
                   });
               });
    }
    // ================================================================ RetroWrite 1.7 features
    bool outlineOn = false;     // Outline mode (Enter makes numbered paragraphs, Tab demotes)
    bool outNum = true;         // outline numbers ("1." "1.1") are kept up to date
    bool showComments = true;   // comment box under the line with the cursor's comment
    bool familyMove = false;    // 5.1 Outline Move Family: Up/Down move, Enter ends
    int styleSel = 1;           // 5.1 Styles list selection

    std::u32string indicators() {
        std::u32string o;
        auto add = [&](const char* t) {
            if (!o.empty()) o += U("  ");
            o += U(t);
        };
        if (A.macroRecording()) add("Macro Def");
        if (outlineOn && mode == M_EDIT) add("Outline");
        if (A.ed().tracking()) add(v51 ? "Redline" : "Redline On");
        return o;
    }
    std::u32string noteTitle51() const {
        switch (noteKind) {
            case NK_HEADER: return U("Header A");
            case NK_FOOTER: return U("Footer A");
            case NK_COMMENT: return U("Comment");
            default: return U("Footnote");
        }
    }
    std::u32string wordCountText() {
        App::WordStats st = A.wordStats(E());
        std::u32string m = U("Word Count: ") + commas((unsigned long long)st.words);
        int goal = A.ed().doc->wordGoal;
        if (goal > 0)
            m += U("   Goal: ") + commas((unsigned long long)goal) + U(" (") + itou((long long)st.words * 100 / goal) + U("%)");
        return m;
    }
    // text at the cursor; then 1 = a hard return, 2 = a hard page
    void insCode(const std::u32string& t, int after = 0) {
        Editor& e = E();
        if (e.selOn && e.selSticky) e.endSel();
        e.insertText(t);
        if (after == 1) e.newline();
        else if (after == 2) e.hardPage();
    }
    std::u32string upName(const std::u32string& v) {
        std::u32string o;
        for (char32_t c : v)
            if (c != U' ') o += upc(c);
        return o;
    }
    static char32_t upc(char32_t c) { return (c >= U'a' && c <= U'z') ? c - 32 : c; }

    // ------------------------------------------------------------ macros
    bool macroExists(const std::u32string& name) {
        std::u32string n = upName(name);
        for (const std::u32string& m : A.macroNames())
            if (upName(m) == n) return true;
        return false;
    }
    std::u32string macroFile(const std::u32string& name) { return upName(name) + U(v51 ? ".WPM" : ".MAC"); }
    void macroStartNamed(const std::u32string& name0) {
        std::u32string name = upName(name0);
        if (name.empty()) return;
        auto go = [this, name]() {
            if (v51) {
                ask("Description: ", U(""), [this, name](const std::u32string&) { A.macroRecord(name); });
            } else {
                A.macroRecord(name);
            }
        };
        if (!macroExists(name)) {
            go();
            return;
        }
        if (v51) {
            std::string l = toUtf8(macroFile(name)) + " is Already Defined.  1 ~R~eplace; 2 ~E~dit; 3 ~D~escription: 0";
            menu51(l.c_str(), [this, go](char32_t c) {
                if (c == U'1') go();
                else if (c == U'2' || c == U'3') na("Macro editing");
            });
        } else {
            askYN(U("Replace ") + macroFile(name) + U("? (Y/N)"), false, [go](bool y) {
                if (y) go();
            });
        }
    }
    // Ctrl-F10: Macro Define (again: end the definition)
    void macroDefine() {
        if (A.macroRecording()) {
            A.macroStop();
            msg.clear();
            return;
        }
        ask(L5("Define Macro: ", "Define macro: "), U(""), [this](const std::u32string& v) { macroStartNamed(v); });
        pr.onAlt = [this](char32_t c) { macroStartNamed(U("ALT") + std::u32string(1, c)); };
    }
    // Alt-F10: Macro (n = Esc repeat count)
    void macroPrompt(int n) {
        ask(L5("Macro: ", "Macro: "), U(""), [this, n](const std::u32string& v) {
            if (v.empty()) return;
            if (!A.macroPlay(upName(v), n) && A.notice.empty())
                msg = U("ERROR: File not found -- ") + macroFile(v);
        });
        pr.onAlt = [this, n](char32_t c) { playAltMacro(c, n); };
    }
    void playAltMacro(char32_t letter, int n) {
        std::u32string name = U("ALT") + std::u32string(1, upc(letter));
        if (!macroExists(name)) {
            msg = U("ERROR: File not found -- ") + macroFile(name);
            return;
        }
        A.macroPlay(name, n);
    }

    // ------------------------------------------------------------ merge
    void insertMergeR() { insCode(U("^R"), 1); }   // 4.2 F9: end of a field in a secondary file
    void insertMergeE() { insCode(U("^E"), 2); }   // 4.2 Alt-F9: end of a record
    void mergeSortMenu() {
        menuX("1 Merge; 2 Sort; 3 Sort Order: ", "1 ~M~erge; 2 ~S~ort; 3 ~C~onvert Old Merge Codes: 0", [this](char32_t c) {
            if (c == U'1') mergePrompt();
            else if (c == U'2') {
                if (v51) sortStart();
                else say("Sort is not available");
            } else if (c == U'3') {
                if (v51) na("Converting old merge codes (RetroWrite reads ^F1^ codes as they are)");
                else say("Sort Order: US/European");
            }
        });
    }
    void mergeCodes42() {
        menu("^C; ^D; ^E; ^F; ^G; ^N; ^O; ^P; ^Q; ^S; ^T; ^U; ^V: ", [this](char32_t c) {
            if (c == U'F') {
                ask("Field: ", U(""), [this](const std::u32string& v) {
                    if (v.empty()) return;
                    int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                    Editor& e = E();
                    e.insertFrag(mergeFieldFrag(v, MSYN_WP, n > 0 ? n : 0, e.typingAttr), true);
                });
                return;
            }
            if (std::u32string(U"CDEGNOPQRSTUV").find(c) != std::u32string::npos)
                insCode(U("^") + std::u32string(1, c));
        });
    }
    void mergeCodes51() {
        menu51("1 ~F~ield; 2 ~E~nd Record; 3 ~I~nput; 4 ~P~age Off; 5 ~N~ext Record; 6 ~M~ore: 0",
               [this](char32_t c) { mergeCodeAction(c); });
    }
    void mergeCodeAction(char32_t c) {
        {
            auto field = [this](const char* code) {
                std::string cd = code;
                ask("Field: ", U(""), [this, cd](const std::u32string& v) {
                    if (v.empty()) return;
                    int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
                    if (cd.empty()) {
                        Editor& e = E();
                        e.insertFrag(mergeFieldFrag(v, MSYN_WP51, n > 0 ? n : 0, e.typingAttr), true);
                    } else insCode(U(cd.c_str()) + v + U("~"));
                });
            };
            switch (c) {
                case U'1': field(""); break;
                case U'2': insCode(U("{END RECORD}"), 2); break;
                case U'3':
                    ask("Message: ", U(""), [this](const std::u32string& v) { insCode(U("{INPUT}") + v + U("~")); });
                    break;
                case U'4': insCode(U("{PAGE OFF}")); break;
                case U'5': insCode(U("{NEXT RECORD}")); break;
                case U'6':
                    menu51("1 ~D~ate; 2 ~Q~uit; 3 ~S~top; 4 If ~B~lank; 5 If ~N~ot Blank; 6 ~E~lse; 7 End ~I~f; "
                           "8 Field N~a~mes: 0",
                           [this, field](char32_t d) {
                               switch (d) {
                                   case U'1': insCode(U("{DATE}")); break;
                                   case U'2': insCode(U("{QUIT}")); break;
                                   case U'3': insCode(U("{STOP}")); break;
                                   case U'4': field("{IF BLANK}"); break;
                                   case U'5': field("{IF NOT BLANK}"); break;
                                   case U'6': insCode(U("{ELSE}")); break;
                                   case U'7': insCode(U("{END IF}")); break;
                                   case U'8':
                                       ask("Field names (separate with commas): ", U(""), [this](const std::u32string& v) {
                                           if (v.empty()) return;
                                           std::u32string t = U("{FIELD NAMES}");
                                           std::u32string cur;
                                           for (char32_t ch : v + U(",")) {
                                               if (ch == U',') {
                                                   while (!cur.empty() && cur.back() == U' ') cur.pop_back();
                                                   if (!cur.empty()) t += cur + U("~");
                                                   cur.clear();
                                               } else if (!(cur.empty() && ch == U' ')) cur += ch;
                                           }
                                           insCode(t + U("~{END RECORD}"), 2);
                                       });
                                       break;
                                   default: break;
                               }
                           });
                    break;
                default: break;
            }
        }
    }
    // Ctrl-F9, 1: primary file (Enter = the document on screen) and secondary file
    void mergePrompt() {
        Editor& e = A.ed();
        ask("Primary file: ", e.doc->path.empty() ? U("") : fromW(e.doc->path), [this](const std::u32string& v) {
            Editor& e = A.ed();
            std::shared_ptr<Document> main;
            std::wstring path = v.empty() ? L"" : A.fullPath(toW(v));
            if (path.empty() || lowerW(path) == lowerW(e.doc->path)) main = e.doc;
            else {
                if (!fileExists(path)) {
                    msg = U("ERROR: File not found -- ") + upper(path);
                    return;
                }
                main = std::make_shared<Document>();
                std::wstring err;
                if (!loadDocument(path, *main, err)) {
                    sayErr(err);
                    return;
                }
            }
            std::wstring def = mergeDataFileOf(*main);
            ask("Secondary file: ", def.empty() ? U("") : fromW(def), [this, main](const std::u32string& w) {
                if (w.empty()) {
                    say("ERROR: A secondary file is required");
                    return;
                }
                runMerge(main, A.fullPath(toW(w)));
            });
        });
    }
    void runMerge(std::shared_ptr<Document> main, const std::wstring& sec) {
        if (!fileExists(sec)) {
            msg = U("ERROR: File not found -- ") + upper(sec);
            return;
        }
        MergeData md;
        std::wstring err;
        if (!loadMergeDataFor(*main, sec, md, err)) {
            sayErr(err);
            return;
        }
        Document out;
        MergeResult res;
        if (!mergeDocuments(*main, md, out, err, MergeOpts{}, &res)) {
            sayErr(err);
            return;
        }
        Editor* cur = &A.ed();
        Editor* ne = (cur->doc->empty() && !cur->doc->dirty && cur->doc != main) ? cur : A.newDoc();
        ne->doc->takeContent(std::move(out));
        ne->doc->path.clear();
        ne->doc->fmt = FMT_NONE;
        ne->doc->dirty = true;
        ne->cur = Pos{0, 0};
        ne->anchor = ne->cur;
        ne->top = 0;
        ne->enterEndsFormat = true;
        ne->autoIndent = false;
        mode = M_EDIT;
        msg = U("Merge complete: ") + itou(res.copies) + U(res.copies == 1 ? " copy, " : " copies, ") + itou(res.records) +
              U(res.records == 1 ? " record" : " records");
        if (!res.unknown.empty()) msg += U("; unknown field ") + res.unknown[0];
    }

    // ------------------------------------------------------------ redline, strikeout, compare
    void redlineStrike(uint8_t mask) {
        Editor& e = E();
        if (e.hasSel()) {
            e.toggleAttr(mask);
            e.endSel();
        } else {
            e.typingAttr ^= mask;  // 5.1: Redline / Strikeout on for the text typed next
        }
    }
    void toggleTracking() {
        Editor& e = A.ed();
        e.setTracking(!e.tracking());
        msg = e.tracking() ? U("Redline on: typing is redlined, deletions are struck out (track changes)")
                           : U("Redline off");
    }
    void revisionsMenu() {
        Editor& e = A.ed();
        std::string onoff = e.tracking() ? "Off" : "On";
        std::string l42 = "1 Next; 2 Prev; 3 Accept; 4 Reject; 5 Accept All; 6 Reject All; 7 Redline " + onoff + ": ";
        std::string l51 = "Track: 1 ~N~ext; 2 ~P~rev; 3 ~A~ccept; 4 ~R~eject; 5 Accept A~l~l; 6 Re~j~ect All; 7 ~O~" +
                          std::string(e.tracking() ? "ff" : "n") + ": 0";
        menuX(l42.c_str(), l51.c_str(), [this](char32_t c) {
            Editor& e = A.ed();
            switch (c) {
                case U'1': case U'2':
                    if (!e.nextRevision(c == U'1' ? 1 : -1)) say("* Not Found *");
                    break;
                case U'3': case U'4': {
                    int n = c == U'3' ? e.acceptRevisions(false) : e.rejectRevisions(false);
                    if (!n) say("* Not Found *");
                    e.endSel();
                    break;
                }
                case U'5': case U'6': {
                    bool acc = c == U'5';
                    askYN(U(acc ? "Accept all revisions? (Y/N)" : "Reject all revisions? (Y/N)"), false, [this, acc](bool y) {
                        if (!y) return;
                        Editor& e = A.ed();
                        int n = acc ? e.acceptRevisions(true) : e.rejectRevisions(true);
                        msg = itou(n) + U(acc ? " revision(s) accepted" : " revision(s) rejected");
                    });
                    break;
                }
                case U'7': toggleTracking(); break;
                default: break;
            }
        });
    }
    // Remove Redline Markings and Strikeout Text (= accept every revision)
    void removeRedline() {
        askYN(U(v51 ? "Delete redline markings and strikeout text? (Y/N)" : "Remove Redline markings and Strikeout text? (Y/N)"),
              false, [this](bool y) {
                  if (!y) return;
                  formExit();
                  Editor& e = A.ed();
                  int n = e.acceptRevisions(true);
                  msg = n ? itou(n) + U(" redline/strikeout run(s) removed") : U("No redline or strikeout in the document");
              });
    }
    // Compare Screen and Disk Documents and Add Redline and Strikeout (result in a new document)
    void compareDisk() {
        Editor& e = A.ed();
        ask("Other Document: ", e.doc->path.empty() ? U("") : fromW(e.doc->path), [this](const std::u32string& v) {
            if (v.empty()) return;
            formExit();
            std::wstring path = A.fullPath(toW(v));
            if (!fileExists(path)) {
                msg = U("ERROR: File not found -- ") + upper(path);
                return;
            }
            Document older;
            std::wstring err;
            if (!loadDocument(path, older, err)) {
                sayErr(err);
                return;
            }
            std::shared_ptr<Document> newer = A.ed().doc;
            Document res;
            say("* Please Wait *");
            if (!compareDocuments(older, *newer, res)) {
                msg = U("No differences: the document is the same as ") + upper(path);
                return;
            }
            Editor* ne = A.newDoc();
            ne->doc->takeContent(std::move(res));
            ne->doc->dirty = true;
            ne->enterEndsFormat = true;
            ne->autoIndent = false;
            ne->moveTo(Pos{0, 0}, false);
            mode = M_EDIT;
            msg = U("Compared with ") + upper(fileNameOf(path)) + U(": ") + itou(ne->revisionCount()) + U(" change(s)");
        });
    }

    // ------------------------------------------------------------ Mark Text (Alt-F5)
    void markText42() {
        Editor& e = E();
        if (e.selOn && e.selSticky && e.hasSel()) {
            menu("Mark: 1 ToC; 2 List; 3 Redline; 4 Strikeout; 5 Index; 6 ToA: ", [this](char32_t c) {
                if (c == U'3') redlineStrike(A_INS);
                else if (c == U'4') redlineStrike(A_DEL);
                else if (c >= U'1' && c <= U'6') say("Not available");
            });
            return;
        }
        menu("1 Outline; 2 Para #; 3 Redline; 4 Short Form; 5 Index; 6 Other; 7 Revisions: ", [this](char32_t c) {
            switch (c) {
                case U'1': setOutline(!outlineOn); break;
                case U'2': paraNumPrompt(); break;
                case U'3': toggleTracking(); break;
                case U'6': openForm(FM_MARK42); break;
                case U'7': revisionsMenu(); break;
                case U'4': case U'5': say("Not available"); break;
                default: break;
            }
        });
    }
    void markText51() {
        if (blockOn()) {
            naMenu("Mark: 1 To~C~; 2 ~L~ist; 3 ~I~ndex; 4 To~A~: 0", "Mark Text");
            return;
        }
        menu51("1 ~C~ross-Ref; 2 ~S~ubdoc; 3 ~I~ndex; 4 ~T~oA Short Form; 5 ~D~efine; 6 ~G~enerate; 7 ~R~ev: 0",
               [this](char32_t c) {
                   switch (c) {
                       case U'5':
                           menu51("Define: 1 ~P~aragraph/Outline Numbering; 2 Table of ~C~ontents; 3 ~L~ist; 4 ~I~ndex; "
                                  "5 ~T~oA: 0",
                                  [this](char32_t d) {
                                      if (d == U'1') openForm(FM_PARADEF);
                                      else if (d >= U'2' && d <= U'5') na("This definition");
                                  });
                           break;
                       case U'6': openForm(FM_GENERATE); break;
                       case U'7': revisionsMenu(); break;
                       case U'1': case U'2': case U'3': case U'4': na("Mark Text"); break;
                       default: break;
                   }
               });
    }

    // ------------------------------------------------------------ outline and paragraph numbers
    static int numPrefixLen(const Para& P) {
        size_t k = 0;
        bool digits = false;
        while (k < P.t.size() && ((P.t[k].c >= U'0' && P.t[k].c <= U'9') || (P.t[k].c == U'.' && digits))) {
            if (P.t[k].c != U'.') digits = true;
            ++k;
        }
        if (!digits || k >= P.t.size() || P.t[k].c != U' ') return 0;
        while (k < P.t.size() && P.t[k].c == U' ') ++k;
        return (int)k;
    }
    int headingStyleFor(int level) {
        level = std::clamp(level, 1, 9);
        if (level <= 4) return STY_HEADING1 + level - 1;
        StyleDef sd;
        sd.name = U("Heading ") + itou(level);
        sd.attr = A_ITALIC;
        sd.level = (uint8_t)level;
        return A.ed().doc->addStyle(sd);
    }
    void renumber() {
        Editor& e = A.ed();
        if (!outNum) return;
        e.renumberHeadings(true);
        const Para& P = e.doc->paras[e.cur.p];
        int n = e.doc->levelOf(P) ? numPrefixLen(P) : 0;
        if (e.cur.o < n) e.cur.o = n;
    }
    void setOutline(bool on) {
        outlineOn = on;
        if (on) renumber();
        msg = on ? U("Outline on: Enter adds a paragraph number, Tab / Shift-Tab change its level")
                 : U("Outline off");
    }
    // keys that behave differently in Outline mode
    bool outlineKey(const Key& k) {
        Editor& e = A.ed();
        if (k.ctrl) return false;
        const Para& P = e.doc->paras[e.cur.p];
        int lv = e.doc->levelOf(P), pre = lv ? numPrefixLen(P) : 0;
        bool atNum = lv && e.cur.o <= pre;
        if (k.vk == VK_RETURN) {
            int level = lv ? lv : 1;
            if (!lv)
                for (int q = e.cur.p; q >= 0; --q)
                    if (e.doc->levelOf(e.doc->paras[q])) { level = e.doc->levelOf(e.doc->paras[q]); break; }
            e.newline();
            e.setStyle(headingStyleFor(level));
            renumber();
            return true;
        }
        if (k.vk == VK_TAB && atNum) {
            e.outlineLevel(k.shift ? -1 : 1);
            renumber();
            return true;
        }
        if (k.vk == VK_BACK && lv && e.cur.o == pre && !k.shift) {  // delete the number: body text
            if (pre) {
                e.moveTo(Pos{e.cur.p, 0}, false);
                e.moveTo(Pos{e.cur.p, pre}, true);
                e.deleteSel();
            }
            e.setStyle(STY_NORMAL);
            renumber();
            return true;
        }
        return false;
    }
    void paraNumPrompt() {
        ask("Paragraph Level (Press Enter for Automatic): ", U(""), [this](const std::u32string& v) {
            Editor& e = A.ed();
            int level = (int)strtol(toUtf8(v).c_str(), nullptr, 10);
            if (level < 1) {  // automatic: one level deeper for each tab the paragraph starts with
                const Para& P = e.doc->paras[e.cur.p];
                level = 1;
                for (size_t i = 0; i < P.t.size() && P.t[i].c == U'\t'; ++i) ++level;
            }
            if (level > 9) {
                say("ERROR: Invalid level");
                return;
            }
            e.setStyle(headingStyleFor(level));
            outNum = true;
            renumber();
        });
    }
    // the heading at or above the cursor and everything under it
    bool familyRange(Editor& e, Pos& a, Pos& b) {
        int s = e.cur.p;
        while (s >= 0 && !e.doc->levelOf(e.doc->paras[s])) --s;
        if (s < 0) return false;
        int lv = e.doc->levelOf(e.doc->paras[s]), n = (int)e.doc->paras.size(), x = s + 1;
        while (x < n && !(e.doc->levelOf(e.doc->paras[x]) && e.doc->levelOf(e.doc->paras[x]) <= lv)) ++x;
        a = Pos{s, 0};
        b = x < n ? Pos{x, 0} : e.doc->end();
        return true;
    }
    void outlineMenu51() {
        menu51("Outline: 1 ~O~n; 2 O~f~f; 3 ~M~ove Family; 4 ~C~opy Family; 5 ~D~elete Family: 0",
               [this](char32_t c) { outlineAction(c); });
    }
    void outlineAction(char32_t c) {
        {
            Editor& e = A.ed();
            Pos a, b;
            switch (c) {
                case U'1': setOutline(true); break;
                case U'2': setOutline(false); break;
                case U'3':
                    if (!familyRange(e, a, b)) { say("ERROR: Not in an outline family"); break; }
                    familyMove = true;
                    e.anchor = a;
                    e.cur = b;
                    e.selOn = true;
                    e.selSticky = false;
                    msg = U("Move Family: press Up or Down, then Enter");
                    break;
                case U'4':
                    if (!familyRange(e, a, b)) { say("ERROR: Not in an outline family"); break; }
                    e.anchor = a;
                    e.cur = b;
                    e.selOn = true;
                    e.selSticky = false;
                    A.copy(e);
                    e.endSel();
                    e.cur = a;
                    movePending = true;
                    break;
                case U'5':
                    if (!familyRange(e, a, b)) { say("ERROR: Not in an outline family"); break; }
                    e.anchor = a;
                    e.cur = b;
                    e.selOn = true;
                    e.selSticky = false;
                    askYN(U("Delete outline family? (Y/N)"), false, [this](bool y) {
                        Editor& e = A.ed();
                        if (y) {
                            e.deleteSel();
                            renumber();
                        } else e.endSel();
                    });
                    break;
                default: break;
            }
        }
    }
    void familyKey(const Key& k) {
        Editor& e = A.ed();
        if (k.vk == VK_UP || k.vk == VK_DOWN) {
            if (e.hasSel()) {
                Pos a, b;
                e.selRange(a, b);
                e.endSel();
                e.cur = a;  // on the family's heading
            }
            if (!e.outlineMove(k.vk == VK_UP ? -1 : 1)) A.beep();
            renumber();
            Pos a, b;
            if (familyRange(e, a, b)) {
                e.anchor = a;
                e.cur = b;
                e.selOn = true;
                e.selSticky = false;
            }
            msg = U("Move Family: press Up or Down, then Enter");
            return;
        }
        if (k.vk == VK_RETURN || k.vk == VK_ESCAPE || k.vk == FK(1) || k.vk == FK(7)) {
            Pos a, b;
            bool ok = e.hasSel();
            if (ok) e.selRange(a, b);
            e.endSel();
            if (ok) e.cur = a;
            familyMove = false;
            eatChar = true;
            msg.clear();
        }
    }

    // ------------------------------------------------------------ styles (5.1 Alt-F8)
    void openStyles() {
        Editor& e = A.ed();
        styleSel = e.styleAt() ? e.styleAt() : 1;
        openForm(FM_STYLES);
    }
    std::u32string styleDesc(const StyleDef& sd) {
        std::u32string o;
        auto add = [&](const char* t) {
            if (!o.empty()) o += U(", ");
            o += U(t);
        };
        if (sd.attr & A_BOLD) add("Bold");
        if (sd.attr & A_UNDER) add("Underline");
        if (sd.attr & A_ITALIC) add("Italics");
        if (sd.align == AL_CENTER) add("Centered");
        if (sd.align == AL_RIGHT) add("Flush right");
        if (sd.align == AL_JUSTIFY) add("Full justification");
        if (sd.indL) add("Indented");
        if (sd.level) o += (o.empty() ? U("") : U("; ")) + U("Outline level ") + itou(sd.level);
        return o.empty() ? U("Normal text") : o;
    }
    std::u32string styleCodes(const StyleDef& sd) {
        std::u32string o;
        if (sd.attr & A_BOLD) o += U("[BOLD]");
        if (sd.attr & A_UNDER) o += U("[UND]");
        if (sd.attr & A_ITALIC) o += U("[ITALC]");
        if (sd.align == AL_CENTER) o += U("[Center]");
        if (sd.align == AL_RIGHT) o += U("[Flsh Rgt]");
        if (sd.align == AL_JUSTIFY) o += U("[Just:Full]");
        if (sd.indL && sd.indR) o += U("[→Indent←]");
        else if (sd.indL) o += U("[→Indent]");
        return o;
    }
    // a style's definition changed: paragraphs using it take its alignment and indents again
    void styleChanged(int st) {
        Editor& e = A.ed();
        const StyleDef& sd = e.doc->styles[st];
        e.doc->pushUndo(e.cur);
        for (Para& P : e.doc->paras)
            if (P.style == st) {
                P.align = sd.align;
                P.indL = sd.indL;
                P.indR = sd.indR;
            }
        e.doc->touch();
    }
    void styleCodesMenu() {
        menu51("Codes: 1 ~B~old; 2 ~U~nderline; 3 ~I~talics; 4 ~L~eft; 5 ~C~enter; 6 ~R~ight; 7 ~F~ull; 8 I~n~dent: 0",
               [this](char32_t c) {
                   Editor& e = A.ed();
                   if (styleSel <= 0 || styleSel >= (int)e.doc->styles.size()) return;
                   StyleDef& sd = e.doc->styles[styleSel];
                   switch (c) {
                       case U'1': sd.attr ^= A_BOLD; break;
                       case U'2': sd.attr ^= A_UNDER; break;
                       case U'3': sd.attr ^= A_ITALIC; break;
                       case U'4': sd.align = AL_LEFT; break;
                       case U'5': sd.align = AL_CENTER; break;
                       case U'6': sd.align = AL_RIGHT; break;
                       case U'7': sd.align = AL_JUSTIFY; break;
                       case U'8':
                           sd.indL = sd.indL ? 0 : (int16_t)e.doc->set.tab;
                           sd.indR = 0;
                           break;
                       default: return;
                   }
                   styleChanged(styleSel);
               });
    }

    // ------------------------------------------------------------ comments
    // the comment at the cursor, else the nearest one before it, else after it (0 = none)
    int findComment(Editor& e, Pos* where = nullptr) {
        int id = e.commentAt();
        Pos at{-1, -1};
        auto scan = [&](int dir) {
            int np = (int)e.doc->paras.size();
            for (int p = e.cur.p; p >= 0 && p < np; p += dir) {
                const auto& t = e.doc->paras[p].t;
                int n = (int)t.size();
                if (dir < 0) {
                    for (int o = p == e.cur.p ? std::min(e.cur.o, n) - 1 : n - 1; o >= 0; --o)
                        if (isCommentRef(t[o].c)) { at = Pos{p, o}; return; }
                } else {
                    for (int o = p == e.cur.p ? e.cur.o : 0; o < n; ++o)
                        if (isCommentRef(t[o].c)) { at = Pos{p, o}; return; }
                }
            }
        };
        if (id) {
            const auto& t = e.doc->paras[e.cur.p].t;
            at = (e.cur.o < (int)t.size() && isCommentRef(t[e.cur.o].c)) ? e.cur : Pos{e.cur.p, e.cur.o - 1};
        } else {
            scan(-1);
            if (at.p < 0) scan(1);
            if (at.p >= 0) id = (int)(e.doc->paras[at.p].t[at.o].c - COMMENT_BASE);
        }
        if (where) *where = at;
        return id;
    }
    // A create, B edit, C display on/off, D convert to text
    void commentAction(char32_t c) {
        Editor& e = A.ed();
        switch (c) {
            case U'A': openTextEd(NK_COMMENT, Frag(1), 0); break;
            case U'B': {
                int id = findComment(e);
                auto it = e.doc->comments.find(id);
                if (!id || it == e.doc->comments.end()) { say("ERROR: Comment not found"); break; }
                openTextEd(NK_COMMENT, it->second.text, id);
                break;
            }
            case U'C':
                showComments = !showComments;
                A.setOpt("wp.comments", showComments);
                msg = showComments ? U("Comments displayed") : U("Comments not displayed");
                break;
            case U'D': {
                Pos at;
                int id = findComment(e, &at);
                auto it = e.doc->comments.find(id);
                if (!id || it == e.doc->comments.end()) { say("ERROR: Comment not found"); break; }
                Frag f = it->second.text;
                e.endSel();
                e.moveTo(at, false);
                e.deleteComment(id);
                e.moveTo(at, false);
                e.insertFrag(f, false);
                break;
            }
            default: break;
        }
    }

    // ------------------------------------------------------------ settings
    void setUserName() {
        ask(v51 ? "Author/Typist: " : "User Name: ", fromW(A.set.userName), [this](const std::u32string& v) {
            if (v.empty()) return;
            A.set.userName = toW(v);
            A.saveSettings();
        });
    }

    // ------------------------------------------------------------ page numbers, headers, footers
    void hfOccurrence(bool footer) {
        auto act = [this, footer](int occ) {  // 0 discontinue, 1 every, 2 odd, 3 even, 4 edit
            Editor& e = A.ed();
            if (occ == 0) {
                e.setHeader(footer, Frag());
                msg = U(footer ? "Footer A discontinued" : "Header A discontinued");
                return;
            }
            formExit();
            if (occ == 2 || occ == 3) noteMsg = U("RetroWrite prints headers and footers on every page");
            openTextEd(footer ? NK_FOOTER : NK_HEADER, footer ? e.doc->set.footer : e.doc->set.header);
        };
        if (v51) {
            menu51("1 ~D~iscontinue; 2 Every ~P~age; 3 ~O~dd Pages; 4 E~v~en Pages; 5 ~E~dit: 0", [act](char32_t c) {
                if (c >= U'1' && c <= U'5') act(c == U'5' ? 4 : (int)(c - U'1'));
            });
        } else {
            menu("Occurrence: 0 Discontinue; 1 Every Page; 2 Odd Pages; 3 Even Pages; 4 Edit: ", [act](char32_t c) {
                if (c >= U'0' && c <= U'4') act((int)(c - U'0'));
            });
            pr.zeroOk = true;
        }
    }
    // the cursor's page must be the first one: RetroWrite suppresses page 1 only
    void suppressFirst() {
        Editor& e = A.ed();
        e.ensureLayout();
        int pg = e.lay.lines[e.lay.lineOf(e.cur)].page;
        if (pg != 1 && !e.doc->set.hfSkipFirst) {
            say("ERROR: RetroWrite suppresses the first page only (move to page 1)");
            return;
        }
        if (v51) {
            askYNField(U'1', e.doc->set.hfSkipFirst, [this](bool y) { A.ed().setSkipFirstPage(y); });
        } else {
            menu("Suppress page 1: 1 No page numbers, headers or footers; 2 Turn back on: ", [this](char32_t c) {
                if (c == U'1' || c == U'2') A.ed().setSkipFirstPage(c == U'1');
            });
        }
    }
    // "12", "iv" (Roman, lower case) or "IV" (upper case)
    void newPageNumber(const std::u32string& v) {
        Editor& e = A.ed();
        const DocSettings& d = e.doc->set;
        if (v.empty()) return;
        int n = (int)strtol(toUtf8(v).c_str(), nullptr, 10), fmt = 0;
        if (n <= 0) {
            static const char* rs = "IVXLCDM";
            static const int rv[] = {1, 5, 10, 50, 100, 500, 1000};
            n = 0;
            int prev = 0;
            bool lower = v[0] >= U'a';
            for (size_t i = v.size(); i-- > 0;) {
                const char* q = strchr(rs, (char)upc(v[i]));
                if (!q || !*q) { say("ERROR: Invalid page number"); return; }
                int x = rv[q - rs];
                n += x < prev ? -x : x;
                prev = std::max(prev, x);
            }
            fmt = lower ? 1 : 2;
        }
        if (n < 1 || n > 9999) { say("ERROR: Invalid page number"); return; }
        e.setPageNumbers(d.pageNumPos, n, fmt);
    }
};

std::wstring WPTheme::tempPdf() {
    std::wstring base = E().doc->path.empty() ? L"WP-Preview" : fileNameOf(E().doc->path);
    wchar_t* tmp = _wgetenv(L"TEMP");
    std::wstring dir = tmp ? tmp : L".";
    return dir + L"\\" + base + L".preview.pdf";
}

void WPTheme::insertDate() {
    if (v51) {
        E().insertText(fmtDate51(datePat));
        return;
    }
    std::wstring d = formatDate(dateFmt);
    E().insertText(fromW(d));
}

}  // namespace

Theme* makeWPTheme(App& a) { return new WPTheme(a); }

Theme* makeWP51Theme(App& a) { return new WPTheme(a, true); }

Theme* makeWP60Theme(App& a) { return new WPTheme(a, true, true); }
