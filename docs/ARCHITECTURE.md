# RetroWrite architecture (1.13)

RetroWrite is one Windows program that hosts many period applications ("apps") and many front ends
for each ("looks"). Everything a look edits lives in a shared core, so a document can be opened in
WordPerfect 4.2, saved, and reopened in the OS/2 System Editor — or, later, a spreadsheet in Lotus
1-2-3 and in Lotus 1-2-3/G.

```
src/
  core/          the document model and everything that works on it, no UI:
                 doc (paragraphs, styles, notes, comments, headers), layout (wrapping, pages,
                 tables, columns), editor (cursor, selection, editing, undo, find, tables,
                 outline, revisions), fileio (TXT/RTF/DOCX/PDF/printing), worddoc (Word 97-2003 .DOC: compound file, FIB,
                 piece table, CHPX/PAPX; tests/test_worddoc.cpp), syntax, thesaurus,
                 grammar, merge (mail-merge engine), revise (track-changes engine, compare)
  shell/         the Windows host and suite-wide services:
                 main.cpp (window, keyboard, mouse, painting, printing, files, settings),
                 app.h (App: open documents, settings, services), looks.h/.cpp (the look
                 registry), global overlays (overlay.cpp settings/picker/find-in-files,
                 outline.cpp, merge_ui.cpp, revise_ui.cpp, run.cpp, extras.cpp macros/
                 glossary/backup/word count/live spelling), spell.cpp, canvas_gdi (the
                 graphical canvas), install.cpp (per-user install: Start menu, Settings > Apps)
  render/
    input.h      Key / MouseEv
    text/        the DOS text screen: Screen (cells, VGA attributes), the VGA font
    pm/          the OS/2 surface: Canvas (pixels, fonts, pictures), pmui (frame window, menu
                 bar, scroll bars, dialogs, message boxes), pmdesk (a Workplace Shell desktop of
                 overlapping PmWin windows: move, size, minimize, maximize, system menu, Window
                 List, desktop icons; PmEdit, a multi-line entry field)
    gem/         Digital Research GEM on the same Canvas (gem.cpp): the 8x16 system font drawn
                 from the VGA glyphs, the menu bar and drop-downs, dialogs (labels, "____"
                 editable text, exit buttons, inverted on/off and radio boxes, lists), alerts and
                 the ITEM SELECTOR
  apps/
    (shell)      external.cpp: RetroWrite as another program's editor (/wait file, /clip): its own
                 window class and exit code, no settings or session written, Editor::forceWrap and
                 lockFrom (a reply's quoted thread, guarded in WM_PAINT by undoing changes to it),
                 save-and-close (App::extFinish, called by the looks' exit commands), the clipboard
                 written at each save; core/mailedit.cpp: the quoted thread's start, HTML and CF_HTML
                 (tests/test_mailedit.cpp)
    write/       the word processing / text editing app
      look.h     LookBase: shared helpers for DOS looks (prompts, drawText ...)
      menulook.h MenuLook: an editor driven by an Alt-key table, pop-up boxes, an optional
                 menu bar and framed window (QModem, PC-Talk, ProComm, MS-DOS Editor, PFS:Write)
      dos/       WordPerfect 4.2/5.1/6.0 (wp.cpp; 6.0 = v60: barMenus60, button bar, ribbon, key60),
                 WordStar 3.3/7 (ws.cpp; 7 = v7: ws7Menus run the ^K/^Q/^O/^P keystrokes),
                 prowrite.cpp: Professional Write, Volkswriter, Leading Edge (one MenuLook, 3 variants),
                 multiedit.cpp: Multi-Edit (a MenuLook); hostedit.cpp: KEDIT and SPF/PC (a LookBase that draws
                 its own lines: command line, prefix/line commands run on Enter, one paragraph per line),
                 Word 5, PC-Write, DisplayWrite, MultiMate,
                 XyWrite, PFS:Write, Turbo C, Brief, QEdit, MS-DOS Editor, Edlin, vi; ne.cpp: the
                 Norton Editor (a MenuLook, K_NE: F3 file commands, F4 line blocks kept as
                 paragraph numbers, the condensed display of the lines starting in column 1)
      os2/       OS/2 System Editor (os2edit.cpp); EPM, the Enhanced Editor (epm.cpp): the ring, E marks, commands
                 DeScribe Word Publisher 4 (describe.cpp): the active Document turned into a
                 vp::Chapter (a tag per style / alignment / indent combination, runs from the
                 character attributes, headers and footers with [P#]) and set by the Ventura
                 typesetter through CanvasMetrics (real Windows faces measured at 48 pt); pages
                 drawn WYSIWYG at the zoom, the caret mapped back with vp::xOf / offsetAt, every
                 edit going through the Editor so the file formats, undo and Look switch hold;
                 makeWPOS2Theme is the same view as WordPerfect 5.2 for OS/2 (its menus, Button
                 Bar, ruler buttons, Pg / Ln / Pos status line and CUA function keys)
    graph/dos/   Harvard Graphics: keeps its own document (a presentation of charts, .HGP)
                 and draws charts on the text screen with half-block characters
    term/        the communications app. core/: the portable terminal engine (emulator,
                 Xmodem/Ymodem/Zmodem/Kermit, script language, dialing directory and settings;
                 tests/test_xfer.cpp); win/conn_win.cpp: Telnet / TCP / COM port / host-mode
                 connections (Winsock, Win32 serial); dos/session.cpp: the session that joins
                 them (one per run); dos/qmodem.cpp: the QModem, QModemPro, PC-Talk III,
                 ProComm, ProComm Plus, Telix and Telemate looks - terminal screen, dialing directory, transfers - plus
                 their editor (Telemate: CommLook with termY0 = 1 under a menu bar, MenuLook's menus
                 in the terminal too, the editor in a window over the live terminal). core/salt.cpp: SALT, Telix's C-like script language - lexer,
                 parser to a tree, tree-walking interpreter run as a coroutine (a thread that
                 hands control back and forth with the UI thread, so only one side runs at a
                 time: tick() lets it run until it waits on text, a delay, a call, a transfer, a
                 key or an answer); tests/test_salt.cpp. Session runs .SLT with Salt, .SCR with
                 Script, through the same ScriptHost
    sheet/       the spreadsheet app. core/: Sheet - cells, the formula parser and @functions
                 (sheet.cpp, sheetcalc.cpp), natural-order recalculation, copy/move/insert/
                 delete with reference adjustment, sort, fill (sheetops.cpp), .WK1/.WKS and .CSV
                 (wk1.cpp); no UI, tested natively by tests/test_sheet.cpp. dos/lotus.cpp: Lotus
                 1-2-3 Release 2. The worksheet is one per session (it outlives look switches)
                 and is shared by the Quattro Pro look (the same LotusTheme with qp set: pull-down
                 menus built from the 1-2-3 menu builders; .WQ1 = WK1 records with BOF 0x5120)
                 and by the Symphony look (sym set: named windows of type SHEET / DOC / GRAPH /
                 FORM / COMM; DOC text is stored as one long label per paragraph down a column,
                 FORM records in a database range, COMM is the term/ Session)
                 dos/visicalc.cpp: VisiCalc on the same Sheet - its own cell formats, labels that
                 don't spill, the /R N-or-R replication, split windows, .VC files; with sc set,
                 SuperCalc 5 (three lines at the bottom, its / letters, SUM(A1:A5) formulas, .WK1 files)
                 os2/pmsheet.cpp: a worksheet on the OS/2 canvas (grid, entry and POINT mode, End keys,
                 charts of a Sheet's graph settings, Works-style =SUM(A1:B2) formulas), shared by
                 os2/lotusg.cpp: Lotus 1-2-3/G - a PM desktop of worksheet windows (each a file with
                 its own Sheet) and graph windows, the 1-2-3 menu as a menu bar, dialogs; with
                 makeMesaTheme the same desktop is Mesa 2 (its menus, tool bar, formula bar, Works-
                 style formulas, maximized windows, a State of its own) - and by
    works/os2/   IBM Works (ibmworks.cpp): a main window of parts and one document at a time -
                 word processor (an Editor drawn in a proportional face), spreadsheet (pmsheet),
                 database and Report Writer (pdx::Table), Calendar, Phone Book, To-Do List
                 dos/msworks.cpp: Microsoft Works 2 for DOS - windows of four kinds: an Editor, a
                 sheet::Sheet (Works formulas through pmsheet::fromWorks/toWorks, text-mode charts
                 from pmsheet::graphData), a pdx::Table in form/list view with queries, and the
                 term/ Session; menus and dialog boxes drawn in text mode
    pascal/      Turbo Pascal. core/: pas::Program - the scanner, a recursive-descent parser into a
                 tree (Turbo Pascal's error numbers, line and column) and a tree-walking
                 interpreter that talks to a Host (screen, keyboard, Crt) and calls Host::step
                 before every statement (tracing, breakpoints, watches); tests/test_pas.cpp.
                 dos/turbopas.cpp: the TP 5.5 IDE - the program runs on its own thread, pausing
                 inside step() while the IDE shows the execution bar
    xtree/       dos/xtree.cpp: XTree Gold - a lazily read tree of the disk (Node: directories, their
                 files and tags), the file windows, Showall, viewer; Win32 file calls directly
    bbs/         WWIV 4.12, ported from WWIV's source. core/: wwiv::Data (wwivdata.cpp) - the board's
                 files in %APPDATA%\RetroWrite\WWIV (CONFIG.DAT, USER.LST, SUBS.DAT, MSGS\*.SUB, DIRS.DAT,
                 *.DIR, GFILES, CHAINS.DAT, VOTING.DAT, EMAIL.DAT, LOGS; CP437 text) - and wwiv::Bbs, the
                 whole board (WFC included) run as a coroutine on its own thread so the session code reads
                 sequentially. Session (wwivsess.h) keeps WWIV's globals and function names:
                 wwivio.cpp - the local 80x25 cell screen, topscreen, ANSI out, getkey/inkey/input1/inli,
                 skey F-keys, chat, printfile; wwivcall.cpp - getcaller (WFC), getuser, newuser, logon,
                 mainmenu and its sections; wwivmsg.cpp - inmsg (line editor and FSED), post, scan, qscan,
                 e-mail; wwivxfer.cpp - the transfer section, protocols (term/core/xfer), batch, ZIP via
                 miniz; wwivsys.cpp - boardedit, dlboardedit, gfileedit, chainedit, uedit, INIT config;
                 wwivtext.cpp - WWIV's text files (generated by tools/wwiv/mktext.py).
                 pcbsess.cpp - PCBoard 14.5 (Bbs::pcb): its own Call Waiting loop, logon, command
                 prompt and commands on the same Session primitives and Data (in ...\PCBoard);
                 conferences are the subs, receiver-only messages are E-mail.
                 flavsess.cpp - ViSiON-X, Telegard, Renegade, Wildcat! (Bbs::flavor = FL_...): one
                 WFC / logon / hot-key menu loop with per-program screens and menu tables (FMenu) whose
                 actions call the WWIV Session functions (qscan, post, readmail, download ...).
                 tests/test_wwiv.cpp drives whole calls by keystroke, Telnet callers and transfers.
                 dos/wwivlook.cpp: paints Session's cells, maps keys to BIOS scan codes, runs the line
                 (a term ListenConn for Telnet, or a COM port modem) and applies document hooks on the
                 main thread; makePcboardTheme is the same look with Bbs::pcb set
    cmd/         core/os2cmd.h: OS/2's CMD.EXE (and a DOS session's COMMAND.COM) - prompt, per-drive
                 directories, the built-in commands with OS/2's SYSnnnn messages, > / >>; other
                 commands go to a callback (the look runs them through Windows' cmd.exe). Files
                 through an Fs interface: MemFs for tests/test_cmd.cpp, WinFs in the look.
                 win/winfs.cpp: WinFs on the real drives and startExternal (cmd.exe /c on a thread)
    gem/         core/gpaint.cpp: GEM Paint's engine - a 1-bit Bitmap, the 8 x 8 patterns, pens, lines,
                 rectangles / rounded rectangles / ovals by row spans, flood fill, spray, text in the
                 VGA font, GEM .IMG (run-length bit image) and .BMP files; tests/test_gpaint.cpp.
                 gem/gempaint.cpp: the GEM Paint look on it (palette, patterns, Fat Bits, selections).
                 gem/gemdesk.cpp: the GEM Desktop (two folder windows on the real disks, icons
                 drawn with the gem.h primitives, SHFileOperation for copy / delete) and GEM Write,
                 a full-screen mode editing A.ed() in the 8x16 system font (gem::glyph with
                 bold and the skewed italic); the Desk accessories (prod::Calc, a clock)
    qbasic/      QBasic 1.1. core/: qb::Machine - qbparse.cpp (tokens, a recursive descent parser,
                 control structures compiled to jumps so GOTO works, slots for variables, CONST
                 folding), qbrun.cpp (the runner on a coroutine thread: frames, by-reference
                 arguments, records, PRINT USING, INPUT, files, ON ERROR; text and graphics screens
                 with PSET / LINE / CIRCLE / PAINT / DRAW / GET / PUT; PLAY); tests/test_qb.cpp.
                 dos/qbasic.cpp: an LF_OS2 look that draws the 80 x 25 text screen itself (the
                 editor is a MenuLook, K_QBASIC) so program graphics can be shown in pixels;
                 with tb set it is Turbo Basic (tbMenus, Edit/Message/Trace windows, Q_COMPILE)
    desqview/    DESQview 2. dos/desqview.cpp: a Theme that hosts other DOS Themes, one per window,
                 each drawing on its own Screen (shown clipped, scrolled, or zoomed to the whole
                 screen); Big DOS is a DosBox Theme on os2cmd::Shell (msdos). While a hosted look
                 handles an event, App::onQuit closes its window and App::onSwitch opens the other
                 look in a new one. Alt tapped alone (Theme::wantsAltTap) brings up its menu
    pctools/     PC Tools Deluxe 6. core/pct.h: the Desktop calculators' arithmetic (time value of money,
                 32-bit programmer's calculator, the scientific expression evaluator; tests/test_pct.cpp).
                 dos/pctools.cpp: PC Shell (tree, file list, menus, viewer, disk search with prod::Seek)
                 and the Desktop (Notepads hosts a menulook.h editor; the scheduler uses prod::Planner and
                 prod::TodoList; Databases uses xb::Table)
    prod/        the OS/2 2.1 Productivity folder and (TH_OS2DESK) the whole Workplace Shell desktop:
                 OS/2 System, Command Prompts (CmdWin: a VIO window with the VGA glyphs), Drives
                 (DriveWin details view), System Setup (clock, colour palette), Information. core/prod.h: dates, the Daily Planner's entries
                 and archive, To-Do List, Alarms (once / daily / weekdays / weekly / monthly /
                 yearly), Notepad pages, Sticky Pad notes, the Database card file, the Calculator
                 with its tape, Seek and Scan Files (wildcards, text, a step-at-a-time directory
                 walk) and Tune Editor tunes; text files in %APPDATA%\RetroWrite\Productivity;
                 tests/test_prod.cpp. os2/productivity.cpp: the folder and each applet as a
                 PmWin on a PmDesk; the Spreadsheet and PM Chart use sheet::Sheet and pmsheet
    pdx/os2/     pdxos2.cpp: Paradox for OS/2 - VioWindow, a PM text (VIO) window on the OS/2 desktop
                 that hosts any text-screen look: it draws the inner look into a Screen and paints
                 the cells with the VGA glyphs (gem::glyph), passing keys and cell-mapped mouse
                 events through; maximized, the screen grows to more rows and columns
    ventura/     Ventura Publisher. core/: the publishing model - style sheets and tags, articles
                 (Ventura text files with @TAG = and <B> codes), frames, graphics, chapters
                 (vp.cpp) and the typesetter (vplayout.cpp): the main article through the
                 base-page columns, page after page, around frames with runaround; frame
                 articles in their frames (overflow reported); alignment, justification,
                 bullets, rules, page breaks, headers and footers, caret mapping; all in points
                 through a Metrics interface (tests/test_vp.cpp uses a fixed-width one).
                 gem/ventura.cpp: the GEM look - side-bar with the four modes, assignment list,
                 rulers, Reduced / Normal / Enlarged / Facing views, editing in place, frame and
                 graphic drawing, the tag dialogs, WIC pictures, RetroWrite's document readers for
                 imports, printing (each page set at 200 dpi in a GdiCanvas) and page pictures
    nu/          dos/nu.cpp: the Norton Utilities 5.0 - the NORTON.EXE menu and eight utilities on Win32:
                 Disk Doctor (DoctorJob: volume, boot sector via \\.\C: when allowed, allocation,
                 directory walk, optional surface read), UnErase (the Recycle Bin through
                 IShellFolder2; restore by the item's own Restore/undelete command, checked by the
                 file reappearing), Speed Disk (FSCTL_GET_VOLUME_BITMAP map when allowed,
                 FSCTL_GET_RETRIEVAL_POINTERS per file for fragmentation), Disk Editor (hex/ASCII,
                 files up to 64 MB), File Attributes, File Find (FindJob: names and contents),
                 NCD (DirTree read breadth-first, drawn sideways with speed search), System Info
                 (registry, GlobalMemoryStatusEx, a timed loop for the Computing Index). Jobs run
                 a slice per paint and invalidate the window until they finish
    quicken/     personal finance. core/: qk::File - accounts and registers, categories, splits,
                 transfers kept in step with the other account, memorized transactions
                 (QuickFill), reconciling, check numbering, QIF files (qkdata.cpp) and the
                 reports (qkreport.cpp); tests/test_qk.cpp. dos/quicken.cpp: the Quicken 4 look
    db/          the database app. core/: xb::Engine - .DBF/.DBT tables and .NDX indexes
                 (dbtable.cpp), the xBase expression language (dbexpr.cpp), dot-prompt commands
                 and .PRG programs (dbengine.cpp); no UI, writes into a Console text grid and
                 stops with a Request (BROWSE, READ, WAIT ...) for the look to serve, then
                 resume(). Tested natively by tests/test_db.cpp. dos/dbase.cpp: dBASE III PLUS
                 (and, with foxPro set, FoxPro 2's desktop: menu bar, Command window, results;
                 with clipper set, a DOS prompt: clipperCommand - CLIPPER, PLINK86, PE, NAME runs DO NAME)
                 dos/dbase4cc.cpp: the dBASE IV Control Center on the same engine (dbaseEngine()):
                 panels of the catalog, Browse/Edit, structure design, QBE queries turned into
                 SET FILTER expressions, forms, column reports and labels
    agenda/      the personal information manager. core/: ag::File - items, the category
                 hierarchy, views, text matching and date recognition, the .AGX format (agfile.cpp,
                 agenda.h); tested natively by tests/test_agenda.cpp. dos/agenda.cpp: Lotus Agenda
    frame/       Framework. core/: fw::Desktop - frames (word, spreadsheet = sheet::Sheet, database,
                 graph, outline, empty), outline numbering, graph data, the .FWX format
                 (frames.cpp); tests/test_frames.cpp. dos/framework.cpp: the Framework II look
    sidekick/    SideKick, a global overlay (OverlayReg) over every look: notepad, calculator,
                 calendar and appointments, dialer (through term/'s Session), ASCII table. main.cpp
                 calls sidekickToggle() when Ctrl+Alt is tapped alone
    nc/          the Norton Commander look (dos/nc.cpp): panels over the real file system,
                 copy / move / delete, viewer, editor, and commands run through cmd.exe;
                 makeFC2Theme is File Commander/2 (its own State, the OS/2 prompt, attributes)
    magellan/    Lotus Magellan (dos/magellan.cpp): the file list and a viewer (text, RTF / DOCX /
                 DOC through loadDocument, a hex dump for binaries); Explore scans the tree under
                 the directory on a thread (Explorer), scoring files by word hits; Gather builds a
                 new Editor document; Launch opens text in the Norton Editor look
    fc/          First Choice. core/: fc::Db - the PFS forms database (a form parsed into fields by
                 its "Label:"s, records, PFS search criteria, sort, the .FOL text format) (fcdb.cpp);
                 tests/test_fc.cpp. dos/firstchoice.cpp: the Main Menu look, which also uses the
                 Editor, sheet::Sheet and term/'s Session. dos/archive.cpp: SHEZ (a ZIP shell) and
                 Fastback Plus (backup sets as .ZIPs with a FASTBACK.CAT catalog), on miniz
    qa/          Q&A. core/: qa::Assistant - the Intelligent Assistant: an English request about an
                 fc::Db (field names and plurals, taught synonyms, values in the file, state names,
                 more than / less than / between, how many, total, average, highest, lowest, sorted
                 by) becomes a Request that is said back ("Shall I do the following?") and run;
                 synonyms kept as <DB>.IA (qaia.cpp); tests/test_qa.cpp. dos/qanda.cpp: the Q&A 4
                 look - main menu, File (Design, Add, Search/Update with Q&A retrieve specs, Mass
                 update, Remove, Copy), Report (Retrieve and Column/Sort specs, saved in <DB>.RPT),
                 Write (an Editor; *Field* merge with page breaks between letters), Assistant (Ask,
                 Teach, Get acquainted) and Utilities (comma-separated export, XTree for DOS files)
    pdx/         Paradox. core/: pdx::Table - a .DBF (read and written by db/core's xb::Table) plus a
                 .PXS with the Paradox field names, types and key (pdxtable.cpp); Query By Example -
                 conditions, example elements joining tables, calc and summaries, insert / delete /
                 changeto / find, query text for scripts (pdxquery.cpp); tests/test_pdx.cpp.
                 dos/paradox.cpp: the workspace of images, Edit / CoEdit / DataEntry, Create,
                 Restructure, Sort, reports, Tools and PAL-style keystroke scripts
amber/           Amber Pro, a separate Qt 6 program (Ami Pro 3 / Word Pro / DeScribe looks)
```

