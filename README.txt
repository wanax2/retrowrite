RETROWRITE 1.63  -  a suite of retro DOS and OS/2 programs for Windows x64
======================================================================

RetroWrite brings back the programs of the DOS and OS/2 PC, each as a
"look": the screens, menus and keys of the original, working on today's
files and disks. Ctrl-Shift-L lists every look (a letter or number picks
one), Ctrl-Shift-T steps to the next, Ctrl-Shift-F1 is the help for the
look you are in. The word-processor and editor looks all edit the same
open documents.

  DOS word processors   WordPerfect 4.2, 5.1 and 6.0, WordStar 3.3, 2000 and 7,
                        Microsoft Word 5 and 5.5, PC-Write 3, DisplayWrite 4,
                        MultiMate, PFS:Write, Professional Write 2,
                        Volkswriter 3, Leading Edge Word Processor, Sprint,
                        XyWrite III Plus
  Programmer's editors  Turbo C++, Turbo Pascal 5.5, QBasic and Turbo
                        Basic (they run the programs), Brief, Norton
                        Editor, Multi-Edit, QEdit, KEDIT, SPF/PC, MS-DOS
                        Editor, Edlin, vi
  Spreadsheets          VisiCalc, Multiplan, SuperCalc 5, Lotus 1-2-3,
                        Quattro Pro
  Databases             dBASE III PLUS, dBASE IV, Paradox 3.5, FoxPro 2, Q&A,
                        PC-File,
                        Clipper Summer '87 (compile, link and run .PRGs)
  Integrated            Lotus Symphony, Framework II, Microsoft Works 2,
                        PFS:First Choice
  Shells and utilities  XTree Gold, PC Tools Deluxe, Lotus Magellan, Norton
                        Commander, File Commander/2, SHEZ (a PKZIP shell),
                        DESQview 2 (runs the other DOS looks in windows),
                        Norton Utilities, Fastback Plus (backups)
  Personal              Quicken 4, Lotus Agenda, PC-Outline, Harvard Graphics
  Communications        PC-Talk III, Crosstalk XVI, ProComm, ProComm Plus,
                        QModem, QModemPro, Telix, Telemate (Telnet, modems,
                        Zmodem)
  Bulletin boards       WWIV 4.12, PCBoard 14.5, ViSiON-X, Telegard,
                        Renegade and Wildcat! 3: working boards that take
                        calls by Telnet or modem
  OS/2                  the Workplace Shell desktop and command prompts,
                        the Productivity applets, System Editor, EPM,
                        the Icon Editor,
                        WordPerfect 5.2, 1-2-3/G, Mesa 2, Excel 2.2, IBM Works,
                        Paradox for OS/2, DeScribe
  GEM                   GEM Desktop, GEM Write, GEM Paint, GEM Draw,
                        1st Word Plus, Ventura Publisher 2
  Windows 3.1           Program Manager, File Manager, Clock, Notepad, Write

Files: opens and saves Word .DOCX, .RTF and plain text (.TXT, .C ...),
reads Word 97-2003 .DOC (and saves .DOC as RTF, which Word opens),
exports PDF, prints to any Windows printer. Bold, underline, italic,
centering, flush right, indents, tab stops, tables, newspaper columns,
footnotes and hard page breaks survive in DOCX/RTF and print/PDF. Text is
drawn with the real IBM VGA 8x16 font (built in, no font install needed).

INSTALL
  RetroWrite.exe is the whole program: run it from anywhere. To install it
  properly (a copy in %LOCALAPPDATA%\Programs\RetroWrite, a Start menu
  entry, and Uninstall in Settings > Apps), turn on "Installed" in the
  settings (Ctrl-Shift-O), or run RetroWrite.exe /install. No
  administrator rights are needed; uninstalling keeps your documents and
  settings. Windows 10/11 x64. Settings: %APPDATA%\RetroWrite\RetroWrite.ini
  Turn on the Explorer menu or Notepad replacement from the copy that will
  stay (the installed one) - they remember its path.
  Drag files onto the window to open them.

  Command line:  RetroWrite.exe [look] [/new] [file ...]
     looks: /wp /wp51 /tc /tp /ws /word /pcw /dw /mm /xy /brief /qedit /vi /os2e /epm /123g /works
            /visicalc /123 (Lotus 1-2-3: RetroWrite.exe /123 budget.wk1) /qpro /symphony /framework /nc /xtree
            /firstchoice /msworks /paradox /quicken /qa /nu /telix /ventura /pdxos2 /describe4 /wwiv
            /win31 /notepad31 /write /gemdraw /1stword /word55 /excel /multiplan /sprint /ws2000 /pcfile /outline /iconedit /productivity /os2desk /pctools /foxpro /pcplus /desqview /gem /pcboard /qbasic
            /dbase (dBASE III PLUS: RetroWrite.exe /dbase people.dbf) /dbase4 /agenda
            /harvard ...
     file.txt:120  or  file.txt:120:5   open at line 120
     -n120 file.txt  or  +120 file.txt  open at line 120
     /new            a separate window even when "One window" is on
     /wait file.txt  edit for another program (below): a window of its own,
                     ends when closed - exit code 0 saved, 3 send it, 1 not saved
     /clip           the same for the text on the clipboard  (/html  /noquote)
     /register, /unregister             Explorer menu entries (no UI)
     /install, /uninstall               install for this user / remove it

RETROWRITE AS THE EDITOR OF ANOTHER PROGRAM (OUTLOOK)
  Outlook: the Outlook folder of the zip has two ways to write mail in
  RetroWrite - pick one.
  * RetroWrite.bas, an Outlook VBA macro (recommended). In Outlook press
    Alt+F11, File > Import File..., choose RetroWrite.bas; allow macros
    (File > Options > Trust Center > Trust Center Settings > Macro
    Settings), and add the macro EditInRetroWrite to the Quick Access
    Toolbar of the message window (File > Options > Quick Access Toolbar >
    Choose commands from: Macros). Run it in a new message, a reply or a
    forward (also a reply in the reading pane). Your text goes in above the
    quoted thread, which Outlook keeps exactly as it was, formatting and
    all; the subject and the recipient are shown in RetroWrite's title.
  * RetroWrite-Outlook.ahk (AutoHotkey v2, no macros): Ctrl+Alt+E in a
    message, through the clipboard. Select part of the message first to
    edit only that part; edit the whole body of a formatted reply and the
    quoted thread comes back as simple paragraphs.
  Either way: write, then F7 (or the look's exit key, or Ctrl+Shift+Enter)
  puts the text into the message, Ctrl+Shift+S puts it in and sends it, and
  closing RetroWrite without saving leaves the message as it was.

  RetroWrite.exe /wait mail.txt   opens a window just for that file, even
      when RetroWrite is already running, and the program ends when the
      window closes: exit code 0 if the file was saved, 3 if it was saved
      with Ctrl+Shift+S (send it), 1 if not saved (also --external).
  RetroWrite.exe /clip            edits the text on the clipboard instead of
      a file, and puts the edited text back on the clipboard when you save.
  /html    with /clip the clipboard also gets HTML: bold, italic,
           underline, "- " and "1. " lists, links, and *bold* / _italic_
           typed in plain text; with /wait NAME.html is written beside
           NAME.txt - only the part above a quoted thread, whose first line
           goes into NAME.quote (so the macro knows where it starts).
  /to "Bob Smith"  /subject "Slides"   shown in the title and used by the
           quick replies; /noquote  don't protect the quoted part of a reply.
  Add a look as usual: RetroWrite.exe /clip /html /wp51. Without one, mail is
  written in the look last used for mail (any word processor or editor; the
  window's size and place are remembered for mail too).
  In this mode:
  * A .txt is saved in place as UTF-8 text - no "Save as", no question
    about the format. Paragraphs are single lines (word wrap is on, on the
    screen only), so Outlook rewraps them; spelling is checked as you type,
    and when you finish, misspelled words are listed first (Yes sends it
    back as it is, No takes you to the first one).
  * One key saves and closes: the look's own exit (F7 in WordPerfect, Alt+X
    in Turbo C, ^KX in WordStar, F3 E in the Norton Editor, File > Exit in
    the MS-DOS Editor and the OS/2 editors) or Ctrl+Shift+Enter in every
    look; Ctrl+Shift+S does the same and asks for the message to be sent.
    The window's close box still asks.
  * The quoted thread of a reply (Outlook's "From: ... Sent:" block or
    "-----Original Message-----", "> " lines, "On ... wrote:") is read-only,
    and dimmed in the DOS word processors and editors: you type above it.
  * Your default signature goes into a message you haven't written yet
    (unless it's already there), and a draft is kept every minute while you
    write, for 14 days, in %APPDATA%\RetroWrite\Drafts.
  * Ctrl+Shift+E, the E-MAIL box (in any look): Signatures (RetroWrite's own
    .txt files in %APPDATA%\RetroWrite\Signatures, plus Outlook's text
    signatures; D makes one the default for new mail), Quick replies (.txt
    files in ...\Templates, with {first} {name} {subject} {date} {time} {me}
    filled in and {cursor} where the cursor goes) and Drafts. Enter inserts
    the one chosen; O opens its folder to add or change them.
  * Settings, in RetroWrite.ini [Email]: AutoSignature=0 (no signature in
    new mail), SpellCheck=0 (no spelling check when finishing), Markdown=0
    (keep * and _ as typed in the HTML).

WINDOWS INTEGRATION   (Turbo C: Options > Windows integration;
                       WP: Ctrl-F3, 1 Setup - "*" marks what is on)
  * "Edit with RetroWrite" on the right-click menu of every file, and
    RetroWrite in "Open with" for .txt .log .ini .md .csv .json .xml .c .h
    .cpp .py .js .bat .ps1 .rtf .docx ... (per user, no admin needed).
    Windows 11 shows it under "Show more options" (Shift-F10).
  * Replace Notepad: Windows asks for administrator approval once; after
    that anything that starts notepad.exe (including "Edit" on .txt files,
    Notepad command lines with spaces in the path) opens RetroWrite
    instead. Turn it off the same way. On Windows 11 the Store Notepad
    can still be reached from the Start menu: Settings > Apps > Advanced
    app settings > App execution aliases > turn off Notepad.
  * One window: opening files from Explorer adds them to the running
    RetroWrite instead of starting another copy (/new overrides).
  * Restore open files: started without files, RetroWrite reopens the
    files that were open last time, at the same place.
  * Watch disk: when another program changes an open file you are asked
    to Reload, Follow, or Keep your copy.

  CODE SIGNING: RetroWrite.exe is signed by "Chris (RetroWrite)", a private
  certificate. On each of your PCs run "Install certificate.cmd" once (it
  asks for administrator rights): it trusts the certificate, unblocks this
  folder and shows "Valid" for the exe's signature. After that Windows shows
  Chris (RetroWrite) as the publisher. Files downloaded later carry the
  "from the internet" mark again: unblock the zip before extracting
  (Properties > Unblock, or PowerShell: Unblock-File file.zip). Remove the
  certificate again with: Install-RetroWriteCert.ps1 -Remove
  If SmartScreen still warns ("unrecognized app"), click More info > Run
  anyway - SmartScreen judges downloads by Microsoft's own reputation list,
  which a private certificate can't join.

TEXT FILES (Notepad / Notepad++ style)
  * Encoding, line endings, BOM and the final newline are kept exactly as
    the file had them: UTF-8 (with or without BOM), UTF-16 LE/BE (with or
    without BOM), ANSI (Windows-1252) and DOS (code page 437) are detected,
    CRLF / LF / CR too. The status line shows them, e.g. "UTF-8 LF"
    ("*" after it = the file had mixed line endings; saving evens them out).
  * Change them: Turbo C File > Text encoding...; WP Ctrl-F5, 7 Encoding
    and 8 Lines. "Reload as" re-reads a file whose encoding was guessed
    wrong. If a character can't be stored in ANSI/DOS you get a warning
    (it is saved as "?").
  * Control characters (ESC, BEL ...) are kept and shown as their DOS
    pictures instead of being dropped.
  * Follow / tail: Turbo C File > Text encoding > Follow file, WP Ctrl-F5,
    9 (or answer Follow when told a file changed). The window reloads
    whenever the file grows and stays at the end if you were at the end -
    handy for log files.
  * Recent files: Turbo C File > Recent files...; WP Shift-F10 then Up/Down
    walks the last nine files.
  * Revert: Turbo C File > Revert (reload).
  * Big files: a 67 MB / 1,000,000-line text file loads in about a second
    and typing stays at a few milliseconds per key.

SCREEN AND SETTINGS  (work in every look)
  Ctrl-Shift-F1   RetroWrite help for the look in use (Tab: every topic)
  Ctrl-Shift-O    RetroWrite Settings: look, text size, screen mode, font,
                  full screen, cursor blink, syntax colouring, line numbers,
                  bracket matching, regular expressions, Explorer menu,
                  Notepad replacement, one window, reopen files, watch disk
  Ctrl-Shift-+/-  text size bigger / smaller (also Ctrl + mouse wheel);
  Ctrl-Shift-0    back to automatic. Smaller text = more rows and columns.
  Ctrl-Shift-L    pick a look        Ctrl-Shift-F  Find in Files
  1.7, also in every look:
  Ctrl-Shift-H    page setup: header, footer, page numbers (position,
                  first number, 1/i/I, skip the first page)
  Ctrl-Shift-J    outline: all headings; Enter goes there, Alt+Up/Down moves
                  a heading with its text, Tab/Shift+Tab demote/promote,
                  N numbers headings 1. 1.1 (X removes), 1-4 T Q 0 set the
                  style of the paragraph at the cursor, +/- levels shown
  Ctrl-Shift-M    mail merge          Ctrl-Shift-D  revisions, compare, comments
  Ctrl-Shift-R    record a macro (again: stop)   Ctrl-Shift-P  play a macro
  Ctrl-Shift-G    glossary (expands the word before the cursor, or the list)
  Ctrl-Shift-W    word count and word goal
  Ctrl-Shift-B    compile / run the file, with its error messages
  Ctrl-Shift-K    SideKick (or tap Ctrl+Alt): notepad, calculator, calendar ...
  Ctrl-Shift-E    E-MAIL: signatures, quick replies, drafts
  Ctrl-Shift-I    RETRO PRINTER: the document as printed on an old printer
  Alt-Enter       full screen (Turbo C also F11)
  Window size     more rows/columns appear as the window grows; WP Ctrl-F3,5
                  or Turbo C Options > 80x25 screen locks it to 80x25
  8/9-dot font    WP Ctrl-F3,6 or Turbo C Options

NOTEPAD++ STYLE EXTRAS (1.6)
  * Syntax colouring of code files in the programmer's looks (Turbo C,
    Brief, QEdit, vi; WordStar non-documents): C/C++, C#, Java, JavaScript,
    Python, batch, PowerShell, INI, HTML, XML, CSS, JSON, Pascal, BASIC,
    assembler, shell, Markdown, SQL, makefiles - chosen by file extension.
    Each look uses its own period colours. Word-processor looks stay plain.
  * Line numbers and bracket matching (the partner of ( ) [ ] { } < > at the
    cursor is highlighted) in the same looks.
  * Regular expressions in search and replace (ECMAScript syntax: . * + ?
    [a-z] ^ $ \b ( ) and $1 $2 in the replacement). Turn on for every look
    in Settings, or per search in the look's own find dialog.
  * Find in Files (Ctrl-Shift-F): text or regex, folder, file masks
    (*.c;*.h), match case, whole words, subfolders. Enter on a result opens
    the file at that line.
  * Column (box) blocks: select a rectangle, then copy, cut, delete or
    paste it as a rectangle (keys per look below).
  * Several windows on the same file, each with its own cursor, and a list
    of open files - in each look's own style (no modern tab strip).
  * Not done: code folding - none of these programs had it.

TABLES, COLUMNS, TAB STOPS, FOOTNOTES (1.6)
  Real tab stops (left, right, centre, decimal) on each look's ruler, tables
  with single/double/no borders, newspaper columns and numbered footnotes.
  All of them are edited on screen, saved in .DOCX and .RTF (Word and
  LibreOffice open them) and printed / exported to PDF with footnotes at
  the bottom of the page. In a table Tab / Shift-Tab move between cells and
  Tab in the last cell adds a row.

  WordPerfect 4.2  Shift-F8 1 tab ruler (L C R D, Del clears one, Ctrl-End
                   all), Alt-F7 3/4
                   Column Def / Columns On-Off, Ctrl-F7 footnote create/
                   edit; Reveal Codes shows [Tab Set], [Col Def], [Note].
  WordPerfect 5.1  as 4.2 (tab set is Shift-F8 1 8), plus Alt-F7 2 Tables Create / Edit (insert or
                   delete rows and columns, widths, lines: single, double,
                   none); also on the Layout menu (Alt-=).
  WordStar 3.3     ^OI set tab (# first = decimal), ^ON clear (A = all),
                   ^OF ruler from line, ruler shows ! and #; ^PF footnote;
                   ^KN column mode (then ^KB/^KK mark a box); find option X
                   = regular expression; non-documents get syntax colouring.
  Word 5           Format Tab (L C R D on the ruler), Format Division Layout
                   (newspaper columns), Format Footnote and Jump Footnote
                   (footnote window, F1 moves between text and notes),
                   Library Table (RetroWrite extra), Shift-F6 column select,
                   regex field in Search / Replace.
  Turbo C          Edit > Insert table / Insert footnote; Ctrl-K N column
                   blocks; Ctrl-Q [ / ] match pair; Search dialog has a
                   Regular expression box; Window > Tile / Cascade / New
                   window; Alt-0 window list; Options > Environment has
                   syntax highlighting, line numbers, matching pair.
  PC-Write         F2 edits the ruler (T tab, # decimal, > right, ^ centre,
                   E evenly spaced); F10 N footnote.
  DisplayWrite 4   F5 Format: Tab Settings (L R C D on the scale line),
                   Footnote (F3 when done).
  MultiMate        F9 format line (tab arrows, D decimal), Alt-F4 footnote.
  XyWrite          TS 10,30R,45D,60C tab stops; FN footnote; SER / CVR
                   search / change by regular expression.
  Brief            Alt-C column mark; Ctrl-F6 regular expressions on/off;
                   Ctrl-] match brace; F3 split window (each window has its
                   own cursor); Alt-B buffer list; F10 colour /
                   display_line_numbers.
  QEdit            Alt-K column block; ^OH split window, ^ON/^OP next/prev;
                   Alt-0 file list; find option X = regular expression; Misc
                   menu: syntax colours, line numbers.
  vi               :syntax on|off, :set nu, :set matchparen, % to the
                   partner bracket; :sp / :new / ^W s split, ^W w next
                   window, :close :only; :ls and :b n buffers.

NEW IN 1.63 - PC-OUTLINE AND THE OS/2 ICON EDITOR
  * PC-Outline (/outline): the outliner - headlines indented under one
    another, + for a folded branch, Tab / Shift+Tab to demote and promote,
    Ctrl+Up / Ctrl+Down to move a branch, Gray - / Gray + (F4 / F5) to fold
    and unfold, F9 everything. The outline is the open document, a
    paragraph a headline and its leading tabs its level, so outlines are
    plain indented text files every other look reads.
  * The OS/2 Icon Editor (/iconedit): sixteen colours plus Screen and
    Inverse screen, the icon enlarged with a grid and at its real size,
    pencil, line, box, filled box and fill, undo, flips and shifts, 32 x 32
    or 16 x 16. Icons are saved as Windows .ICO files (Screen becomes the
    transparent part) and as .BMP; .ICO and .BMP files open too.

NEW IN 1.62 - WORDSTAR 2000 AND PC-FILE
  * WordStar 2000 (/ws2000): MicroPro's mnemonic WordStar - ^C copy, ^D
    delete, ^M move, ^F find, ^U undo, ^T text (bold, underline, italic),
    ^L layout, ^Q quit - each opening its menu of letters in the panel at
    the top, over the status line and the ruler. F2 hides the panel.
  * PC-File (/pcfile): ButtonWare's shareware database on dBASE .DBF files -
    the function-key menu, each record as a fill-in form, searches typed
    into a blank form, the table view, sort, and a report into a RetroWrite
    document. ADDRESS.DBF in %APPDATA%\RetroWrite\PC-File to start with.

NEW IN 1.61 - MULTIPLAN AND SPRINT
  * Microsoft Multiplan (/multiplan): the worksheet with numbered rows and
    columns (R3C2), the command menu at the bottom (COMMAND: Alpha Blank
    Copy Delete Edit Format Goto ...) chosen by first letter, and formulas
    written Multiplan's way: SUM(R1C2:R5C2), R[-1]C*2. Sheets are SYLK
    (.SLK) files, which Excel and other spreadsheets still open.
  * Sprint (/sprint): Borland's word processor - the menu bar (File Edit
    Insert Spell Typeset Utilities Window Customize Quit), white on blue,
    the status line with the file, line, column and modes; F2 save, F3 load,
    F5 search, F7 replace, Ctrl-B / Ctrl-I bold and italic, Alt-S spelling.

