# Amber Pro 2.3 (desktop edition)

A paragraph-style word processor in the manner of Lotus Ami Pro for OS/2, written in C++ with Qt 6.
It is a port of the browser edition of Amber Pro, with new features added.

## What it does

**Carried over from the browser edition**

- Named paragraph styles on function keys, as in Ami Pro 3.0's own default style sheet: F2 Body Text,
  F3 Body Single, F4 Bullet, F5 Bullet 1, F6 Number List, F7 Subhead, F8 Title, F9 Header, F11 Footer.
  New styles you create take F10 and F12.
- Modify Style changes every paragraph that uses the style. Bold or italic you typed by hand is kept.
- Each style can set the next style. For example, pressing Enter after a Title starts a Body Text paragraph.
- A Styles box (a dockable panel), SmartIcons, a status bar (style, font, size, page, Rev, Ins/Type, clock).
- Layout, Draft and Outline modes. Outline can collapse the document to headings only.
- Real pages: margins, headers and footers (`#` = page number), page breaks, Letter/Legal/A4/A5, portrait or landscape.
- Find & Replace, Doc Info, Sort Paragraphs, change case, Insert Date, typeover.

**New in 2.0**

- **Printing**: Print, Print Preview and PDF export, with headers, footers and page numbers.
- **Revision marking** (Tools › Revision Marking, Ctrl+Shift+E): insertions in blue, deletions struck through in red,
  stamped with your name and the time. Review with Next / Accept / Reject / Accept All / Reject All, or right-click
  a mark. Saved to .docx as real Word tracked changes, and tracked changes in Word files come back as revision marks.
- **Mail merge** (Tools › Merge): pick a CSV or tab-separated data file, insert «fields», then Merge to New
  Document. You can merge all records, a range, or only records where one field equals a value. Merge fields
  are saved to .docx as Word MERGEFIELDs.
- **Frames that text wraps around**: left, right or in line. You can set their width, border, shading and inside
  margin, and put pictures in them (Frame › Insert Picture).
- **Tables**: insert or delete rows and columns, merge and split cells, shade cells.
- **Ruler** with indent markers you can drag for the current paragraph.
- **Several documents open at once** in their own windows (Window › Cascade / Tile), like Ami Pro.
- **Style sheets as files**: Style › Save as Style Sheet (.sty) and Use Another Style Sheet.
- **Auto-timed save** and your revision-mark name are set in Tools › User Setup.

## New in 2.3

- **Spell check.** Words that aren't in the dictionary get a red squiggle as you type; right-click one for
  suggestions, Ignore All or Add to Dictionary. Tools › Spell Check (Ami Pro), Edit › Check Spelling, Ctrl+F2
  (Word Pro, shown as a bar under the SmartIcons, as the original did) or Words › Spell document, Ctrl+Q
  (DeScribe) walks through the document with Replace, Replace All, Skip, Skip All and Add To Dictionary.
  DeScribe's Spell word (Ctrl+W), Spell selection and Proper names are there too. The checker is Amber Pro's own
  code and reads standard Hunspell dictionaries; the English (US) one is included. Drop another language's
  `.aff` and `.dic` into the `dict` folder and choose it in User Dictionary.
- **Thesaurus.** Meaning variations on the left, synonyms on the right, Replace, Lookup and Previous, as in
  Ami Pro. It finds "running" under "run" and "houses" under "house". About 145,000 entries, from WordNet.