## Looks

A look is a `Theme` (shell/app.h). Two families:

| family   | draws with                    | implements                        | mouse coordinates |
|----------|-------------------------------|-----------------------------------|-------------------|
| `LF_DOS` | `Screen` text cells (80x25+)  | `draw(Screen&)`                   | cells             |
| `LF_OS2` | `Canvas` pixels + fonts       | `paint(Canvas&)`                  | pixels            |

A third kind, `LF_EXTERNAL`, is a look provided by another program of the suite. Its registry row
has no factory, only `extArg`: choosing it calls `App::openInSuiteProgram`, which saves (or
exports a .docx copy), starts `AmberPro\AmberPro.exe --interface <extArg> <file>` and keeps the
current look; the disk watch offers to reload when Amber Pro saves. Amber Pro's View > Interface >
RetroWrite DOS looks... starts RetroWrite with the file (a running RetroWrite receives it).
`App::amberProPath` looks for Amber Pro in the INI's AmberPro=, then AmberPro\ beside the exe,
then inside the exe: release builds embed resource 3, a zip of build/AmberPro (tools/build-amber.sh;
build.sh adds -DRW_AMBERPRO when res/amberpro.zip exists), which miniz unpacks on first use to
%LOCALAPPDATA%\RetroWrite\AmberPro; stamp.txt there holds the zip's size and Adler-32 so a new
exe refreshes the copy. Without Amber Pro anywhere, the DeScribe 5 entry opens the built-in
DeScribe 4 look (TH_DESCRIBEN) instead.