NEW IN 1.60 - WORD 5.5 AND EXCEL FOR OS/2
  * Microsoft Word 5.5 (/word55): Word for DOS with pull-down menus - File,
    Edit, View, Insert, Format, Utilities, Macro, Window, Help - the
    document in a framed window with its name and a scroll bar, the ruler,
    and the status line with the page, line, column, the {BIU} formatting
    at the cursor and the EX / OT / CL indicators. Ctrl+B / I / U bold,
    italic, underline; Ctrl+L / C / R / J alignment; F7 spelling.
  * Microsoft Excel 2.2 for OS/2 (/excel): the Presentation Manager
    spreadsheet with Excel's menus and formula bar, each sheet (Sheet1,
    Sheet2 ...) in a window of its own; formulas typed with =, F11 a new
    chart, F12 save as. Sheets are 1-2-3 .WK1 or .CSV files.
  * The menu bar clock of the menu-driven DOS looks no longer overlaps the
    last menu when the bar is full.

NEW IN 1.59 - GEM DRAW AND 1ST WORD PLUS
  * GEM Draw (/gemdraw): GEM's object drawing program - lines with
    arrowheads, polylines, rectangles, rounded rectangles, ovals and text,
    each an object you can select again, move, size, restyle, bring to the
    front or send back. Line widths, four line styles, GEM Paint's fill
    patterns, Snap to Grid, Normal / Double Size, Undo. Drawings are GEM
    metafiles (.GEM); File > Export makes a GEM .IMG picture (for GEM Paint
    and Ventura) or an SVG. The GEM Desktop opens .GEM files in it, and its
    Desk menu starts it.
  * 1st Word Plus (/1stword): GST's GEM word processor on the shared
    document - the ruler, the info line, the function key panel (F1 bold,
    F2 underline, F3 italic ... F9 save, F10 quit to the GEM Desktop), and
    its File, Edit, Style, Layout and Options menus.

NEW IN 1.58 - WINDOWS 3.1
  * Windows 3.1 (/win31): the Program Manager on a teal desktop, with its
    Main, Accessories and DOS Applications groups (StartUp minimized).
    Double-click an icon or press Enter: File Manager, Clock, Write and
    Notepad open; the DOS programs (WordPerfect 5.1, Lotus 1-2-3, dBASE IV,
    QBasic, Norton Commander ...) are the RetroWrite looks; Control Panel
    is the settings, Print Manager the Retro Printer, Windows Setup the look
    picker. Tile (Shift+F4), cascade (Shift+F5), File > Run.
  * File Manager: the drive bar, the directory tree and the file list of the
    real disks (Ctrl+C for drive C:, as it was); Enter opens a text file in
    Notepad, a .WRI / .DOC / .RTF in Write, anything else with its program.
  * Notepad (/notepad31): File, Edit, Search, Help; Word Wrap, F5 time and
    date, F3 find next. Write (/write): Character, Paragraph and Document
    menus, proportional type, >> marking each new page, Go To Page (F4).
  * The OS/2 Desktop's Games folder is back (Klondike, Mahjongg, Reversi,
    Chess, Scramble), with the native Linux build (linux/, LINUX-SETUP.md):
    both now build from the same 1.58 source.
  * The Windows 3.1 style - white menus, black sizing borders, navy title
    bars, the system-menu box and arrow buttons - is drawn by the same
    toolkit as the OS/2 looks.

NEW IN 1.57 - THE TIMELINE AND THE RETRO PRINTER
  * Ctrl-Shift-L, then Tab: the looks by year, 1976 (vi) to 1997, with a
    timeline across the top; Left/Right jump a year (or a kind). The view
    you used last is kept.
  * Ctrl-Shift-I, the RETRO PRINTER: the document laid out as printing lays
    it out and put on paper by an Epson FX-80 (9-pin dots), an Epson LQ-500
    (24-pin letter quality), an HP LaserJet II or a Diablo 630 daisy wheel,
    on greenbar tractor feed (bands, tractor holes, perforations), white
    tractor feed or plain sheets, with a fresh or worn ribbon. Saved as a
    PDF or PNG pictures in Documents\RetroWrite Prints (V views it, O opens
    the folder).

NEW IN 1.56 - BOARDS, A SPREADSHEET, COMMUNICATIONS, ARCHIVES, BACKUPS
  * ViSiON-X (/visionx), Telegard (/telegard), Renegade (/renegade) and
    Wildcat! 3 (/wildcat): the WWIV board run as each of them - their
    Waiting For Caller screens, logons (ViSiON-X's Matrix: Login, Apply,
    Check access ...), hot-key menus and prompts, rumors and one-liners.
    Each keeps its own board and answers on its own Telnet port (2325-2328).
  * SuperCalc 5 (/supercalc): the sheet over three status lines, its /
    letters, SUM(A1:A5) formulas, 1-2-3 .WK1 files.
  * Crosstalk XVI (/crosstalk): the status screen and the two-letter
    "Command?" prompt (DIal, GO, BYe, SEnd, RQuest, CApture ...).
  * SHEZ (/shez): a PKZIP shell - open, view, extract, test, add to and
    delete from .ZIP archives.
  * Fastback Plus (/fastback): back up a folder into a backup set, restore
    it (all or tagged files), compare it with the disk.
  * ViSiON-X follows its documentation; the others are built from memory.

NEW IN 1.55 - MORE PROGRAMMER'S TOOLS
  * Turbo Basic 1.1 (/tb): Borland's IDE around the BASIC behind the QBasic
    look - the Edit, Message and Trace windows; Alt+C compiles, Alt+R runs.
  * Clipper Summer '87 (/clipper): a DOS prompt where CLIPPER compiles a
    .PRG, PLINK86 FI links it and its name runs it on the dBASE engine;
    PE edits it.
  * KEDIT 5 (/kedit) and SPF/PC 2 (/spf): the mainframe editors on the PC -
    a command line (LOCATE, CHANGE, FIND, SORT, FILE, SAVE ...), prefix and
    line commands (I, D/DD, C/CC and M/MM with F/P or A/B, repeat, UC/LC),
    KEDIT's current line and SPF's line numbers and PF keys.
  * Multi-Edit 6 (/me): menu bar, a numbered framed window, F2 save, F3
    load, F5/F6 search and replace.
  * Multi-Edit, KEDIT and SPF/PC are built from memory of their screens.

NEW IN 1.54 - MORE DOS WORD PROCESSORS
  * WordPerfect 6.0 for DOS (/wp60): 5.1 with 6.0's text-mode screen - the
    menu bar always on top (File Edit View Layout Tools Font Graphics
    Window Help), the button bar, the ribbon (View menu), the font on the
    status line, and the Ctrl+B/I/U, Ctrl+X/C/V/Z, F10 Save As, Ctrl+F12
    Save, Shift+F10 Open and F5 File Manager keys.
  * WordStar 7 (/ws7): the menu bar and the status line above the ruler,
    WordStar 7's function keys (F9 save, F10 save and close); each menu
    item shows and runs the ^K/^Q/^O/^P keys it stands for.
  * Professional Write 2 (/prowrite), Volkswriter 3 (/volks) and the
    Leading Edge Word Processor (/leading): menu bars, Volkswriter's Esc
    command menu and ruler, Leading Edge's two-line function-key template.
    These three are built from memory of their screens, not from copies.

NEW IN 1.53
  * Outlook: mail is written in the word processor or editor you chose
    last - switching looks in the mail window (Ctrl+Shift+T / Ctrl+Shift+L)
    or in RetroWrite itself carries over to the next message, even with a
    script that still passes a look such as /wp ([Email] Look= in the INI).