- **Power Fields** (Ami Pro's Edit › Power Fields; Word Pro's Text › Insert Other; DeScribe's Page › Fields):
  DATE, TIME, CREATEDATE, REVISIONDATE, PAGE, NUMPAGES, FILENAME, PATH, TITLE, AUTHOR, WORDS, SEQ (running
  numbers such as Figure 1, Figure 2) and CALC (arithmetic). Update, Update All, Next Field and Prev Field;
  fields update themselves before printing. Hover over one to see its code. They are saved to Word as real
  Word fields and come back from Word files the same way.
- **Drawing** (Ami Pro's Tools › Drawing, Word Pro's Create › Drawing): lines, arrows, rectangles, rounded
  rectangles, ellipses, polygons, freehand lines and text, with line and fill colors, line width, snap to grid,
  bring to front and send to back. The drawing goes into a frame; double-click it to change it later.
- **Word Pro's Page Sorter** (View › Page Sorter): small pages in rows. Double-click one to go there, or drag one
  to a new place to move that page's text. Undo puts it back.
- **Word Pro's split views** (View › Split Left-Right, Split Top-Bottom, Clear All Splits): two panes on the
  same document, so you can work on page 1 and page 30 at once.
- Word Pro's look starts without the Styles box, like the original. Each look remembers whether you turned it on.

## Three interfaces

**View › Interface** switches between three complete looks. Documents open the same in all of them.
Each one was modeled on the real program's menu and keyboard tables, read from the original OS/2 discs;
every icon and every word of help text is new.

**Amber Pro** (the default) follows **Lotus Ami Pro 3.0 for OS/2**.

- Ami Pro's menu bar: File, Edit, View, Text, Style, Page, Frame, Tools, Window, Help. A **Table** menu appears
  while the cursor is in a table, and an **Outline** menu in Outline mode.
- Ami Pro's keys: Ctrl+A Modify Style, Ctrl+Y Select a Style, Ctrl+T Fast Format, Ctrl+W Word Underline,
  Ctrl+N Normal, Ctrl+D Full Page, Ctrl+M Draft Mode, Ctrl+Q SmartIcons, Ctrl+G Go To, Ctrl+K Glossary,
  Alt+Backspace undo, Shift+Del/Ctrl+Ins/Shift+Ins cut, copy and paste (Ctrl+X/C/V work too), and
  Alt+arrows to promote, demote and move outline items.
- **Full Page** and **Facing Pages** views show whole pages; click a spot to go back to it in Layout mode.
- **Fast Format**: pick up the look of the selected text, then drag across other text to paint it. Esc stops.
- **Show Clean Screen** hides everything but the page. **Revert to Saved**, **Paste Special** (plain text),
  **Spacing**, and **Generate TOC** (a table of contents from Title and Subhead, with page numbers).
- Gray Presentation Manager dialogs with a navy selection.

**Word Pro** follows **Lotus Word Pro (SmartSuite 1.7 for OS/2)**.

- Word Pro's menu bar: File, Edit, View, Create, Window, Help, plus a menu that changes with what you are in:
  **Text** in text, **Frame** in a frame, **Table** in a table.
- **The InfoBox** (Alt+Enter, or Text › Text Properties): a floating box that stays open and changes whatever
  is selected. *Properties for* switches between Text (font, alignment and spacing, bullets, styles), Page
  (paper, orientation, margins, header and footer), Frame (placement, width, border, shading) and Table cell.
- **Two rows of SmartIcons**: the universal set, and a context set that swaps when you move into a table,
  a frame or an outline.
- Word Pro's keys: Ctrl+Y applies a named style, F4/Shift+F4 enlarge and reduce text, F7/Shift+F7 indent and
  outdent, Alt+PgUp/Alt+PgDn collapse and expand, Ctrl+Enter page break, Ctrl+Z / Ctrl+Shift+Z undo and redo.
  Styles are not on function keys, as in the original.
- Word Count, Table of Contents (Create › Other Document Part), Select › Word/Sentence/Paragraph, Close All
  Windows, Tile Top-Bottom.

**Classic** follows **DeScribe 5**, the OS/2 word processor.

- Menus laid out the DeScribe way: File, Edit, View, Words, Style, Page, Utilities, Options, Window, Help.
- A teal desk, a gray button bar with 35 bold icons, a two-row ruler with tab stops, and red margin guides on the page.
- A status line that reads *Text line 12 (modified). Font: Times New Roman 12 Style: \Document\Indented*,
  with Page « » buttons to step through pages.
- **A tree of styles.** Every style is based on another. Change *Document* and every style under it follows,
  except where a child sets its own value. The style palette shows the tree; Style › Style manager creates,
  changes and deletes styles in it. Word files keep the tree as "based on" styles.
- **The original keys**: Ctrl+S defines a search, Ctrl+F and Ctrl+B search forward and back, Ctrl+Shift+B/I/U
  for bold, italic and underline, Ctrl+Shift+L/R/C/J for alignment, Ctrl+L and Ctrl+G go to a line or page,
  Ctrl+I and Ctrl+E import and export, Alt+Shift+S breaks the page, Alt+Backspace undoes, F3 exits, and
  Alt+1–Alt+9 apply styles. **Options › Modern keyboard** keeps today's Ctrl+S/Ctrl+Z/Ctrl+B instead.

New commands on the classic menus:

- File › New from layouts: Document, Letter, Memo, Fax cover, Outline, Resume
- Import (insert another file at the cursor) and Export (save a copy as .docx, .odt, PDF, HTML, Markdown or text)
- Print the current page
- Append (Cut) and Append (Copy) add to what is already on the clipboard
- Copy ruler style / Paste ruler style move indents, spacing, alignment and tabs between paragraphs
- Insert character, Go to line, Go to page, Next frame, Show paragraph marks
- Readability: Flesch reading ease, Flesch-Kincaid grade, Gunning fog
- Quick format, Indents, Small capitals and All capitals, Style status
- Table row and column math (sum and average of the cells to the left or above)
- Glossaries: define named snippets and expand them with Alt+L
- Revision marking › Previous

## File formats

| Format | Open | Save | Notes |
|---|---|---|---|
| Amber Pro document `.amp` | yes | yes | Keeps everything: styles, frames, pictures, revisions, merge fields and data |
| Word `.docx` | yes | yes | Styles, fonts, bold/italic/underline, tables, pictures, page setup, header/footer, tracked changes, MERGEFIELDs |
| Browser-edition `.html` | yes | | Styles, frames and page setup come across |
| HTML `.html` | yes | yes | |
| Markdown `.md` | yes | yes | Headings map to Title/Subhead, lists to the list styles |
| Plain text `.txt` | yes | yes | |
| OpenDocument `.odt` | | yes | |
| PDF | | yes | Same output as printing |

Floating frames are written into .docx as normal paragraphs where the frame sat, because Word text boxes aren't supported.

## Building on Windows

1. Install Qt with the [Qt Online Installer](https://www.qt.io/download-qt-installer) (a free Qt account is needed).
   Select:
   - **Qt 6.x › MinGW 64-bit** (any 6.4 or newer; 6.8 LTS is a good choice)
   - **Developer and Designer Tools › MinGW 64-bit**, **CMake**, **Ninja**
2. In PowerShell, from this folder:

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\build.ps1
   ```

   The script finds Qt under `C:\Qt` (or pass `-QtDir C:\Qt\6.8.3\mingw_64`), builds, and puts a
   ready-to-run copy with its Qt DLLs and the `dict` folder (dictionary and thesaurus) in `dist\`. Run `dist\AmberPro.exe`. You can copy the whole `dist`
   folder to your other computers.

**Alternative: Qt Creator.** Open `CMakeLists.txt`, pick the MinGW or MSVC kit, set the build type to Release,
and press Ctrl+B.

**Command line with Visual Studio.** From an "x64 Native Tools Command Prompt for VS 2022":

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64
cmake --build build
C:\Qt\6.8.3\msvc2022_64\bin\windeployqt build\AmberPro.exe
```

## Building on Linux

```sh
sudo apt install qt6-base-dev cmake g++     # Debian/Ubuntu
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/AmberPro
```

## Self-test

`-DAMBER_BUILD_TESTS=ON` builds `amber_selftest`, which runs without a display and checks styles,
native/.docx/Markdown/browser-file round trips, revision marking, mail merge, PDF export, tables, and the menus and keys of all three interfaces:

```sh
QT_QPA_PLATFORM=offscreen ./build/amber_selftest /tmp/amber-test
```

## Command-line options

`AmberPro.exe file1.amp file2.docx` opens files. `--native-style` uses the Windows look instead of the
gray Presentation Manager-style palette.

## Source layout

| File | Purpose |
|---|---|
| `src/DocEdit.*` | Editor: page view, styles, revision marking, merge fields, outline |
| `src/StyleSheet.*` | Paragraph styles and the default style sheet |
| `src/MainWindow.*` | Menus, SmartIcons, Styles box, status bar, commands |
| `src/MainWindowClassic.cpp` | Interface switching, the three key maps, and the classic (DeScribe-style) menus and commands |
| `src/MainWindowLotus.cpp` | Ami Pro 3.0 and Word Pro menus, context menus and SmartIcons, and their commands |
| `src/InfoBox.*` | Word Pro's InfoBox |
| `src/PageOverview.*` | Full Page, Facing Pages and Page Sorter views |
| `src/Speller.*` | Spell checker (reads Hunspell dictionaries) and thesaurus |
| `src/Spelling.*` | Squiggles, spell check box and bar, thesaurus and user dictionary dialogs |
| `src/Fields.*` | Power fields |
| `src/Drawing.*` | The drawing editor |
| `src/MainWindowTools.cpp` | Spelling, thesaurus, power field, drawing and split-view commands |
| `dict/` | English (US) dictionary from SCOWL and the WordNet thesaurus, with their licenses |
| `src/DocWindow.*` | One document window (ruler + editor + file identity) |
| `src/Ruler.*` | Ruler with draggable indents |
| `src/FileFormats.*` | .amp, HTML, Markdown, text, ODT, browser-edition import |
| `src/Docx.*`, `src/Zip.*` | Word import/export with a built-in ZIP reader/writer and inflater |
| `src/Printing.*` | Print, preview, PDF with headers and footers |
| `src/MailMerge.*` | CSV data and merging |
| `src/Dialogs.*` | Style, page, frame, table, find, doc info and merge dialogs |
| `src/Icons.*` | SmartIcons drawn in code |