Both get `onKey`, `onChar`, `onMouse`, `onWheel`, `onActivate`, `requestClose`, `idle`. The
global overlays (Ctrl-Shift-O/L/F/H/J/M/D/B/W/R/P/G) work over both: on an OS/2 look the host
draws them as a VGA text layer on top of the canvas.

To add a look:
1. Write the Theme in `apps/<app>/dos/` or `apps/<app>/os2/` with a `Theme* makeXxx(App&)`.
2. Add an id to `ThemeId` (app.h; ids are stable: they are saved in the settings).
3. Add a row to the table in `shell/looks.cpp`: id, command-line key and aliases, name, year,
   app, family, picker group, factory. The picker, Ctrl-Shift-T, the command line (`/key`) and
   the settings pick it up from there. `build.sh` compiles every .cpp under `src/`.

OS/2 looks build their screens from `render/pm/pmui.h`: `pmDrawFrame` (frame window, title bar,
system menu, min/max), `PmMenuBar` (menu bar and pull-downs with mnemonics, F10, Alt+letter,
mouse), `PmScroll`, `PmDialog` (static text, entry fields, list boxes, check boxes, buttons,
group boxes; Tab, Enter, Esc, Alt+mnemonic, mouse) and `pmMessageBox`. Colours are the OS/2 2.x
system colours (`PM_*`), fonts the logical `PMF_*` fonts or `createFont`. Sizes are written for
96 dpi and scaled with `Canvas::S()`; the user's zoom (Ctrl-Shift-+/-) changes `Canvas::scale`.
RetroWrite help (`shell/help.cpp`, Ctrl-Shift-F1) is an overlay like the look picker: one topic
per look, written in `tools/help/*.txt` and compiled into `shell/helptext.cpp` by
`tools/help/mkhelp.py`. A topic's `F1: no` line lets plain F1 open the help in that look.

An entry field that gets the focus from the keyboard has its text selected, so typing replaces
it, as in PM. A look with several windows uses `render/pm/pmdesk.h`: each window is a `PmWin`
(paint its client, command, key, ch, mouse, tick, canClose); `PmDesk` draws the frames and
routes input; window rectangles are kept at scale 1.

## Apps

`APP_WRITE` looks edit `Document` + `Editor` (`App::eds`). `APP_SHEET` looks (Lotus 1-2-3) edit a
`sheet::Sheet` kept by the look module for the whole session, so a second spreadsheet look (1-2-3/G,
Quattro) would share it. Harvard Graphics keeps its presentation the same way. A new app adds:
- its model under `core/` or `apps/sheet/` (cells, formulas, recalculation, file formats),
- its open-documents list in `App` next to `eds` (each document knows its app),
- its looks with `app = APP_SHEET` in the registry; the picker groups looks by app.
Shared services (printing/PDF, macros, merge data, settings, backups, signing) are reused.

## Tests

`tests/run_tests.sh` builds and runs: the self-test (formats, structure, styles, headers),
the revision, merge, extras and run-parser tests, and the randomized fuzz test of editing,
undo and incremental layout (ASan/UBSan). `tests/perf.cpp` times a 1,000,000-line file.