NEW IN 1.52 - MORE FOR OUTLOOK
  * Outlook\RetroWrite.bas, an Outlook macro: your text goes in above the
    quoted thread, which keeps Outlook's formatting; subject and recipient
    in RetroWrite's title.
  * Ctrl+Shift+S saves, closes and sends; misspelled words are listed before
    the mail goes back; a draft is kept every minute.
  * Ctrl+Shift+E, the E-MAIL box: signatures (yours and Outlook's), quick
    replies with the sender's first name and the subject filled in, drafts.
    The default signature goes into new messages by itself.
  * *bold* and _italic_ typed in plain text become bold and italic in the
    mail; mail has its own look, window size and place.

NEW IN 1.51 - RETROWRITE AS OUTLOOK'S EDITOR
  * /wait file.txt and /clip: edit a file, or the clipboard's text, for
    another program in a window of its own; the exit code tells the script
    whether you saved. See "RetroWrite as the editor of another program".
  * In that mode: .txt saved in place as UTF-8, paragraphs as single lines,
    spelling as you type, the look's exit key or Ctrl+Shift+Enter saves and
    closes in one step, a reply's quoted thread is read-only and dimmed,
    and /html gives the clipboard simple HTML (bold, italic, lists, links).
  * Outlook\RetroWrite-Outlook.ahk: Ctrl+Alt+E in an Outlook message.

NEW IN 1.50 - GEM PAINT
  * GEM Paint (/gempaint, under "GEM"): Digital Research's black-and-white
    painting program. The tool palette (selection, grabber, text, paint
    bucket, spray can, brush, pencil, line, eraser, hollow and filled
    rectangles, rounded rectangles and ovals), line widths, 24 fill
    patterns, Fat Bits, undo, cut / copy / paste with the Windows
    clipboard, invert and flip, text in five styles. Pictures are GEM .IMG
    files (the format of GEM and Ventura) or .BMP. On the GEM Desktop,
    double-click an .IMG or choose Desk > GEM Paint.

NEW IN 1.49 - WORDPERFECT FOR OS/2, MESA 2, FILE COMMANDER/2
  * WordPerfect 5.2 for OS/2 (/wpos2, under "OS/2"): the Presentation
    Manager WordPerfect. The document on real pages in proportional type,
    the Button Bar (Close, Open, Save, Print, Cut, Copy, Paste, Search,
    Font, Bold, Italic, Indent, Styles, Center, Count), the ruler with its
    Font, Styles and Justification buttons, the status line with the font
    and "Pg 1 Ln 1.00" Pos 1.00"", and WordPerfect's keys: F2 search, F3
    save as, Shift+F3 save, F4 open, F5 print, F7 indent, F9 font.
  * Mesa 2 (/mesa, under "OS/2"): Athena Design's OS/2 spreadsheet. Excel-
    style formulas (=SUM(B2:B5)), a tool bar with Sum, number formats,
    alignment, sort and Chart, the formula bar with its cancel and enter
    buttons, and workbook windows that open maximized. The workbooks are
    the spreadsheet app's: .WK1 and .CSV files, the same formulas as 1-2-3.
  * File Commander/2 (/fc2, under "OS/2"): the Commander for OS/2 - its own
    panels with long names, the [C:\DIR] prompt, a clock, Ctrl+A for file
    attributes and Commands > OS/2 window.

NEW IN 1.48 - NORTON EDITOR, LOTUS MAGELLAN, TELEMATE
  * The Norton Editor 2 (/ne, under "DOS programmer's editors"): Peter
    Norton's small programmer's editor. One reversed status line at the
    top, F3 then a letter for the file commands (E saves and exits, Q
    quits, S saves, L loads, R reads a file in, W writes the block), F4 on
    the first and last line marks a block of lines (Alt+C copies it to the
    cursor, Alt+M moves it, Alt+D deletes it), F5 / F6 find and replace,
    F9 changes a word's case, F10 the menus. F8 is the condensed display:
    only the lines that start in column 1 - a program's function headings
    - to move through, and Enter drops back into the text at that line.
  * Lotus Magellan (/magellan, under "DOS shells"): the file list beside a
    viewer that shows the highlighted file as you move - text, Word .DOC,
    RTF and DOCX as text, anything else as a hex dump. F2 Explore finds
    every file under the directory with the words you type, best match
    first, with the words lit up (Ctrl+N goes to the next one); F3 Gather
    collects the marked files, or the lines Explore found, into a new
    document; F4 Launch opens a text file in the Norton Editor look and
    anything else with its Windows program. "/" or F10 is the Lotus-style
    menu: Copy, Move, Erase, Rename, Mkdir, Filter, Sort, Directory.
  * Telemate 4 (/telemate, under "DOS communications"): the multitasking
    terminal. A menu bar over the terminal (F10, or tap Alt) with
    Terminal, Phone, Xfer, Edit, Back, Option, Window and Help; the editor
    opens in a window over the terminal, which keeps receiving behind it
    (F5 zooms it, Alt+W goes back). The dialing directory, transfers,
    scripts and the call are shared with the other communications looks.

NEW IN 1.47 - QBASIC
  * QBasic 1.1 (/qbasic, under "DOS programmer's editors"): MS-DOS's
    BASIC, editor and interpreter. Write a program in the blue editor
    (keywords turn upper case as you leave a line), Shift+F5 runs it on
    the output screen, Ctrl+Break stops it, F5 continues, F4 shows the
    output again, F2 lists the SUBs and FUNCTIONs, F6 goes to the
    Immediate window for a line run at once.
  * The language: SUB and FUNCTION (arguments by reference, STATIC,
    SHARED), DEF FN, block IF, SELECT CASE, FOR, WHILE, DO, GOTO, GOSUB,
    ON ... GOTO, user TYPEs, arrays, CONST, DATA, INPUT, LINE INPUT,
    INKEY$ with the arrow keys, PRINT USING, ON ERROR / RESUME, files
    (OPEN FOR INPUT, OUTPUT, APPEND; PRINT #, WRITE #, INPUT #), and the
    string and maths functions, with QBasic's number types and messages.
  * The screen: text with COLOR and LOCATE, and the graphics modes 1, 2, 7,
    8, 9, 12 and 13 drawn pixel by pixel - PSET, LINE (B, BF), CIRCLE,
    PAINT, DRAW, GET / PUT, PALETTE, VIEW, WINDOW. PLAY, SOUND and BEEP
    play on the PC speaker.
  * Sample programs: HELLO, GUESS, BOUNCE, SNAKE and MUSIC in
    %APPDATA%\RetroWrite\QBasic.

NEW IN 1.46 - WORD .DOC FILES, INSTALLING, AND THE LOOKS TOGETHER
  * Word 97-2003 .DOC files open in every word-processor look: the text,
    bold, italic, underline, alignment and page breaks (fields show their
    result, table cells become paragraphs). Saving a .DOC writes Rich Text
    under that name, as WordPad did - Word opens it as a document. Saving
    to a read-only file now says so.
  * Installing: "Installed" in the settings (Ctrl-Shift-O), or
    RetroWrite.exe /install, puts RetroWrite in the Start menu and in
    Settings > Apps, per user; Uninstall there removes it and keeps your
    documents and settings.
  * Call your own boards: the dialing directory of every terminal look
    has "This PC: the WWIV board" (localhost:2323) and "This PC: the
    PCBoard board" (localhost:2324, PCBoard's new default port). Turn on
    answering (C at the board's waiting screen), open the board in one
    DESQview window and ProComm Plus or Telix in another, and call it.
  * DESQview: a program in a window has a DOS PC's 80 x 25 screen (zoomed,
    the whole screen), and on a wide screen windows open side by side.
  * GEM: double-click a Ventura chapter (.CHP) on the GEM Desktop and
    Ventura Publisher opens it; Quit in Ventura returns to the desktop.
    The desktop's windows stay where they were while programs run.
  * The look picker lists Q&A with the databases and Norton Utilities
    under DOS utilities.

NEW IN 1.45 - GEM AND PCBOARD
  * GEM Desktop (/gem, under "GEM"): Digital Research's GEM/3 desktop on
    your real disks - the menu bar, the green desktop with the disk icons
    and GEM/2's two windows, showing folders as icons or as text, sorted
    by name, date, size or type. Double-click to open (folders, programs,
    documents); drag icons to the other window, a folder or a disk to copy
    them; Info/Rename, New Folder, Delete (to the Recycle Bin). The Desk
    menu has the Calculator and the Clock; Save Desktop remembers the
    windows.
  * GEM Write: double-click a document (or the GEM WRITE icon) and it
    takes the screen, as GEM programs did - RetroWrite's document in GEM's
    system font with bold, italic and underline as GEM drew them, the
    ruler, alignment, page breaks, Find / Replace, printing. Quit returns
    to the desktop.
  * PCBoard 14.5 (/pcboard, under "DOS bulletin boards"): the WWIV look's
    working board engine running calls as PCBoard did, in a board of its
    own: the sysop's Call Waiting screen, logon by first and last name
    with the password in dots, the new-user questionnaire, the
    "Main Board Command?" prompt with stacked commands (R 5 +, J 2,
    D FILE.ZIP), conferences, public and receiver-only messages with
    PCBoard's message header, the numbered line editor, bulletins, file
    directories with Locate, New and Zippy scans, downloads and uploads
    with the protocols, paging the sysop, and the two status lines at the
    bottom of the sysop's screen. Callers reach it by Telnet or modem
    once C at Call Waiting turns answering on.

NEW IN 1.44 - FOXPRO, PROCOMM PLUS AND DESQVIEW
  * DESQview 2 (/desqview, under "DOS shells"): Quarterdeck's multitasker.
    Every window runs a program - Big DOS (an MS-DOS prompt on your real
    disks: DIR, CD, COPY and the rest built in, other commands run by
    Windows, EDIT FILE and START WP51 open programs in new windows) or any
    of RetroWrite's DOS looks, each on a screen of its own. Tap Alt for the
    DESQview menu: Switch Windows (by number), Open Window (by the
    program's two letters: BD Big DOS, WP WordPerfect ...), Close Window,
    Rearrange (move, size, scroll), Zoom, Mark (copy a rectangle of a
    window's screen, also to the Windows clipboard), Transfer (type it into
    another window) and Quit DESQview. When a program exits, only its
    window closes. Click a window to bring it forward, drag its title to
    move it and its corner to size it.
  * FoxPro 2 (/foxpro, under "DOS databases"): the dBASE engine in FoxPro's
    desktop - the menu bar (F10 or Alt+letter: System, File, Edit,
    Database, Record, Program, Window), the Command window that keeps your
    commands, and the results on the desktop; the same .DBF tables, memos
    and indexes as the dBASE looks.
  * ProComm Plus 2 (/pcplus, under "DOS communications"): the ProComm
    terminal with ProComm Plus's dialing directory, command menu and
    colours (Alt+F5 scripts, Alt+F6 scrollback, Alt+P line settings).
  * RetroWrite Help (Ctrl+Shift+F1) has a topic for each of the three.

NEW IN 1.43 - PC TOOLS DELUXE
  * PC Tools Deluxe 6 (/pctools, under "DOS shells"): Central Point's
    PC Shell and Desktop. PC Shell shows the directory tree and the
    current directory's files of your real disks: Space selects files
    (numbered in the order chosen), then C copy, M move, D delete (to the
    Recycle Bin), R rename, V view (text or hex), E edit, O open with its
    Windows program, X run, A attributes, S search the files for text.
    F7 searches the whole disk for file names, Ctrl+letter changes
    drives, F5 brief / long, F6 sort, F10 the File, Disk, Options,
    Applications, Special, Tree and Help menus (disk information, make /
    rename / remove directory, system information, memory, undelete).
  * Ctrl+Space (or F4) pops up the Desktop: Notepads and Outlines edit the
    RetroWrite document; Databases browses and edits dBASE .DBF files
    (an address book to start with); the Appointment Scheduler shows a
    month, the day's half-hour slots and the to-do list - the same
    appointments and to-do list as the OS/2 Productivity look; the
    Clipboard pastes into the document; the Algebraic (with a tape),
    Financial (N, I%, PV, PMT, FV), Programmer's (hex, decimal, octal,
    binary) and Scientific calculators; and the ASCII table, hotkeys and
    system information.

NEW IN 1.42 - THE OS/2 DESKTOP, COMMAND PROMPTS, AND HELP FOR EVERY LOOK
  * RetroWrite Help in every look: Ctrl+Shift+F1 (or Ctrl+Shift+?) opens
    a help window at the topic for the look you are in - what the program
    was, how it works in RetroWrite, its keys and its own help key. Tab
    lists every topic (one per look, plus the keys every look shares);
    Backspace goes back, Esc closes. In vi and Ventura, which had no F1
    key of their own, F1 opens it too.
  * OS/2 Desktop (/os2desk, under "OS/2"): the OS/2 2.1 Workplace Shell.
    OS/2 System holds Command Prompts, the Productivity applets, System
    Setup (the System Clock and the Color Palette for the desktop) and
    Drives, which opens your real disks in a details view (Enter opens a
    folder, or a file in the System Editor; Backspace goes up).
    Information holds Start Here, a Command Reference and the Master Help
    Index; the Shredder stands guard.
  * Command prompts: OS/2 windows ([C:\] with the help line) and DOS
    windows (C:\>), full screen or not, as many as you like. CD, DIR,
    COPY, MOVE, DEL (asks first for *.*), REN, MD, RD, TYPE, VOL, VER,
    DATE, TIME, ECHO, SET, PATH, PROMPT, CLS, HELP and EXIT are built in,
    with OS/2's messages, and > / >> redirect them. Anything else - and
    any line with a pipe - is run by Windows' own command processor, with
    its output in the window (Ctrl+C stops it). Up/Down recall commands,
    F3 the rest of the last one, PgUp/PgDn scroll back. E file and EPM
    file edit a file in the System Editor or EPM; EDIT in a DOS window
    opens the MS-DOS Editor; START runs a Windows program, or START WP51
    (any look's name) switches to that look.

NEW IN 1.41 - HELP IN THE PRODUCTIVITY FOLDER
  * F1 opens help for the window you are in - every applet, the folder and
    the desktop - in an OS/2-style help window: Index lists every topic,
    Back returns to the last one, Copy to document puts the topic into your
    RetroWrite document. Each applet's Help menu now has Help index,
    General help, Keys help (straight to its keys), Using help and Product
    information. Right-click the desktop for Help too.

NEW IN 1.40 - THE OS/2 PRODUCTIVITY FOLDER
  * OS/2 Productivity (/productivity, under "OS/2"): the applets IBM put in
    OS/2 2.1's Productivity folder, on a Workplace Shell desktop. Double-
    click an icon (or Enter) to open it; the windows move, size, minimize
    and maximize, and several can be open at once. Ctrl+W is the Window
    List and Ctrl+Tab the next window (OS/2's Ctrl+Esc and Alt+Esc belong
    to Windows), Alt+Space the system menu, F3 closes.
  * Planning: the Daily Planner (Ins adds an entry with start and end times,
    a symbol and an alarm; Space marks it done; Left/Right change the day),
    the Monthly Planner, the Calendar (a year at a glance), the Activities
    List and the Planner Archive. The To-Do List sorts by priority, due date
    or task; overdue tasks show in red, and completed ones go to the To-Do
    List Archive. Alarms go off once, daily, on weekdays, weekly, monthly or
    yearly - and for planner entries marked with an alarm - with Snooze.
  * Notes: the Notepad keeps pages of notes (Ctrl+PgDn / PgUp turn them);
    the Sticky Pad tears off yellow notes that stay on the desktop.
  * The Database is a card file of up to eight fields you name (Find, Sort,
    copy a card into your document as an address); the Spreadsheet uses
    =SUM(B2:B5) formulas and saves .WK1 files; PM Chart draws bar, line,
    stacked, pie and XY charts of its data or of a spreadsheet range.
  * Tools: the Calculator with its paper tape, Seek and Scan Files (find
    files by name and text, then open them in the System Editor or EPM),
    Pulse (processor load), the Clipboard Viewer and the Tune Editor (type
    A-G to write notes, Space to play them through the speaker).
  * The data is kept in %APPDATA%\RetroWrite\Productivity. Notepad pages,
    the clipboard, planner days and database cards can be copied into the
    open RetroWrite document.
  * In every OS/2 look, tabbing into a dialog's entry field now selects its
    text, so typing replaces it, as PM did.

NEW IN 1.39 - WWIV IS NOW v4.12, REBUILT FROM WWIV'S OWN SOURCE
  * The WWIV look was rewritten against the WWIV v4.12 source (1990), so it
    behaves as the real board did: the blank WFC screen (? lists the
    commands), the sysop's topscreen at the top (F2 cycles it, F1 edits the
    caller's account, F3-F10 as in WWIV), WWIV's own menus and help
    (MENUS.MSG / MENUSANS.MSG / HELP.MSG), [PAUSE], the space bar aborting
    listings, Ctrl-O help, Ctrl-T the time, macros on Ctrl-D/F/A.
  * Space at the WFC: Y logs on through NN:, F is a fast logon as #1.
    Callers' ANSI is detected (ESC[6n) and WELCOME.ANS shown.
  * The line editor and the full-screen editor match 4.12; transfers use
    Xmodem, Xmodem-CRC, Ymodem, a batch queue and Zmodem; ZIP archives can
    be listed, extracted and made in the transfer section.
  * WFC keys: A answer, B boards, C the INITIALIZATION screen (port, speed,
    Telnet/modem, levels, auto-validation), D directories, E edit a text
    file, F a command prompt, G G-files, I voting, L / Y today's and
    yesterday's log, M / R / W sysop mail, S status, U users, Z the zlog,
    T the Telix look, Q the look picker. With documents: O edits the open
    RetroWrite document in the full-screen editor, P posts it; //LOAD with
    no filename brings it into a message; E while reading extracts a
    message into a new document.
  * Scroll Lock = sysop available for chat (as in WWIV). Passwords are
    stored in plain text, as WWIV did - don't reuse a real one.
  * Fixed: long status messages no longer get cut off at the bottom of the
    screen - they rotate in parts ("->") every three seconds.

NEW IN 1.38 - WWIV 4.24, A BULLETIN BOARD
  * WWIV (/wwiv, under "DOS bulletin boards"): Wayne Bell's BBS as it came
    out of the box, run from the sysop's chair. The WFC ("waiting for
    caller") screen shows today's calls, posts, E-mail and minutes, the
    last log entries, and the sysop's commands. The board lives in
    %APPDATA%\RetroWrite\WWIV and starts with four subs, two file areas,
    G-files, a voting question and you as user #1 (password SYSOP; change
    it in D)efaults).
  * Space logs on at the keyboard (Y for a fast logon as #1, N for the NN:
    prompt like a caller). Then it's the board a caller sees: the [Main]
    prompt with "T - minutes left", ? for the menu, N new-scan, R / S / P
    read, scan titles and post, E-mail and feedback, G-files, the transfer
    section, voting, the auto-message, last callers, defaults and your info.
    Ctrl-C and a digit colours text (WWIV's heart codes).
  * Two editors: the line editor with its ruler (/S save, /A abort, /L list,
    /D, /DL, /RL, /TI, /Q quote, /HELP) and the full-screen editor (choose it
    in D)efaults; Esc for its menu).
  * Callers: A at the WFC answers - over Telnet (port 2323 by default) or a
    modem on a COM port (C sets the port, speed and modem strings). The call
    shows on your screen as it goes out; the bottom line has the caller's
    name, level and time left. F10 chats (the caller can page you with C),
    F5 hangs up, F7 / F8 take away or give five minutes. New callers fill in
    the WWIV application and get SL 10; U)sers at the WFC validates them.
    Downloads and uploads use Xmodem, Ymodem or Zmodem.
  * Sysop's commands at the WFC: B)oards, U)sers, D)irectories, G)-files,
    V)oting, C)onfiguration, E) sysop mail, L)og, S)tatus - or //BOARDEDIT,
    //UEDIT and the rest from the [Main] prompt.
  * With RetroWrite documents: W at the WFC edits the open document in the
    full-screen editor (paragraphs are kept); P posts it on a sub; W while
    reading a message or letter at the keyboard copies it into a new
    document; /LOAD in the line editor brings the document into a message.

