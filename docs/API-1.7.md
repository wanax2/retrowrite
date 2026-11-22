# RetroWrite 1.7 – core API for the looks

Everything below is implemented and tested. Each look should put it behind its OWN period UI
(the original program's keys, menus and wording; where the original had the feature use its
real keys; where it did not, add a tasteful "RetroWrite extra" in that program's style). Global
overlays exist for every feature, so nothing is unreachable — but users expect the period way.

## Global overlays (already work in every look; don't reassign these keys)
Ctrl-Shift-O settings · L look picker · T next look · F find in files · +/-/0 zoom ·
W word count + goal · M mail merge · B compile/run output · D revisions/compare/comments ·
R record macro on/off · P play macro · G glossary · J outline · H page setup (header/footer/page numbers)
From look code: `A.openWordCount()`, `A.openMerge(e)`, `A.openRunOutput()`, `A.openRevisions(e)`,
`A.openOutline(e)`, `A.openPageSetup(e)`, `A.openSettings()`.

## 1. Headers, footers, page numbers (doc.h DocSettings, editor.h)
- `doc->set.header`, `doc->set.footer`: `std::vector<Para>` (empty = none). May contain `FIELD_PAGE`
  / `FIELD_PAGES` characters (doc.h). Printed in the top/bottom margin (fileio pageRuns), saved in
  DOCX/RTF. Not part of the body layout (they never appear in the text on screen — show them in the
  look's own way: WP shows nothing in the text but has Alt-F8/Shift-F8 menus and the header editor;
  Word 5 shows running heads as marked paragraphs only in its own way — a separate edit window is fine).
- `doc->set.pageNumPos` (WP 4.2's 0..8: 0 none, 1 TL, 2 TC, 3 TR, 4 alternating top, 5 BL, 6 BC,
  7 BR, 8 alternating bottom), `pageNumStart`, `pageNumFmt` (0 arabic, 1 i, 2 I), `hfSkipFirst`.
- Undoable setters: `e.setHeader(bool footer, const Frag&)`, `e.setPageNumbers(pos, start, fmt)`,
  `e.setSkipFirstPage(bool)`.
- `pageNumberText(set, page)`, `fieldText(set, field, page, pages)` (fileio.h) for previews/status.
- WordStar: dot commands `.he text`, `.fo text`, `.pn n`, `.op` (omit page numbers) — `#` in .he/.fo
  is the page number in real WordStar. The WS look should turn them into the settings when it prints
  / exports PDF / saves DOCX (and may offer to turn settings back into dot lines).

## 2. Styles and outline (doc.h StyleDef, Document::styles, editor.h)
- `Para::style` indexes `doc->styles`; built-ins: STY_NORMAL, STY_TITLE, STY_HEADING1..4, STY_QUOTE.
  `doc->levelOf(P)` = outline level (0 body, 1..9). Style character formatting is applied when
  drawn (rowCells ORs `styleOf(P).attr` into RowCell::a), not stored in the characters.
- `e.setStyle(int style, bool toEnd=false)`, `e.styleAt()`, `e.headingLevelAt()`,
  `e.outline()` (vector of {p, level, text}), `e.outlineMove(dir)` (heading + its section up/down),
  `e.outlineLevel(delta)` (promote -1 / demote +1), `e.renumberHeadings(bool on)` (literal "1." "1.1").
  `doc->addStyle(StyleDef)`, `doc->findStyle(name)` for user styles (Word 5 style sheets, WP 5.1 Styles).

## 3. Mail merge (merge.h)
- Field syntaxes in the main document: Word «Name» / <<Name>> + «DATA file», «IF..»«ELSE»«ENDIF»,
  «NEXT»; WordStar &Name& &Name/O& + .DF file / .RV a,b,c; WP ^Fn^ ^N ^D ^P^P ^Q (or U+0006 for ^F),
  WP 5.1 {FIELD}n~ {NEXT RECORD} ...
- `mergeFieldFrag(name, MSYN_WORD|MSYN_WORDSTAR|MSYN_WP|MSYN_WP51, number, attr)` → Frag to insert.
- `loadMergeDataFor(main, path, data, err)` (CSV/XLSX/WP secondary/WS data/DOCX table),
  `mergeDocuments(main, data, out, err, MergeOpts{pageBreaks, first, last}, MergeResult*)`.
- `mergeDataFileOf(main)`, `mergeNamesOf(main)`, `mergeFieldsUsed(main)`.
- Output into a new document: `Editor* ne = A.newDoc(); ne->doc->takeContent(std::move(out)); ne->doc->dirty = true;`
  (check how merge.cpp does it — copy that), or print/PDF.

## 4. Macros, glossary, backup, word count, live spelling (app.h, extras.cpp)
- `A.macroRecord(name)`, `A.macroStop()`, `A.macroRecording()`, `A.macroPlay(name, times)`,
  `A.macroNames()`, `A.macroDelete(name)`. Names are free text (e.g. WP "ALTA" for Alt-A, "LETTER").
  The key that starts/stops recording from inside a look is not recorded (handled).
- Glossary: `A.glossaryExpand(e)` (word before cursor → entry), `A.glossaryInsert(e, name)`,
  `A.glossaryDefine(name, frag)`, `A.glossaryDelete(name)`, `A.glossaryNames()`.
- Settings: `A.set.backupMinutes` (0 off), `A.set.keepBak`, `A.set.liveSpell`, `A.set.userName`
  — then `A.saveSettings()`.
- `A.wordStats(e)` → {words, chars, charsNoSpace, paras, lines, pages} (block if marked; cached).
  `e.doc->wordGoal`.
- Live spelling: `const std::vector<SpellErr>* v = A.spellLive(*e.doc, p)` (nullptr = nothing to
  mark); each {start, len} in P.t offsets → `fx |= FX_WAVY` (+ optional colour). Copy the vector
  before calling spellLive again.

## 5. Revisions, compare, comments (editor.h, revise.h, layout.h)
- `e.tracking()`, `e.setTracking(bool)`, `e.nextRevision(dir)` (selects the run),
  `e.acceptRevisions(bool all)`, `e.rejectRevisions(bool all)`, `e.revisionCount()`.
- Comments: `e.insertComment(frag, A.set.userName → fromW)`, `e.commentAt()`, `e.setCommentText(id, frag)`,
  `e.deleteComment(id)`, text in `doc->comments[id].text` (author, initials, date).
- Compare: `compareDocuments(older, newer, out)` (revise.h) → open `out` as a new document.
- Attributes: A_INS (inserted) / A_DEL (deleted) on characters. Rendering for looks with their own
  renderer (layout.h helpers): `fx |= revisionFx(rc.a)`, `at = revisionAttr(rc.a, at, insColour, delColour)`
  (0 = derived), `RC_COMMENT` cells: `at = commentAttr(base, own)`, glyph COMMENT_GLYPH (or the look's).
  The shared look.h drawText already does all of this (TextStyle ins/del/comment/misspell/commentGlyph).
- Typing/deleting while tracking is handled by the model; nothing to do in look code for that.

## 6. Compile / run (app.h, run.h)
- `A.runBuild(e, App::RUN_COMPILE | RUN_RUN | RUN_BUILDRUN)`, `A.runStop()`, `A.runNext(±1)`,
  `A.runGoto(i)`, state in `A.run` (running, output lines, msgs {file,line,col,kind,text}, cur, seq).
  Code files only (`synLangFor(path) != SL_NONE` or a known extension); for documents keep the
  look's existing meaning of those keys.

## Rules
- Don't change shared files (doc.*, editor.*, layout.*, fileio.*, look.h, app.h, main.cpp,
  overlay.cpp, extras.cpp, run.*, merge.*, revise.*, outline.cpp). If you need a core change,
  describe it in your report (or work around it in your look).
- Update each look's help screens / help text and menus for the new features.