NEW IN 1.37 - AMBER PRO INSIDE RETROWRITE.EXE
  * Amber Pro 2.3 (Ami Pro 3, Word Pro and DeScribe 5 interfaces) now
    travels inside RetroWrite.exe - no separate add-on zip or AmberPro
    folder needed. Pick one of its looks (Ctrl-Shift-L, "OS/2 word
    processors - Amber Pro") and RetroWrite unpacks it the first time to
    %LOCALAPPDATA%\RetroWrite\AmberPro (a second or two) and opens your
    document in it; after that it starts at once. A newer RetroWrite.exe
    refreshes that copy by itself.
  * An AmberPro folder next to RetroWrite.exe, or AmberPro= in the INI,
    still wins if you have one.
  * That is why RetroWrite.exe is now about 39 MB. Amber Pro uses the Qt
    libraries (LGPL v3, linked dynamically; see Qt-NOTICE.txt in the
    unpacked folder).

NEW IN 1.36 - DESCRIBE WORD PUBLISHER (BUILT IN)
  * DeScribe Word Publisher 4 (/describe4, under "OS/2"): the OS/2 word
    publisher, now built into RetroWrite rather than run as Amber Pro's
    separate program. /describe and the look list's "DeScribe 5 (Amber
    Pro)" hand the document to Amber Pro (built in since 1.37). Pages are set as they
    will print - real fonts at real sizes, margins, headers and footers -
    by the same typesetter as /ventura, on the documents every other look
    edits (DOCX, RTF, WPD, TXT ...).
  * The style bar: paragraph style (Normal, Title, Heading 1-4, Quote),
    face, size, Bold / Italic / Underline and the four alignments; the
    ruler shows the indents. Text > Font sets the face (Times New Roman,
    Arial, Courier New) and size; headings and the title scale from it.
  * Keys: Ctrl+B/I/U, Ctrl+Space normal, Ctrl+L/E/R/J alignment,
    Ctrl+Enter page break, Ctrl+Z/Y undo/redo, Ctrl+F find, Ctrl+H replace,
    Home/End go to the start and end of the line on the page.
  * View zooms 75-200%; Page > Header / Footer ([P#] is the page number);
    File > Print sets each page at 200 dpi for any Windows printer.

NEW IN 1.35 - PARADOX FOR OS/2
  * Paradox for OS/2 (/pdxos2, under "OS/2"): Paradox as it ran in a
    window on the OS/2 2.x desktop - the teal desktop and its icons, and a
    Presentation Manager text window holding the full Paradox of /paradox:
    the same tables, queries by example, forms, reports and scripts, in the
    same working directory.
  * The window's maximize button (or a double-click on its title) fills the
    desktop and gives Paradox more rows and columns to work in; minimize
    minimizes RetroWrite; a double-click on the system menu closes.

NEW IN 1.34 - VENTURA PUBLISHER
  * Ventura Publisher 2 (/ventura, under "GEM"): the desktop publisher as
    it looked under Digital Research's GEM - the menu bar, the side-bar
    with the four mode icons, the addition button, the assignment list and
    the current selection box, rulers, and the page set in real type. It
    opens on a sample newsletter (%APPDATA%\RetroWrite\Ventura\SAMPLE.CHP).
  * Frame mode (Ctrl+U): select, move and size frames with the mouse (the
    arrows nudge); Add New Frame and drag one out; click a file in the list
    to put it in the selected frame. Body text flows around frames.
  * Paragraph mode (Ctrl+I): click a paragraph, then a tag (or F2-F10). The
    Paragraph menu sets a tag's font, alignment and indents, spacing,
    breaks and ruling lines; Update Tag List adds, renames and removes tags.
    Change a tag and every paragraph wearing it changes.
  * Text mode (Ctrl+O): edit in place - type, Enter, Backspace, Del, arrows,
    select with Shift or the mouse; Bold, Italic, Underline and Normal in
    the list. Del cuts, Shift+Del copies, Ins pastes (Ctrl+X/C/V too);
    Ctrl+Z undoes.
  * Graphic mode (Ctrl+P): lines, boxes and circles; Line and Fill
    Attributes.
  * Views: Reduced (Ctrl+R, the whole page), Normal (Ctrl+N), Enlarged
    (Ctrl+E), Facing Pages. PgUp/PgDn turn pages, Ctrl+G goes to one,
    Ctrl+W hides the side-bar. Chapter menu: page size and orientation,
    headers and footers ([P#] = page number), Insert Page; Frame menu:
    margins and columns of the base page, sizing, ruling box.
  * Files: a chapter (.CHP) lists its text files and pictures; the style
    sheet (.STY) holds the page layout and the tags; text files are Ventura's
    (@TAG = at a paragraph's start, <B> <I> <U> <D> codes), so any editor can
    change them. Load Text/Picture also takes WordPerfect, Word, WordStar,
    RTF, DOCX ... (kept as Ventura text) and BMP, PNG, JPEG, GIF pictures.
    (Chapters and style sheets are readable text files of this program's
    own; Ventura's were binary.)
  * To Print sends the pages to any Windows printer - Microsoft Print to
    PDF makes a PDF; Save Page as Picture writes a page as a 150 dpi BMP.

NEW IN 1.33 - TELIX
  * Telix (/telix, under "DOS communications"): the terminal with Telix's
    status bar (Alt-Z for Help | emulation | speed and duplex | CP for
    capture | SC while a script runs | Online and the time), its command
    summary (Alt-Z), its dialing directory, and the same connections,
    emulations, transfers, capture and scroll-back as the QModem looks -
    the call stays up when you switch between them.
  * SALT scripts: Telix's own C-like script language. Alt-G runs a .SLT
    file (or put one in a dialing-directory entry's Script field to log
    in automatically). int and str variables, functions, if / else, while,
    do, for, break, continue, return, and the built-ins: cputs cputc cgetc
    cgetct waitfor track track_hit prints printsc printn clear_scr
    status_wind alarm dial carrier hangup send receive capture delay inkey
    inkeyw gets strcat strcpy strlen strcmpi substr strposi strupper itos
    stoi date time and more. _entry_name, _entry_user and _entry_pass hold
    the entry being called. Errors give the file and line.
  * LOGIN.SLT in %APPDATA%\RetroWrite\Comm is a sample log-in script; the
    QModem looks' Alt-G runs .SLT files too.

NEW IN 1.32 - NORTON UTILITIES
  * The Norton Utilities 5.0 (/nu, under "DOS utilities"): NORTON.EXE's
    menu - the commands by topic or by name on the left, what the
    highlighted one does on the right - and each utility working on this
    computer's own disks:
  * Disk Doctor: a read-only check of a drive - the volume, the boot
    record (when Windows allows it), allocation, every directory, and on
    request a surface test that reads every file. Nothing is changed.
  * UnErase: the Recycle Bin - name, size, when it was erased and where it
    came from. U puts a file back; Enter shows it in the Disk Editor.
  * Speed Disk: the drive map and which files under a folder are in more
    than one piece; F lists them, O opens Windows' Optimize Drives.
  * Disk Editor: a file in hex and ASCII. Type over bytes in either column
    (changed ones show in yellow), Ctrl+W writes them back, Ctrl+U undoes,
    Ctrl+S finds text or hex bytes, Ctrl+G goes to an offset.
  * File Attributes: Archive, Read-only, System and Hidden, on and off.
  * File Find: by name (wildcards, several at once) and by text inside, in
    a folder and below; the list is grouped by directory as FileFind did.
  * NCD: the directory tree drawn sideways, speed search as you type,
    Enter changes to the directory; F6 rename, F7 make, F8 remove.
  * System Info: the system summary, the Computing Index (this computer
    against an IBM PC/XT), disks and memory.
  * Long jobs (File Find, Disk Doctor, NCD's scan) run in the background
    of the screen; Esc stops them.

NEW IN 1.31 - Q&A
  * Q&A 4 (/qa, under "DOS databases"): Symantec's database and word
    processor with the Intelligent Assistant. The main menu (File, Report,
    Write, Assistant, Utilities) opens on a sample CUSTOMER file.
  * File: Design a form by typing it - every word ending in a colon is a
    field. Add data with F10; Search/Update with a retrieve spec typed
    into the form (Smith, ..ton.., Sm.., >100, 1/1/89->6/30/89, /Smith),
    F10/F9 through the matches, Alt-F6 for a table, F3 to delete. Mass
    update, Remove and Copy work the same way.
  * Report: a retrieve spec, then the Column/Sort spec - type 1, 2, 3 in
    the fields to show, AS/DS to sort, T total, A average, C count. Each
    report is kept by name beside the file.
  * Write: a letter with *Name* style fields; Print merges it with a file
    - one letter per form with a page break between - to print, view or
    keep. LETTER is the sample.
  * Assistant: ask in plain English - "Show me the names and cities of the
    customers in Ohio who owe more than 500, by name", "How many customers
    are in Ohio?", "Who owes the most?". It says back what it will do
    ("Shall I do the following?") before it does it, and names the words
    it didn't know; Teach adds your own (owe = Balance).
  * Files live in %APPDATA%\RetroWrite\QA.

NEW IN 1.30 - VISICALC
  * VisiCalc (/visicalc, under "DOS spreadsheets"): the first electronic
    spreadsheet, as it was on the IBM PC - the status line (the cell,
    (L)abel or (V)alue, its contents), the prompt line and the edit line
    at the top, the column letters and row numbers in inverse below.
  * A letter (or ") starts a label, a digit or + - . ( @ a value: +A1*2,
    @SUM(B5...D5). While typing a value the arrow keys point at cells and
    write their coordinates in; a period makes a range (A1...A5).
  * > goes to a cell, ! recalculates, ; switches windows, and / gives
    the commands: Blank, Clear, Delete and Insert (rows/columns), Edit,
    Format (General, Integer, Left, Right, $, and * for a bar of
    asterisks), Global (column width, recalculation order and mode,
    format), Move (a row or column), Print (to the printer or a .PRF
    file), Replicate (asking N for no change or R for relative for each
    reference, the way VisiCalc did), Storage (Load, Save, Delete, Quit),
    Titles (H V B N), Window (Horizontal, Vertical, 1, Sync, Unsync) and
    /- for a repeating label (/-= draws a line).
  * Files are VisiCalc's .VC format, kept in %APPDATA%\RetroWrite\
    VisiCalc; /SL BUDGET loads the sample. Labels don't spill into the
    next column - as in VisiCalc, a long title takes two cells.

NEW IN 1.29 - dBASE IV CONTROL CENTER
  * dBASE IV (/dbase4, under "DOS databases"): the Control Center - the
    catalog's files in six panels, Data, Queries, Forms, Reports, Labels
    and Applications, each with <create> at the top; the file in use
    sits above the panel's line. Enter uses a file (or offers Close /
    Modify / Display data), F2 shows the data, Shift+F2 designs, Shift+F9
    makes a Quick Report, F10 opens the Catalog / Tools / Exit menus.
  * Data: Browse (a row per record) and Edit (F2 switches) - type over a
    field, PgDn past the end adds a record, Ctrl+U marks it deleted;
    Records / Organize (index, order, erase marked) / Go To menus. The
    database design screen sets field names, types, widths, decimals.
  * Queries: Query By Example on the file skeleton - under a field type
    >100, "MA", $"son", Like "S*", Asc or Dsc; F5 puts fields in the
    view; F2 shows the result, Ctrl+End saves the query (.QBE).
  * Forms: a Quick layout to start, then move fields and text with the
    arrows, add fields (F5) and text (Ins); the form is used for Edit.
  * Reports: a title, the fields, a group field and totals - previewed
    on the screen, Ctrl+P prints. Labels: up to five lines of dBASE
    expressions, three across.
  * Applications are .PRG programs: they run at the dot prompt. Exit,
    Exit to dot prompt opens the dBASE III PLUS look's dot prompt with
    the same files in use (the two looks share the engine).
  * The catalog is %APPDATA%\RetroWrite\dBASEIV, with CUSTOMER.DBF, a
    query, a form, a report, mailing labels and a program to start.
    (Queries, forms, reports and labels are kept in RetroWrite's own
    text format under dBASE IV's file extensions.)

NEW IN 1.28 - TURBO PASCAL
  * Turbo Pascal 5.5 (/tp, under "DOS programmer's editors"): Borland's
    IDE - the Edit window with its status line, the Watch window, the
    menus (File Edit Run Compile Options Debug Break/watch) and the
    function-key line. Programs really compile and run.
  * Ctrl+F9 runs the program on the user screen (it waits for a key at
    the end; Options turns that off; Alt+F5 shows the screen again). A
    compile error puts the cursor where it is, with "Error 85: ";"
    expected." in the status line; a runtime error ("Runtime error 200:
    Division by zero") does the same. Ctrl+Break stops a program.
  * The debugger: F7 traces into procedures, F8 steps over them, F4 runs
    to the cursor, Ctrl+F8 sets a breakpoint (a red line), the execution
    bar shows the next line to run. Ctrl+F7 adds a watch - the Watch
    window shows its value as you step; Ctrl+F4 evaluates an expression,
    Ctrl+F3 shows the call stack, Ctrl+F2 resets the program.
  * The language is Turbo Pascal's core: CONST/TYPE/VAR, procedures and
    functions with VAR parameters, nesting and recursion, FORWARD,
    integer/longint/real/boolean/char/string[n], enumerations, ranges,
    arrays of any dimensions and index types, records and WITH, CASE,
    sets in IN tests, Break/Continue/Exit/Halt; Write/WriteLn with
    :width:decimals, Read/ReadLn, the string and math routines, Random,
    and the Crt unit (ClrScr, GotoXY, TextColor, Delay, KeyPressed,
    ReadKey). Not there: files, pointers, objects, units of your own.
  * The editor uses the Turbo/WordStar keys (Ctrl+Y, Ctrl+K B/K/C/V/Y,
    Ctrl+Q F/A, Ctrl+L). F3 loads from %APPDATA%\RetroWrite\TurboPascal,
    where HELLO, PRIMES, HANOI, GUESS, SORT and COLORS.PAS are waiting.

NEW IN 1.27 - XTREE GOLD
  * XTree Gold (/xtree, under "DOS shells"): the disk as a directory
    tree. The tree fills the top of the screen, the current directory's
    files the bottom, and the statistics run down the right - free
    space, the files and bytes logged, matching the filespec, tagged,
    and the current directory. Commands are the capital letters on the
    two lines at the bottom; Enter goes into a full file window.
  * Tree: Available, Delete (an empty directory), Filespec (*.TXT *.DOC),
    Log (another disk or directory), Makedir, Print (the tree), Rename,
    Showall (every logged file matching the filespec in one list),
    Tag / Untag (Ctrl+T / Ctrl+U the whole branch), Volume, eXecute.
    + logs one more level, * the whole branch, - collapses it; a > after
    a name means it has subdirectories folded away.
  * Files: Attributes (+r -h ...), Copy and Move (as *.BAK style names,
    to a directory), Delete (to the Recycle Bin), Edit (in RetroWrite),
    Print, Rename, Tag / Untag, View (text, or hex for binary files - H
    switches) and eXecute (opens it); Ctrl+ the letter does it to every
    tagged file. Alt+S sorts by name, extension, date or size.

NEW IN 1.26 - MICROSOFT WORKS FOR DOS
  * Microsoft Works 2 (/msworks, under "DOS integrated software"): the
    word processor, spreadsheet, database and communications in one
    program. Create New File picks the kind; each document fills the
    screen in its own window (Window menu or Ctrl+F6 between them).
    Alt or F10 opens the menu bar, or click it; dialog boxes have
    fields, lists, (o) option buttons, [X] check boxes and < OK >.
  * Word processor: the RetroWrite document under a ruler. Ctrl+B/U/I,
    Ctrl+Space plain, Ctrl+L/E/R/J alignment; F8 selects, F3 moves and
    Shift+F3 copies the selection to where you press Enter; search,
    replace, spelling, thesaurus, word count; saved as .RTF.
  * Spreadsheet: the 1-2-3 worksheet with formulas typed the Works way -
    =SUM(B2:B5), =B2*1.05 - shown in the formula bar. An arrow key
    stores the entry and moves; F2 edits; Shift+arrows or F8 select;
    Format sets Fixed/Dollar/Comma/Percent and widths; Edit inserts and
    deletes rows and columns and fills right/down; Sort Rows. F10 (View
    Chart) charts the selection - bar, stacked bar or line. Saved .WK1.
  * Database: .DBF tables. Form view and List view (F9); type into a
    field, Enter or Tab stores it; PgDn past the last record adds one.
    Query Define takes a condition per field (Smith, >100, <>CA, A*,
    <=12/31/89); Insert Field, Delete Field, Sort, Search, and a Report
    with totals of number fields.
  * Communications: the terminal of the QModem looks - Connect Dial to a
    telnet address or a dialing-directory entry, Hang Up, Send Text.
  * Files live in %APPDATA%\RetroWrite\MSWorks (with ADDRESS.DBF and
    BUDGET.WK1 to start); a .DBF, .WK1 or .RTF opened with /msworks opens
    in its own window.

NEW IN 1.25 - QUICKEN
  * Quicken 4 for DOS (/quicken, under "DOS personal finance"): Intuit's
    checkbook program. The Main Menu leads to Use Register, Write/Print
    Checks, Create Reports, Select Account and Set Preferences.
  * The register: two lines per transaction - date, number, payee,
    payment, cleared, deposit and the running balance; memo and category
    below. Enter or Tab goes field to field and records at the end;
    Ctrl+Enter or F10 records at once. + and - change the date and the
    check number. QuickFill finishes payees and categories as you type,
    and a memorized payee brings its category and amount along.
    Alt+P/E/S/R/A pull down the menus: Ctrl+S splits a transaction
    among categories, Ctrl+C is the Category and Transfer List, Ctrl+M /
    Ctrl+T memorize and recall, Ctrl+D delete, Ctrl+V void, Ctrl+F find,
    Ctrl+G go to a date, Ctrl+O a calculator.
  * Accounts: bank, credit card, cash, other asset, other liability.
    [Savings] in the category is a transfer - the other side appears in
    the Savings register and follows any change. Categories have
    subcategories (Auto:Fuel), income/expense and tax-related flags.
  * Write Checks: a check on the screen with the amount written out in
    words; " in the address copies the payee. Ctrl+P prints the waiting
    checks and numbers them in the register.
  * Reconcile: the statement's balances, service charge and interest,
    then mark what cleared; the summary shows the difference and offers
    an adjustment if it doesn't come to zero.
  * Reports: cash flow, itemized categories, tax summary, net worth,
    missing checks, transactions - on the screen, then to the printer,
    a disk file or a RetroWrite document.
  * Everything is saved as it is recorded, in QIF (the Quicken
    Interchange Format) in %APPDATA%\RetroWrite\Quicken\QDATA.QIF, which
    starts with a sample household. A .QIF opened with /quicken becomes
    the file; Set Preferences, File Activities exports, imports, backs up.

NEW IN 1.24 - IBM WORKS
  * IBM Works (/works, under "OS/2"): the integrated program of the
    OS/2 Warp BonusPak. Its main window offers the parts as big buttons -
    Word Processor, Spreadsheet, Database, Report Writer, Calendar, Phone
    Book, To-Do List, Open a document - and each document then fills the
    window with its own menu bar. The Window menu (or Ctrl+F6) goes
    between the open documents and the main window; File New makes any
    kind, File Open opens .TXT/.RTF/.DOCX, .WK1/.WKS/.CSV and .DBF.
  * Word processor: the same document every look edits, shown on a page
    in a proportional face with a ruler: Ctrl+B / I / U, Ctrl+Space
    normal, Ctrl+L / E / R / J alignment, indents, font size, find and
    replace, word count, date and time. .RTF and .DOCX keep formatting.
  * Spreadsheet: the 1-2-3 worksheet with formulas written the Works way
    - =SUM(B2:B5), =AVG(C2:C9), =B2*1.05 - and the arrow keys pointing
    at cells while a formula is typed (":" anchors a range). Number
    formats, alignment, widths, sort, fill down / right, insert and
    delete rows and columns, and Chart (F11): bar, line, XY, stacked or
    pie from the selection, with titles.
  * Database: .DBF tables (the Paradox look's kind) in a form view or a
    list view (F9 switches); type into a field, Ins adds a record, find,
    sort, define fields. The Report Writer picks the fields, sorts,
    groups with subtotals and adds grand totals, then shows the report
    on a page; File Print prints it on the Windows printer.
  * Calendar: a month of appointments with the day's list beside it.
    Phone Book: cards with letter tabs. To-Do List: tasks with
    priorities and due dates, Space checks one off, overdue ones are red.
    They are kept as you go in %APPDATA%\RetroWrite\IBMWorks, with a
    sample letter, budget and inventory database.

NEW IN 1.23 - LOTUS 1-2-3/G
  * Lotus 1-2-3/G (/123g, under "OS/2"): the Presentation Manager 1-2-3.
    One frame holds a desktop of worksheet windows - each a file of its
    own - and graph windows; Window Tile / Cascade / Next window
    (Ctrl+F6) arrange them, the title bars move them, double-click or
    the button maximizes one.
  * The 1-2-3 menu is the menu bar: Worksheet Range Copy Move File Print
    Graph Data Utility Quit (and Window, Help). "/" or F10 opens it as in
    1-2-3, Alt+letter goes straight to a menu; where 1-2-3 prompted,
    1-2-3/G asks in a dialog box, with the selected range filled in.
  * The control line shows the address box, the contents box (with the
    cell's format) and the mode indicator: Ready, Value, Label, Edit,
    Point, Menu. Type numbers, labels and formulas as in 1-2-3; while a
    formula is being typed the arrow keys (or a click) point at cells, "."
    anchors a range, F4 cycles $ references. F2 edits, F5 goes to, F9
    calculates, End then an arrow goes to the edge of the data; Shift+
    arrows or dragging select a range, Del erases it.
  * The worksheets are the same as the 1-2-3, Quattro Pro and Symphony
    looks' (formulas, @functions, formats, names, sort, fill); files open
    and save as .WG1 (1-2-3/G's name for them; inside they are 1-2-3 .WK1
    records), .WK1, .WKS, .WQ1 and .CSV. Copy and paste keep formulas
    within a worksheet, the cells' contents between worksheets, and tab-
    separated text with other programs.
  * Graph View (F11) opens a graph window: line, bar, XY, stacked bar or
    pie, titles, legends and grid lines. With no graph ranges set it
    graphs the selection: the first column labels the X axis and a first
    row of labels names the series.

NEW IN 1.22 - EPM, THE OS/2 ENHANCED EDITOR
  * EPM (/epm, under "OS/2"): the editor of OS/2 2.0 to Warp 4, in a
    Presentation Manager window with File Edit Search Options Command
    Ring Help menus, a status line (line, column, files in the ring,
    Insert/Replace, Modified, the kind of mark) and a message line.
  * Every open file is in the ring: F12 / F11 or the rotate buttons at
    the right of the status line go round it, Ring List ring picks one,
    F8 edits another file into it, F3 quits a file, F4 saves and quits,
    F2 saves, F7 renames.
  * The E marks stay put while the cursor moves: Alt+Z character mark,
    Alt+L line mark, Alt+B block (column) mark, then Alt+C copies the
    marked text to the cursor, Alt+M moves it, Alt+O overlays a block,
    Alt+D deletes, Alt+U unmarks, Alt+F fills with a character, Alt+Y /
    Alt+E go to its start / end - from one file of the ring into another.
    Shift+arrows and the mouse make a character mark too; Ctrl+Ins,
    Shift+Del, Shift+Ins use the clipboard; Ctrl+F1 / Ctrl+F2 upper and
    lower case; Ctrl+F7 / Ctrl+F8 shift the mark left / right.
  * Alt+W marks a word, Alt+J joins lines, Alt+S splits one, Alt+P
    reflows a paragraph to the margins, Ctrl+K duplicates a line,
    Ctrl+Backspace deletes one, Ctrl+E erases to the end.
  * Ctrl+S search (and replace) dialog, Ctrl+F find next, Ctrl+C change
    next. Ctrl+I or Esc opens the command dialog, with the earlier
    commands in a list: a line number, TOP, BOT, /text/, C /old/new/*,
    E file, SAVE, FILE, QUIT, NAME, SORT [R] (a block mark sorts by its
    columns), UPPERCASE, LOWERCASE, MARGINS, TABS, ADD (sums the marked
    numbers), PRINT, VER, DIR (a listing in the ring: Alt+1 edits the
    file on a line) and OS2 command (its output becomes a file of the
    ring).
  * Options Preferences: tabs, margins, font size; the status line,
    message line, scroll bars and rotate buttons can be turned off.

NEW IN 1.21 - PARADOX
  * Paradox 3.5 (/paradox, under "DOS databases"): Borland's relational
    database. The Main menu runs across the top (View Ask Report Create
    Modify Image Forms Tools Scripts Help Exit), the mode at the right;
    choose with the arrows and Enter or the first letter, Esc backs up,
    F10 brings the menu back. Tables are .DBF files (the dBASE look opens
    the same ones) with a .PXS beside each for Paradox's long field names,
    field types (A1..A255, N, $, D, S) and key fields. CUSTOMER, ORDERS,
    STOCK and a script are there to start with.
  * The workspace holds table images (record numbers down the left):
    View puts one there; F3/F4 move between images, F7 flips to the
    standard form, F8 clears an image, Alt-F8 all of them, Ctrl-R rotates
    a column, Ctrl-Z zooms to a value (.. wildcards), Alt-Z the next.
    Image: TableSize, ColumnSize, Zoom, Move, Graph (a bar graph of the
    column the cursor is in).
  * F9 edits (Alt-F9 coedits, saving each record): type, Backspace,
    Ctrl-Backspace erases a field, Alt-F5 field view, Ins and Del add and
    remove records, Ctrl-D ditto, Ctrl-U undo; keyed tables stay in key
    order and refuse a duplicate key. F2 DO-IT! saves; F10 Cancel puts
    the table back. Modify DataEntry types new records into ENTRY and adds
    them on DO-IT! (duplicates go to KEYVIOL); Modify Sort numbers the
    fields (2D for descending) into the same or a new table; Create and
    Modify Restructure fill in a STRUCT table (* marks key fields).
  * Ask: Query By Example. F6 checks a field for the ANSWER table
    (Alt-F6 check plus keeps duplicates, Ctrl-F6 descending, Shift-F6
    group by); type conditions (Smith, S.., ..ith, >100, <=12/31/26,
    not MA, MA or CO, blank, today - 30, like Smyth; commas for AND,
    more rows for OR); F5 then a name makes an example element, which
    joins tables (the same example in CUSTOMER's and ORDERS' Cust ID)
    and feeds calculations: calc _q * _p as Total, calc sum, calc count,
    calc average, max, min. Insert, Delete and Find in the table's column
    and "old, changeto new" change tables (INSERTED, DELETED, CHANGED).
    F2 DO-IT! runs the query.
  * Report Output prints the standard report to RetroWrite, the screen
    or a file. Tools: Rename, Copy, Delete, Info (Structure, Inventory),
    ExportImport (comma-separated text), More (Add, Subtract, Empty,
    Directory, ToDOS). Scripts: BeginRecord / End-Record, Play,
    RepeatPlay, QuerySave and Editor; Alt-F3 records the instant script
    and Alt-F4 plays it. Scripts are text: {menu choices}, key names
    (Do_It!, Right, Enter ...), "typed text" and Query ... Endquery.

NEW IN 1.20 - FIRST CHOICE
  * PFS:First Choice (/firstchoice, under "DOS integrated software"):
    Software Publishing's integrated program, run from its numbered Main
    Menu - Create a document, a database, a spreadsheet or a graph, Get a
    file, Access another computer, Remove a file. Type the number or use
    the arrows; Esc goes back a step, F10 continues, F1 is help.
  * The database is the PFS forms database: design the form by typing it
    on a blank screen - every "Label:" starts a field, which runs to the
    next label. Add records on the form (F10 adds each one); search by
    typing into the same form: Smith (whole field), ..ton.. (contains),
    Sm.. (starts with), >100 <100 >= <=, 1/1/26->6/30/26 (a range of
    numbers, dates or text) and /Smith (not). F10 goes through the
    matches, F9 back, F7 removes. Also a table view of the records, sort
    (add  d  for descending), remove records, change the form design
    (a field moved on the form keeps its data; a renamed one starts
    empty) and a printed report, which arrives as a RetroWrite document.
    Databases save as .FOL text files; a sample ADDRESS.FOL is there to
    start with.
  * Documents use RetroWrite's editor (F10 Features: save, print, search
    and replace, word count, bold, underline). Spreadsheets use the 1-2-3
    worksheet (formulas, @functions, formats, .WK1 files); highlight a
    range and choose Graph for a bar, line or pie graph. Access another
    computer is the same telnet / modem terminal as the communications
    looks, with their dialing directory.
  * Files live in %APPDATA%\RetroWrite\FirstChoice; Get a file lists
    them by kind, and O names another folder or file.

NEW IN 1.19 - THE NORTON COMMANDER
  * The Norton Commander 3.0 (/nc, under "DOS shells"): the two blue
    panels over your real disks, the DOS prompt under them and the
    function-key bar. Brief (three columns of names) or Full (size, date,
    time) panels, a mini status line, free space in the border.
  * Tab switches panels; Enter goes into a directory, runs a program or
    opens a document with its Windows program; Ins selects, gray + - *
    select, unselect and invert groups. F3 views (text or hex, wrap,
    search), F4 edits with the Commander's own editor (F2 saves), F5
    copies, F6 renames or moves (to the other panel's directory unless
    you type another), F7 makes a directory, F8 deletes (a directory with
    files asks again), F9 pulls down the Left / Files / Commands /
    Options / Right menus, F10 quits.
  * Alt-F1 / Alt-F2 change the drive of a panel, Alt-F7 finds files,
    Alt-F8 the command history, Alt-F10 the directory tree, Ctrl-L disk
    information, Ctrl-Q quick view, Ctrl-U swaps the panels, Ctrl-P and
    Ctrl-F1 / Ctrl-F2 turn panels off, Ctrl-F3..F7 sort, Ctrl-R re-reads,
    Ctrl-Enter puts the file name on the command line; Commands Compare
    directories selects what differs.
  * Commands typed at the prompt run with cmd.exe in the panel's
    directory; their output is on the user screen (Ctrl-O). cd, drive
    letters, cls and exit work on the panels themselves. Programs that
    wait for keyboard input belong in a console window (F2 User menu:
    Command prompt here).

NEW IN 1.18 - FRAMEWORK II AND SIDEKICK
  * Framework II (/framework, under "DOS integrated software") is
    Ashton-Tate's integrated program built on FRAMES laid out on a
    desktop: word, spreadsheet, database, graph, outline and empty
    frames, each with its label in the border.
  * The desktop: arrow keys choose the nearest frame in that direction
    (Tab steps through them); Enter or + goes IN to a frame, Esc or the
    keypad - comes back OUT. F6 zooms a frame to the whole screen, F7
    moves it (arrows) and sizes it (Shift+arrows), F2 edits its label,
    F3 copies it, Del deletes it. The mouse picks frames and menus.
  * Menus on the top line - Disk Create Edit Locate Frames Words Numbers
    Graphs Print DOS - with F10 or Ctrl + the first letter (Ctrl-O for
    DOS); Ctrl-S saves.
  * Word frames: wrapped text; Shift+arrows (or F5 then arrows) highlight;
    F3 copies and F4 moves the highlight (Enter where it goes); Words
    menu: Search, Replace, Word count, Insert date.
  * Spreadsheet frames use the spreadsheet app's engine: formulas,
    @functions, formats (Numbers menu), column widths, insert / delete
    rows and columns, sorting, F3 / F4 copy and move ranges; they import
    and export .WK1 (and .CSV).
  * Database frames: field names across, one record per row; Ins adds a
    record, Del deletes one, Edit Field names changes the fields; export
    as CSV.
  * Graph frames draw a range of a spreadsheet frame - labels in its
    first column, numbers beside them - as a bar, stacked bar, line or
    pie graph, and follow the numbers as they change. F9 (or Create
    Graph) graphs the highlighted range.
  * Outline frames hold frames as numbered entries (1, 1.1, ...): Enter
    opens an entry, Ins adds one, Del deletes, Alt-Up/Down reorders;
    inside an outline, Create makes new entries.
  * Locate finds text in every frame (and Go to frame by its label);
    Print sends a frame, or the whole desktop, to the printer, a
    RetroWrite document or a text file.
  * Files: the whole desktop is one .FWX file (RetroWrite's own format;
    real Framework .FW2/.FW3 files are not read). The first start makes
    a sample desktop in %APPDATA%\RetroWrite\Framework.
  * SideKick (Borland, 1984) pops up over every look: tap Ctrl+Alt (the
    two keys alone, as SideKick was called from any program) or press
    Ctrl-Shift-K. Its main menu: F1 Help, F2 Notepad (NOTES.TXT; F4
    copies the screen under SideKick into it), F3 Calculator (decimal,
    hex, binary, memory; P pastes the result into the program under
    SideKick), F4 Calendar (Enter: that day's appointment book, half-hour
    slots, kept in APPOINT.TXT), F5 Dialer (numbers from PHONE.DIR and
    the ones on the screen under SideKick; dials a voice call through
    the modem set up in the communications looks), F6 ASCII table
    (Enter pastes the character), F7 Setup. Esc puts it away. Files are
    in %APPDATA%\RetroWrite\SideKick.

NEW IN 1.17 - LOTUS SYMPHONY
  * Lotus Symphony (/symphony, under "DOS integrated software") puts the
    1-2-3 worksheet into Symphony's windows. Each window has a name (shown
    at the bottom right) and a type (shown at the top right when ready):
      SHEET  the worksheet, with 1-2-3's keys and Symphony's menu (F10 or
             /): Copy Move Erase Insert Delete Width Format Range Graph
             Query Settings
      DOC    word processing; the text lives in the worksheet, one
             paragraph per cell down a column (Window Settings Restrict
             picks the cell), so SHEET windows see it as long labels. F10:
             Copy Move Erase (highlight the block, Enter) Search Replace
             Format Page Line-Marker
      GRAPH  draws the current graph (F10 sets it up as 1-2-3's /Graph)
      FORM   a data-entry form: type field names down a column in a
             SHEET window ("Name", "Phone:L:14", "Amount:N:10"), then in
             a FORM window F10 Generate. Records go into a database range
             below; PgUp/PgDn move between records, Enter on the last
             field goes on to a new one, Del deletes; Criteria finds,
             Record-Sort sorts, Initialize empties it.
      COMM   the communications session of the terminal looks: F10 Phone
             Call / Answer / Hangup, Login (script), Transmit-Range,
             Capture to a worksheet range or a file, File-Transfer,
             Settings (terminal emulation, echo).
  * Keys: F9 SERVICES (Window Use / Create / Delete / Settings / Rename,
    File, Print, Configuration, New, Exit), F10 MENU, Alt-F10 TYPE
    (change the window's type), Alt-F9 SWITCH (back to its previous
    type), F6 WINDOW (the next window), F8 CALC.
  * The worksheet is the same one Lotus 1-2-3 and Quattro Pro show:
    switch looks and the text, forms and data are all there; .WK1 files
    keep it (window definitions are kept for the session only).
  * Not in this version: windows smaller than the screen (every window
    is shown zoomed), macros and the learn range, add-in applications.

NEW IN 1.16 - THE TERMINAL PROGRAMS GO ON-LINE
  * QModem 4.5, QModemPro, PC-Talk III and ProComm are now working
    communications programs. They start on the terminal screen with the
    program's own status line; Alt-V still opens the editor (and Alt-D
    there returns to the terminal).
  * Connections: Telnet (with option negotiation: binary, echo, window
    size, terminal type), raw TCP, a modem on a COM port (init string,
    ATDT dialing, CONNECT / BUSY / NO CARRIER, redial with a delay and a
    number of tries, DTR hang-up) or a direct serial line. Host mode
    (Alt-Q) waits for a Telnet caller on a port.
  * Emulations: ANSI-BBS (code page 437, ANSI music played on the
    speaker, iCE colours), VT100, VT102, Avatar/0+ and TTY; Alt-T
    switches. Scrollback (Alt-B or Shift-PgUp), capture file (Alt-L),
    local echo (Alt-E), clear screen (Alt-C), send break (Alt-K).
  * The dialing directory (Alt-D): entries with address, type,
    emulation, protocol, log-in script, user name and password (the
    password is encrypted for your Windows account), number of calls and
    last call. Enter dials, Space tags entries for the dialing queue
    (R dials them one after another), E edits, Ins adds, Del deletes,
    M dials an address by hand, T opens the directory as a text file.
    It comes with a few public Telnet BBSes to try.
  * File transfers: PgUp uploads, PgDn downloads - Xmodem (checksum,
    CRC, 1K, 1K-G), Ymodem batch, Ymodem-G, Zmodem (with crash recovery
    and automatic download when the remote starts sending) and Kermit,
    plus ASCII upload - with a status box: file, bytes, throughput, time
    left, errors and a progress bar. Tested against lrzsz (sz / rz).
  * Scripts (Alt-G, or run when an entry connects): SEND, WAITFOR,
    IF SUCCESS / FAILURE / MATCH, GOTO, GOSUB, ASK, DIAL, HANGUP,
    UPLOAD, DOWNLOAD, CAPTURE, WHEN, EXECUTE ... EXAMPLE.SCR shows a
    log-in.
  * Setup (Alt-S): download and upload folders, default emulation and
    protocol, Zmodem auto-download, ANSI music, CR LF, Backspace = DEL,
    scrollback size, modem port, speed, init and dial strings, host
    port. Files are in %APPDATA%\RetroWrite\Comm: QMODEM.FON (the
    directory), QMODEM.CFG (settings), QMODEM.LOG (the call log) and
    the .SCR scripts. Downloads go to your Downloads folder unless set.
  * The call stays up when you switch to another look and back.

NEW IN 1.15 - LOTUS AGENDA: THE PERSONAL INFORMATION MANAGER
  * Lotus Agenda 2.0 (/agenda, under "DOS personal information managers"
    in Ctrl-Shift-L) keeps free-form ITEMS - "Call Sarah about the budget
    tomorrow at 10am" - and files them into CATEGORIES by what they say:
    category names, short names and "also match" words in the text assign
    the item, and dates and times (tomorrow, next Fri, 5/30, May 30 at
    2pm, in 2 weeks, noon) become its When date. The status line shows
    what an item was filed under.
  * VIEWS show items in SECTIONS (one category each, children included)
    with COLUMNS to the right: a category's assigned children (typed with
    completion, or picked from a list with F3), or a date (the pop-up
    calendar on F3) or number. Sorting by text, When or Entry date or the
    first column; hide empty sections and done items; numbered items.
  * Keys as in Agenda: F2 Edit, F3 Choices, F4 Done, F5 Note (up to
    10,000 characters per item), F6 Properties, F7 Mark, F8 View
    Manager, F9 Category Manager, F10 the 1-2-3 style menu (View, Item,
    Category, Print, File, Utilities, Quit); Alt-F4 Discard (Item Undisc
    brings it back), Alt-F10 Move, Alt-U/D add a section, Alt-L/R add a
    column, Del breaks an assignment, Alt-K hides the key map.
  * The category manager edits the hierarchy: add, rename, promote and
    demote (Alt-L / Alt-R), reorder, discard; category properties set the
    type (Standard, Unindexed, Date, Numeric), short name, also-match
    words, matching on or off, and exclusive children (High / Medium /
    Low: an item is under one only).
  * Files: Agenda saves after every change, in RetroWrite's .AGX text
    format (real Agenda .AG files are not read). The first start creates
    a sample file, PERSONAL.AGX, in %APPDATA%\RetroWrite\Agenda; File
    Retrieve / As / New work with other files. File Transfer exports the
    view as text or every item as CSV, and imports text (one item per
    line). Print sends the view to the printer, a RetroWrite document or
    a file.
  * Not in this version: conditions and actions beyond text matching,
    macros, the assignment profile, launching other programs.

NEW IN 1.14 - dBASE III PLUS AND QUATTRO PRO
  * dBASE III PLUS (/dbase, under "DOS databases" in Ctrl-Shift-L) is the
    suite's database app: the dot prompt with the status bar (Command Line,
    drive, alias, Rec: n/m, Ins, Caps) and the message line, command
    history (up/down arrow), and F1-F10 as in dBASE (F1 HELP, F2 ASSIST,
    F3 LIST, F4 DIR, F5 DISPLAY STRUCTURE, F6 DISPLAY STATUS, F7 DISPLAY
    MEMORY, F8 DISPLAY, F9 APPEND, F10 EDIT).
  * Real dBASE files: .DBF tables with .DBT memo files and .NDX indexes,
    readable by FoxPro, Clipper, Excel, LibreOffice and Python's dbfread.
    Character, Numeric, Date, Logical and Memo fields; up to 10 work
    areas. A .DBF opened from Explorer or the command line is USE'd.
  * Commands: USE, SELECT, CLOSE, CREATE, MODIFY STRUCTURE / COMMAND,
    APPEND [BLANK | FROM file SDF/DELIMITED], INSERT, EDIT, BROWSE, LIST /
    DISPLAY [STRUCTURE | MEMORY | STATUS | HISTORY | FILES], DIR, GO, SKIP,
    LOCATE / CONTINUE, FIND / SEEK, REPLACE, DELETE / RECALL / PACK / ZAP,
    INDEX ON, REINDEX, SORT, COPY TO [STRUCTURE] [SDF | DELIMITED], COUNT,
    SUM, AVERAGE, STORE, RELEASE, PUBLIC / PRIVATE, ?, ??, @ SAY / GET /
    READ, ACCEPT, INPUT, WAIT, DO, ERASE, RENAME, TYPE, CLEAR, QUIT and
    most SET options (TALK, DELETED, EXACT, SAFETY, DEFAULT, DATE,
    CENTURY, DECIMALS, FILTER, INDEX, ORDER, COLOR, ALTERNATE ...). Scopes
    ALL / NEXT n / RECORD n / REST with FOR and WHILE; 4-letter
    abbreviations; & macros.
  * The expression language with dBASE's own rules (string concatenation
    with + and -, date arithmetic, $ substring, SET EXACT comparisons) and
    about 70 functions (UPPER, SUBSTR, TRIM, STR, VAL, DTOC, CTOD, IIF,
    RECNO, EOF, DELETED, FOUND, TRANSFORM, ...).
  * Programs: .PRG files written with MODIFY COMMAND run with DO, with
    IF / ELSE / ENDIF, DO WHILE / LOOP / EXIT / ENDDO, DO CASE, PARAMETERS
    and DO ... WITH, PRIVATE, RETURN, TEXT / ENDTEXT and comments. Esc
    stops a running program (SET ESCAPE ON).
  * Full-screen: BROWSE (F10 menu, ^U delete mark, add records at the
    end), EDIT / APPEND forms, the CREATE / MODIFY STRUCTURE editor,
    @ ... GET with PICTURE and RANGE, and the ASSIST menu system (Set Up,
    Create, Update, Position, Retrieve, Organize, Modify, Tools) that
    builds the command line for you, with the condition builder.
  * Not in this version: the report and label generators (CREATE REPORT /
    LABEL), screen painter (CREATE SCREEN), views and query files,
    SET RELATION, procedures files, and dBASE IV's .MDX indexes.
  * Quattro Pro 1.0 (/qpro, "DOS spreadsheets") is a second look on the
    same worksheet as Lotus 1-2-3: switch looks and keep working on the
    same cells. The pull-down menu bar (File Edit Style Graph Print
    Database Tools Options Window ?) opens with "/" or the mouse, with
    cascading submenus, highlighted hotkeys and the description line;
    input line at the top, status line with the file name and mode at the
    bottom. Colour, monochrome and blue screens (Options Colors).
  * Quattro Pro reads and writes .WQ1 as well as .WK1. Saving with a .WK1
    name gives a 1-2-3 file. Note: LibreOffice reads .WQ1 files with its
    Quattro Pro for Windows filter and drops the first letter of labels;
    use .WK1 to move worksheets into LibreOffice.

NEW IN 1.13 - LOTUS 1-2-3: THE SPREADSHEET APP
  * Lotus 1-2-3 Release 2 (/123, under "DOS spreadsheets" in Ctrl-Shift-L)
    is the suite's first spreadsheet. It has its own worksheet - it does
    not edit the word processors' documents - and the worksheet stays
    loaded while you use other looks.
  * The screen: the three-line control panel (cell, format, width and
    contents; the entry line; the menu's submenu or description) with the
    mode indicator (READY, LABEL, VALUE, EDIT, POINT, MENU, ERROR, FILES,
    NAMES, HELP, STAT), reverse-video borders, the cell pointer, and the
    date and time with the CALC / CIRC / END / CAPS / OVR / UNDO indicators
    at the bottom. Colour, monochrome and blue screens (/Worksheet Global
    Default Other Screen).
  * Entering: labels with ' " ^ \ prefixes (long labels run on into empty
    cells), numbers (50% = 0.5), and formulas: + - * / ^, = <> < > <= >=,
    #AND# #OR# #NOT#, & for strings, A1..B5 ranges, $A$1 absolute
    addresses, range names, and nearly 90 @functions (maths, statistics, dates
    and times, financial, lookup, database, strings - F1 lists them).
    Natural-order recalculation with circular-reference warning; manual
    recalculation with F9.
  * POINT mode: after an operator, the arrow keys point at a cell; "."
    anchors a range. Every command that wants a range starts in POINT
    mode with the range highlighted. F2 edit, F3 range names, F4 absolute,
    F5 GoTo, F6 other window, F9 calc, F10 graph, End+arrow, Home, Tab.
    Alt-F4 (or Ctrl-Z) undoes, Ctrl-Y redoes. Mouse: click a cell or a
    menu word; the wheel scrolls.
  * The slash menus: /Worksheet (Global format, label prefix, column width,
    recalculation, protection, zero suppression; Insert/Delete rows and
    columns; Column width, hide and display; Erase; Titles; Window split
    horizontal/vertical with sync; Status; Page break), /Range (Format,
    Label, Erase, Name create/delete/labels/reset/table, Justify,
    Protect/Unprotect, Value, Transpose), /Copy and /Move (references
    adjust as in 1-2-3), /File (Retrieve, Save with Cancel/Replace/Backup,
    Combine Copy/Add/Subtract, Xtract, Erase, List, Import Text/Numbers,
    Directory), /Print (Printer, File .PRN, or Document - a new RetroWrite
    document for the word processors - with headers, footers, margins,
    borders, page length, cell formulas), /Graph (Line, Bar, XY,
    Stacked-Bar, Pie; X and A-F ranges or Group; legends, titles, grid,
    colour or B&W; named graphs; View draws it on the screen), /Data
    (Fill, Sort with primary and secondary keys, Distribution), /System
    and /Quit.
  * Files: .WK1 (Release 2) worksheets are read and written - formulas,
    formats, column widths, hidden columns, range names, protection - and
    open in later 1-2-3s, Quattro Pro, Excel and LibreOffice; .WKS
    (Release 1A) files can be retrieved. .CSV files can be retrieved,
    saved (values only) and imported. A .WK1 opened from Explorer, the
    command line or by drag and drop while 1-2-3 is the look becomes the
    worksheet. Graph settings and print settings are kept for the session
    but not written into the .WK1.
  * Not in this version: /Data Query, Table, Matrix, Regression and Parse,
    macros (the {} keystroke language), /Graph Save (.PIC) and Print
    graphs (PrintGraph).

NEW IN 1.12 - HARVARD GRAPHICS, THE MS-DOS EDITOR, EDLIN AND PFS:WRITE
  * Harvard Graphics (/harvard), the 1986 presentation graphics program:
    the numbered Main Menu; title, bullet list, bar (clustered or stacked),
    line and pie charts with their data-entry screens (Tab/Enter next
    field, arrows around the table, F7 deletes a row, F9 changes the chart
    type); F2 draws the chart on the screen; a slide show (by key or every
    3/5/10 seconds); presentations saved as .HGP text files; chart data
    imported from .CSV; and the charts' text copied into a new document
    (Import/Export) or printed (Produce output).
  * MS-DOS Editor (/edit), EDIT from MS-DOS 5.0: the blue window, the grey
    menu bar (Alt or F10; Alt+F opens File), scroll bars and the
    "<F1=Help>" status bar with the line:column counter. No word wrap.
  * Edlin (/edlin), the MS-DOS line editor: the * prompt; line numbers and
    ranges (., #, +n, -n); L list, P page, I insert (Ctrl+C ends it),
    D delete, S and R search/replace (? asks first, Ctrl+Z separates the
    old and new text), C copy, M move, T transfer a file in, E end (save),
    Q quit, ? help. Typing a line number edits it: F3 copies the old line.
    After E or Q, a pretend DOS prompt accepts EDLIN file, DIR, CD, CLS.
  * PFS:Write (/pfs): the numbered Main Menu (Esc), the typing screen with
    the function-key line; F5 underline, F6 boldface, F7/F8 search,
    F10 save; Get/Save/Remove from the menu.
  * The look picker scrolls; letters moved again with the new looks.

NEW IN 1.11 - PC-TALK III AND PROCOMM LOOKS (EDITOR)
  * Two more looks under "DOS communications" in Ctrl-Shift-L: PC-Talk III
    (/pctalk) and ProComm (/procomm). Like the QModem looks they are text
    editors in the style of those programs:
    - PC-Talk III: plain monochrome screen and status line, F1 (or Alt-Z)
      for the command summary; Alt-V view/edit, Alt-W write, Alt-T
      transmit to a file (save as), Alt-R receive a file in (insert),
      Alt-L list directory, Alt-F find, Alt-A again, Alt-S spell check.
    - ProComm: Alt-Z for the PROCOMM COMMAND MENU and the classic status
      line (ALT-Z FOR HELP | ... | OFF-LINE; Alt-7 shows the terminal-style
      one); Alt-F file directory, Alt-W write, Alt-K find, Alt-L look
      again, Alt-S setup, Alt-J DOS gateway.
  * The look picker letters moved: PC-Talk III H, ProComm I, QModem 4.5 J,
    QModemPro K. (1.12 moves them again; see the picker.)

NEW IN 1.10 - QMODEM LOOKS (EDITOR)
  * Two new looks under "DOS communications - QModem" in Ctrl-Shift-L:
    QModem 4.5 (/qmodem) and QModemPro (/qmpro). They are text editors in
    QModem's style: Alt-Z lists the Alt-key commands (Alt-V open, Alt-S
    save, Alt-T save as, Alt-W directory, Alt-F find, Alt-L find again,
    Alt-R replace, Alt-G go to line, Alt-B mark block, Alt-U/Alt-Y undo/redo,
    Alt-A spell check, Alt-K thesaurus, Alt-O options, Alt-X exit), with
    pop-up boxes and QModem's status line (Alt-7 switches its format).
  * QModemPro adds a pull-down menu bar (F10, Esc or the mouse), a framed
    editor window with a scroll bar, and a function-key status bar.
  * The terminal side (dialing, transfers) is not part of this release.

NEW IN 1.9 - AMBER PRO JOINS THE SUITE
  * Amber Pro 2.3, the graphical OS/2-style word processor (Ami Pro 3,
    Word Pro and DeScribe 5 interfaces), now comes in the same package, in
    the AmberPro folder. Ctrl-Shift-L lists its three looks under "OS/2 word
    processors - Amber Pro": choosing one opens the document you are on in
    Amber Pro, in that interface. RetroWrite asks to save first if needed
    (and makes a .docx copy of .rtf or code files, which Amber Pro can't
    read); when Amber Pro saves the file, RetroWrite offers to reload it.
  * In Amber Pro, View > Interface > RetroWrite DOS looks... does the same the
    other way: it saves (as .docx if the document is an Amber Pro .amp) and
    opens the file in RetroWrite.
  * Amber Pro keeps its own features: real fonts and page layout, frames,
    pictures, drawing, Power Fields, the InfoBox, page sorter, its own spell
    checker and thesaurus. See AmberPro\README.md.
  * Install certificate.cmd now also trusts AmberPro.exe (it is signed with
    the same certificate).
  * Amber Pro comes as a second zip, RetroWrite-1.9-AmberPro-addon.zip:
    extract it to the same place as this one (it adds RetroWrite\AmberPro; the 1.9 add-on works with later versions).
  * Keep the AmberPro folder next to RetroWrite.exe (or set AmberPro= in the
    INI to its path). Amber Pro uses the Qt libraries (LGPL v3; see
    AmberPro\Qt-NOTICE.txt), which is why that folder is about 70 MB.
  * The look picker scrolls when the list is taller than the screen.

NEW IN 1.8
  * RetroWrite is now organised as a suite: a shared core, applications, and
    looks of two kinds - DOS text screens and graphical OS/2 windows. This
    is the groundwork for adding more OS/2 and DOS programs (the OS/2 word
    processors, a spreadsheet ...). See source\docs\ARCHITECTURE.md.
  * New look: OS/2 System Editor (/os2e), the editor that came with OS/2
    2.x - a Presentation Manager window with File / Edit / Options / Help
    menus (F10 or Alt+letter), scroll bars, the OS/2 Open / Save as / Find /
    Set font dialogs, word wrap, Shift+arrows selection, Shift+Del / Ctrl+Ins
    / Shift+Ins, Alt+Backspace undo, mouse selection and the wheel. Text
    zoom: Ctrl-Shift-+/-.
  * Ctrl-Shift-L lists the looks by kind (DOS word processors, DOS
    programmer's editors, OS/2). The command line takes each look's key,
    e.g. /wp51 /tc /os2e; the INI remembers it as Look=.

NEW IN 1.7
  * Headers, footers and page numbers: printed in the margins, in PDFs, and
    saved in .DOCX/.RTF (Word and LibreOffice show them). Page numbers can
    start at any number, be roman, sit in any of WordPerfect's 8 positions,
    and be left off the first page.
  * Styles and outline: Title, Heading 1-4, Quote and your own styles; the
    outline view moves whole sections and numbers headings 1. / 1.1 / 1.1.1.
    Heading styles are real Word styles in .DOCX/.RTF.
  * Mail merge: data from .CSV, Excel .XLSX, WordPerfect secondary files,
    WordStar data files or a table in a .DOCX. Fields as each program wrote
    them: Word «Name» (with DATA, IF/ELSE/ENDIF, NEXT), WordStar &Name& with
    .DF/.RV, WordPerfect ^F1^ ^N ^D / {FIELD}1~. Merge to a new document, the
    printer or a PDF. «Name» fields become Word MERGEFIELDs in .DOCX.
  * Keystroke macros in every look (kept in %APPDATA%\RetroWrite\macros),
    a glossary of saved text, Word 5's F3 expansion, WordStar 4-style
    shorthand.
  * Track changes, Document Compare and comments: inserted text underlined,
    deleted text struck through, on screen and on paper (WP 5.1 redline /
    strikeout style); accept / reject one or all; compare with an older file;
    comments with your name and date. All round-trip with Word's .DOCX
    revisions and comments, and RTF.
  * Timed backup (every N minutes, offered back after a crash), .BAK of the
    previous version on save, spell check as you type (Windows spell
    checker), a word count with a word goal. Settings: Ctrl-Shift-O.
  * Compile and run code files with any compiler: error and warning lines
    jump to the file, line and column (gcc/clang, MSVC, Python, Free Pascal,
    Java, Node, Go, Rust, PowerShell, make ...). Commands per file type are
    editable (Ctrl-Shift-B, E) and stored in RetroWrite.ini [Run].

  In each look, the period way:
  WordPerfect 4.2  Alt-F8 Page Format: 1 page number position, 2 new page
                   number, 6 headers/footers (Ctrl-B = page number), 8
                   suppress; Alt-F5 1 Outline mode (Enter, Tab, Shift-Tab),
                   2 Para Num, 3 Redline = track changes, 6 Remove /
                   Compare; Shift-F9 merge codes, Ctrl-F9 1 Merge; Ctrl-F10
                   define macro (Alt-letter or name), Alt-F10 / Alt-letter
                   play, Esc n repeats; Ctrl-F5 A comments; Ctrl-F2 6 Count;
                   Ctrl-F3 1 Setup: backup, spell as you type, your name.
  WordPerfect 5.1  Shift-F8 2 Page: Headers, Footers, Page Numbering,
                   Suppress; Alt-F8 Styles; Shift-F5 Outline / Para Num /
                   Define; Ctrl-F8 Appearance Redline / Strikeout; Alt-F5 6
                   Generate: Remove markings, Compare; Alt-F5 7 track menu;
                   Shift-F9 merge codes, Ctrl-F9 Merge; Ctrl-F10 / Alt-F10
                   macros; Ctrl-F5 4 Comment; Shift-F1 3 Environment: Backup.
  WordStar 3.3     .he .fo (# = page number) .pn .op .pc honoured when
                   printing and saving; No-File M and ^KM MailMerge (.df .rv
                   &name&); ESC + letter shorthand, ESC ? list; ^OK
                   revisions and comments; ^OO outline; ^OB backups; ^K?
                   word count; ^OU header lines <-> dot commands.
  Word 5           Format Running-head; Format Division Page-numbers; Gallery
                   style sheet, Alt-X + code applies a style; Shift-F2
                   outline view (Alt-9/Alt-0 raise/lower, Ctrl-Up/Down move,
                   keypad - + *); Library Number; Print Merge (Ctrl-[ Ctrl-]
                   type « »); F3 glossary, Ctrl-F3 record macro, name^ F3
                   runs one; Format revision-Marks; Format / Jump Annotation;
                   Library Compare; Library Word-count; Options: autosave.
  Turbo C          code files: Alt-F9 Compile, F9 Make, Ctrl-F9 Run with the
                   Compiling box and the Message window (Alt-F8/F7 next /
                   previous, Enter goes there), Ctrl-F2 reset, Alt-F5 user
                   screen, Options > Compiler commands; new Tools menu: track
                   changes, compare, comments, paragraph style, outline, page
                   setup, glossary, word count; File > Mail merge; Options >
                   Macros (Ctrl-F10 stops recording); Preferences: auto save,
                   backup files, spell as you type, your name.
  vi               :make :run :cn :cp :cc :cl; qa ... q and @a @@ macros;
                   :ab / :una; :track :changes :accept[!] :reject[!]
                   :compare :comment :outline :header :footer :pagenum
                   :merge :wc; :set spell backup swapfile.
  Brief            Alt-F10 compile, Ctrl-N next error, Ctrl-P error window;
                   F7/F8 macros now saved; Ctrl-W .BAK on/off; F10 commands
                   compile run make track_changes accept reject comment
                   outline page_setup merge word_count glossary backup.
  QEdit            Run menu: Compile ^F9, Run Alt-F9, next/previous error
                   ^F8/^F7, error list ^F10; ^M key macros saved; Extra
                   menu for revisions, comments, outline, page setup, merge,
                   word count, glossary, backups.
  PC-Write         F10 H header/footer/page numbers (# = page number);
                   F9 M / Alt-M merge; Alt-R / Alt-P macros; Alt-V
                   revisions, Alt-C comment; Alt-K word count; F10 S style,
                   Alt-O outline; Alt-E setup.
  DisplayWrite 4   F5 Format 13 Header, Footer, Page Numbering (& = page
                   number); Main menu 5 Merge, Shift-F5 variables; Ctrl-F3
                   keystroke programs, Ctrl-F4 run one; Ctrl-F5 revisions
                   and notes; Ctrl-F2 count; Utilities 6 Document Defaults.
  MultiMate        Ctrl-F9 H/F/P/S headers, footers, page numbers; Main Menu
                   5 Merge Print Utility; Alt-L learn / Alt-K run key
                   procedures; Alt-R redline, Alt-C comment; Shift-F5
                   summary shows words and the goal; Other Utilities 7.
  XyWrite          HE / FO / PN / NN / FP; MF, MERGE, MERGEP; SV / GT
                   save-get keys (Alt-0..9); RECORD / PLAY; RL, RN/RP,
                   ACCEPT, REJECT, COMPARE, REVISIONS; CM comments; H 1-4,
                   TI, QU, BT styles, OUTLINE; WC, GOAL; DEFAULT BK= BAK=
                   SP= USER=.


WORDPERFECT 4.2 MODE
--------------------
            plain           Shift           Alt             Ctrl
  F1        Cancel/Undo     -               Thesaurus       Shell (minimize)
  F2        Search ->       <- Search       Replace         Spell
  F3        Help            Switch doc      Reveal Codes    Screen menu
  F4        ->Indent        ->Indent<-      Block           Move
  F5        List Files      Date            -               Text In/Out
  F6        Bold            Center          Flush Right     -
  F7        Exit            Print           Save PDF        -
  F8        Underline       Line Format     Page Format     -
  F10       Save            Retrieve        -               -
  F11 Reveal Codes   F12 Block   Esc Repeat (n = 8)   Ctrl-Enter Hard Page
  Home,Home,Up/Down  top/bottom of document     Home,Left/Right  line ends
  PgUp/PgDn  previous/next page   Ctrl-Home Go to page   Ctrl-End delete EOL
  Ctrl-PgDn  delete to end of page   Ctrl-Backspace delete word   Ins Typeover
  Ctrl-Z undo, Ctrl-C/X/V and Shift-Ins clipboard (modern extras)

  F10 saves by the extension you type: .docx (default), .rtf, .txt, .pdf.
  Ctrl-F5 (Text In/Out): DOS text (code page 437), RTF, DOCX, PDF.
  Shift-F7 Print: 1 Full Text, 2 Page, 3/4 choose printer, 6 Preview (PDF).
  Shift-F10 Retrieve: Up/Down arrows fill in recently used files.
  F5 List Files: 1 Retrieve 2 Delete 3 Rename 4 Print 5 Text In 6 Look
  7 Change Directory 8 Copy.
  Shift-F8: tabs and margins (Pos 10-74 = 1" margins, 10 cpi).
  Alt-F8,4: lines per page (54 = WordPerfect default).
  Ctrl-F3: 1 Setup (Windows integration), colours (Blue, Monochrome, Green,
  Amber, WP 5.1 white-on-blue), 80x25 mode, font, full screen, cursor
  blink, Turbo C mode.
  Ctrl-F5 also has 7 Encoding, 8 Line endings, 9 Tail (follow the file).
  Ctrl-F2, 7 Grammar: choose Casual / Standard / Formal, then each problem
  is shown under the text with its rule, an explanation and a suggestion:
  1 Replace; 2 Skip; 3 Ignore Rule; 4 Edit; 5 Statistics. F7 ends the check
  and shows the Statistics screen (counts, averages, Flesch Reading Ease,
  Flesch-Kincaid grade, Gunning Fog, passive and long sentences).
  Ctrl-F2, 7, 4 shows the statistics only.
  Alt-F1 Thesaurus works like WP's: up to three columns of synonyms and
  antonyms grouped by meaning (n, v, a, adv); bullet = a headword you can
  expand by pressing its letter; 1 Replace Word (then the letter),
  3 Look Up Word, 4 Clear Column, arrows move between/scroll columns.

BUILDING FROM SOURCE
  The source is at github.com/wanax2/retrowrite. Three ways to build it:

  1. RetroWrite.exe for Windows, on Linux (Ubuntu/Debian; what the releases use):
       sudo apt install g++-mingw-w64-x86-64 mingw-w64 zip
       sh build.sh                     # builds build/RetroWrite.exe
     The exe runs on Windows, or on Linux under Wine (sudo apt install wine).
     With res/amberpro.zip in place (it is in the source) Amber Pro is packed
     inside. tests/run_tests.sh runs the tests (needs wine too).

  2. A native Linux program (no Wine), the same looks drawn with SDL2:
       sudo apt install g++ pkg-config libsdl2-dev libfreetype-dev \
            libfontconfig-dev libhunspell-dev hunspell-en-us \
            fonts-liberation fonts-dejavu
       sh linux/build.sh               # builds build/linux/retrowrite
       sudo sh linux/install.sh        # optional: installs it with a menu entry
       build/linux/retrowrite --win31  # any look by its key
     Amber Pro, Windows printers and serial ports are not part of this build
     (linux/README.md lists the differences). LINUX-SETUP.md and
     setup-os2-desktop.sh turn a fresh Ubuntu into an OS/2 Warp-style desktop.

  3. On Windows with Visual Studio 2022 or CMake + MinGW:
       cmake -B build && cmake --build build --config Release

TURBO C MODE
------------
  F1 Help   F2 Save   F3 Open   F5 Zoom   F6 Next window   F10 Menu
  F9 Make = export PDF next to the file     Ctrl-F9 Run = print
  Shift-F7 (Edit > Thesaurus) = synonyms/antonyms for the word at the cursor
  Shift-F9 (Compile > Grammar check) = grammar/style "lint": problems go to
         the Message window (Error = grammar/punctuation, Warning = usage/
         style); Compile > Statistics shows readability. The checking style
         (Casual/Standard/Formal) is in Options > Environment.
  Alt-F9 Compile = spell check; misspellings appear in the Message window
         as "Undefined symbol" errors - Enter jumps to one, Alt-F7/F8 step
  Alt-X Quit   Alt-F3 Close   Alt-0 Window list   Alt-1..9 go to window
  Alt + highlighted letter opens a menu

  Ctrl-K  B/K mark block, C copy, V move, Y delete, H hide, R read file,
          W write block, P print block, I/U indent/unindent, 0-9 markers
  Ctrl-Q  F find, A replace, S/D line start/end, R/C top/end of file,
          B/K block begin/end, Y delete to end of line, 0-9 go to marker
  Ctrl-Y delete line   Ctrl-N insert line   Ctrl-T delete word   Ctrl-L again
  Shift+arrows select   Shift-Del cut   Ctrl-Ins copy   Shift-Ins paste
  Ctrl-B/I/U bold/italic/underline   Ctrl-E center   Ctrl-R right
  Ctrl-C/X/V/Z/A/S/F/O/P work Windows-style unless Options > Environment >
  "WordStar cursor keys" is on (then Ctrl-E/S/D/X, A/F, R/C, W/Z, G/H, V).
  Code files (.c .h .cpp .asm .bat ...) never word-wrap.

WORDSTAR 3.3 MODE
-----------------
  Starts at the No-File menu: D open a document, N a non-document (plain
  text/code: no wrap, FC=/FL= in the status line), L change drive/folder,
  P print, O copy, Y delete, E rename, R run a command, X exit, S check
  spelling of a file, U recent files, H help level, T other looks,
  C colours (monochrome, green, amber, blue). Up/Down at "NAME OF FILE TO
  EDIT?" walks the recent files.

  Main menu   ^S ^D ^E ^X  left right up down   ^A ^F  word left/right
              ^R ^C screen up/down  ^W ^Z scroll  ^G del char  ^T del word
              ^Y del line  ^V insert on/off  ^N insert RETURN  ^B reform
              ^L find/replace again  ^U undo (or stop a command)
              Ctrl-Shift-U redo   Ctrl-Enter hard page break
  ^K block    B/K begin/end  C copy  V move  Y delete  H hide  W write
              R read file  S save  D save & done  X save & exit  Q abandon
              P print  O copy file  E rename  J delete file  L logged disk
              0-9 set markers
  ^Q quick    S/D line start/end  E/X top/bottom of screen  R/C start/end
              of file  B/K block  0-9 markers  P previous position
              F find  A replace  (options B back, W whole word, U ignore
              case, G whole file, N no asking, a number = n times)
              Y del to line end  DEL del to line start  I go to page
              L spelling (SpellStar)  J thesaurus (Word Finder)  T tail
  ^O onscreen L/R margins (ESCAPE = cursor column)  C centre  I tabs
              G paragraph tab  J justify  W word wrap  T ruler  D show
              print controls  P show page breaks
  ^P print    B bold  S underscore  Y ribbon (italic)  D double (bold).
              Type ^PB, the text, ^PB again - or mark a block first and
              ^PB makes the whole block bold. The codes show as ^B ^S ^Y.
  ^J help     H help level 0-3, D dot commands, F flags, S status line...
  F1-F10      help, undo, underline, bold, del line, del word, reform,
              centre, begin block, end block (labels on the bottom line)
  Flags       < end of paragraph, P page break, : dot command,
              ? unknown dot command, . past the end of the file
  Dot commands .pa .pl .mt .mb .po are used when printing / making a PDF;
              dot lines are not printed. Files saved from WordStar mode
              with a .DOC name are plain text, like the real thing.

MICROSOFT WORD 5 MODE
---------------------
  Esc         the COMMAND menu: type the capital letter of a command or
              move with Space/Tab/arrows and press Enter. Command fields
              ("TRANSFER SAVE filename: ...  format: (Word)Text-only RTF"):
              Tab between fields, Space or the first letter changes a
              choice, F1 lists files, Up/Down recent files, Enter runs it.
  Commands    Copy, Delete, Insert (scrap)  Format Character / Paragraph /
              Tab / Division Margins   Jump Page / Bookmark   Library
              Autosort / Bookmark / Run / Spell / thEsaurus   Options
              (visible, menu, ruler, tab width, colours, follow, look)
              Print Printer / File (PDF) / Options / preView   Quit
              Replace   Search   Transfer Load / Save / Clear / Delete /
              Merge / Options / Rename / Allsave   Undo   Window Close
              (Format "Word" saves .DOCX.)
  Selecting   Shift+arrows, F6 extend (EX), F7/F8 previous/next word,
              Shift-F7/F8 sentence, F9/F10 paragraph, Shift-F9 line,
              Shift-F10 everything; mouse in the selection bar (left edge)
              selects a line, right button a paragraph
  Scrap       Del deletes to the scrap {...} (status line), Ins inserts
              it, Alt-F3 copies to it, Shift-Del deletes without it
  Format      Alt-B bold  Alt-I italic  Alt-U underline  Alt-Space plain
              Alt-C centre  Alt-L left  Alt-R right  Alt-J justify
              Alt-P plain paragraph  Alt-N/Alt-M indent/unindent
              Ctrl-F4 change case
  Other keys  F1 next window  Shift-F1 undo (again = redo)  F5 overtype
              Alt-F5 go to page  Shift-F4 search again  Alt-F6 spelling
              Ctrl-F6 thesaurus  Ctrl-F7 load  Ctrl-F10 save  Ctrl-F8
              print  Ctrl-F9 preview  Ctrl-Shift-Enter page break
              Ctrl-PgUp/PgDn start/end  Alt-H help
  Screen      the ruler is in the window's top border ([ ] = indents),
              >> in the selection bar marks a new page, a dotted line a
              manual page break, the diamond the end of the document.

MORE LOOKS (1.5)
----------------
Each has a help screen (key shown below) listing all its keys. Extras that
the originals didn't have - undo/redo, Windows clipboard on Shift-Del /
Ctrl-Ins / Shift-Ins, recent files on Up/Down at file name prompts,
spelling, thesaurus, PDF, encoding display - are added where they fit.

WORDPERFECT 5.1   (/wp51; help F3)
  The 4.2 look plus 5.1's pull-down menus: Alt-= or right mouse button
  (File Edit Search Layout Mark Tools Font Graphics Help, with submenus).
  Shift-F1 Setup (colours, menu bar always visible, units: inches,
  cm, points, 1200ths or 4.2 units), Shift-F8 full-screen Format menus
  (Line, Page, Document, Other), Ctrl-F8 Font (Size, Appearance: bold,
  underline, italic...), Shift-F7 full-screen Print menu (View Document =
  PDF preview), Ctrl-F9 Sort, Alt-F3 Reveal Codes with 5.1 codes, F5 List
  Files. Status line: Doc 1 Pg 1 Ln 1" Pos 1".

PC-WRITE 3   (/pcw; help F1)
  Status line on top ("Push Wrap Page Line Col"), ruler line under it.
  F2 edit the ruler (L left margin, R right margin, T tabs), Alt-F2
  wrap/nowrap, F3 copy and F4 move the marked text, F5 find (Shift-F5
  back, Ctrl-F5 again), F6 replace, F7/F8 mark characters/lines, Alt-F7
  unmark, Grey- delete to the stack and Grey+ bring it back, F9 file menu,
  F10 line format, Esc command line, Alt-B/U/I/N fonts, Alt-G go to,
  Ins push/over, Ctrl-PgUp/PgDn other files, Alt-F9 spelling, Alt-F10
  thesaurus, Alt-X exit. Colours: Blue, Black, Mono, Amber, Green.

IBM DISPLAYWRITE 4   (/dw; help F1)
  Numbered main menu (Create, Revise, View, Print, Spell, Utilities, Open
  Documents, DOS Command; "===>" selection field, F4=List for files).
  Typing screen: Doc/Pg/Ln/Pos line and scale line on top, function keys
  at the bottom: F2 spell (Shift-F2 thesaurus), F3 End (save, save as,
  quit, print, PDF), F4 Get, F5 Format popup, F6 search (Ctrl-F6
  replace), F7 go to, F8 copy, F9 move, F10 delete ("Copy what? Press
  Enter" then "To where?"), Ctrl-B/U/I/N fonts, Ctrl-C/R/J/L alignment,
  Ctrl-T indent, Ctrl-Enter Required Page End.

MULTIMATE ADVANTAGE II   (/mm; help Alt-F1)
  Main Menu 1-9 (Edit an Old Document, Create a New Document, Print
  Document Utility, ... Document Handling and Other Utilities, Return to
  DOS), Document Summary Screen (Shift-F5), status line and format line
  with tab arrows, << at paragraph ends. Wang-style blocks: Del, F7 move,
  F8 copy ask "... What?" then "To Where?". F1 go to page, F3 centre,
  F4 indent, F5 read in a file, F6 search, Shift-F6 replace, F9 format
  line, F10 save & menu, Shift-F10 save & continue, Ctrl-F10 close,
  Alt-Z bold, Alt-U underline, Esc main menu.

XYWRITE III PLUS   (/xy; help Alt-F1)
  Command line on top (F5 or F10 to get there, F9/Enter runs it): CA file
  (call), NE (new), SA (save), ST (store & exit), AB (abort), SE /text/,
  CH /old/new/, CV (change with verify), PG n / LINE n, PRINT, PDF, DIR,
  CD, COPY, ERASE, RENAME, DOS, MDBO MDUL MDIT MDNM (bold, underline,
  italic, normal on the defined block), FC FR FL JU NJ, LM n, RM n,
  SPELL, TH, UD, WC, WI n / NX (windows), COLOR, HELP. Codes show in
  guillemets: <<MDBO>>, <<FC>>, <<LM10>>; Ctrl-F9 expanded/normal view.
  F1 define block, F2 define paragraph, F3 copy, F4 move, F6 delete,
  F7 undefine, F8 delete line, Shift-F1..F9 windows.

BRIEF 3.1   (/brief; help Alt-H)
  Tiled windows (F1 change, F2 resize, F3 split, F4 delete edge, Alt-F2
  zoom), Alt-E edit file, Alt-W write, Alt-O output name, Alt-R read,
  Alt-N/Alt-Minus next/previous buffer, Alt-B buffer list, Alt-X exit;
  Home/End x1 x2 x3; Alt-M mark, Alt-L line mark, Alt-C column mark;
  keypad + copy, - cut (Windows clipboard), Ins paste; Alt-D delete
  line, Alt-K to end of line, Alt-U undo, Ctrl-U redo; F5 search
  (Alt-F5 back, Shift-F5 again), F6 translate; Alt-G go to line,
  Alt-1..0 bookmarks, Alt-J jump; F7/F8 record/play keystroke macro;
  F10 command (goto_line, edit_file, tabs, autoindent, reload, tail...);
  Shift-F9 reload, Ctrl-F9 tail.

QEDIT ADVANCED   (/qedit; help F1)
  Status line on top (L/C, Insert, Indent, encoding, file). Esc or F10:
  menu bar File Block Search Print Macro Window Misc Quit. WordStar
  cursor keys, Alt-E edit, Alt-N/Alt-P next/previous file, Alt-0 list,
  Alt-A/Alt-L/Alt-K mark, Alt-C copy, Alt-M move, Alt-G delete, Alt-U
  unmark, ^QF find, ^QA replace, ^L again, ^J go to line, ^Y delete
  line, F2/Alt-F2 add/insert line, F4 duplicate line, Alt-J join,
  grey + - * clipboard, ^M record macro to a key, ^OH split window,
  Alt-X exit.

VI   (/vi; :help)
  Classic BSD vi: ~ past the end of the file, "file" N lines, M
  characters. Modes i a I A o O R; motions h j k l w b e 0 ^ $ G gg f t
  ; , % ( ) { } H M L /pat ?pat n N 'a `a; operators d c y < > ! with
  counts and doubled forms; x X D C s S r J ~ p P; u (again = redo,
  Ctrl-R redo), U, . repeat; named buffers "a-"z, "* = clipboard;
  Ctrl-F/B/D/U/E/Y/G/L/^; ex: :w :q :wq :x :e :n :N :r :s/re/new/g with
  ranges, :g/re/cmd, :d :y :m :t :j :k :!cmd :sh :set (nu ai ic list
  ts sw showmode ruler ...), :set ff=unix|dos|mac, :set fenc=...;
  extras :spell :thes :tail :look. No mode indicator unless
  :set showmode, as in the original.

NOTES
  * Spell check uses the Windows spell checker (your Windows language).
  * Grammar checker: built in, English, rule-based (repeated words, a/an,
    could of, than/then, its/it's, capitals, spacing, unbalanced quotes and
    brackets, passive voice, long sentences, wordy phrases, redundancies,
    cliches; Formal adds vague adverbs, inflated words and And/But openers).
    It's an original checker in the spirit of Grammatik, not Grammatik itself.
  * Thesaurus: built in, English, from WordNet 3.0 (about 140,000 words).
    WordNet 3.0 Copyright 2006 by Princeton University. All rights reserved.
    Used under the WordNet license (https://wordnet.princeton.edu/license-and-commercial-use).
  * Print and PDF use Courier 12 pt at 10 characters/inch, 6 lines/inch,
    the same grid you see on screen (WP Pos / Ln match the paper).
  * DOCX files keep: text, bold/italic/underline, paragraph alignment,
    left/right indents, tab stops, tables (one level: nested tables and
    merged cells are flattened), newspaper columns, footnotes, paragraph
    styles, headers/footers (one of each, plus alternating page numbers),
    page numbering, tracked changes, comments, merge fields, page breaks,
    margins. Pictures are not shown (and are not saved back). Each revision
    is saved with your name and the time of saving (the original author of
    an imported revision is not kept).
  * Copy/paste to Word keeps bold/italic/underline (RTF on the clipboard),
    and pasting from Word keeps them too.

BUILD FROM SOURCE  (source\ folder)
  Visual Studio 2022: open the folder (CMakeLists.txt) and build, or
     cmake -B build -A x64 && cmake --build build --config Release
  MinGW-w64: build.sh (cross-compile from Linux) or CMake with MinGW.
  miniz (MIT licence) handles the zip inside .docx files.
  Amber Pro (source\amber): on Windows run amber\build.ps1 (Qt 6 + MSVC or
  MinGW); from Linux, tools/build-amber.sh cross-compiles Qt 6.4.2 and Amber
  Pro with mingw-w64 and assembles build/AmberPro.
