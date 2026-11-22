// The two Lotus interfaces: Ami Pro 3.0 for OS/2 (the "Amber Pro" profile) and Word Pro 97 for OS/2.
// Menus and keys were taken from the programs' own resource tables; artwork and wording are original.
#include "MainWindow.h"
#include "Dialogs.h"
#include "DocEdit.h"
#include "DocWindow.h"
#include "Icons.h"
#include "InfoBox.h"
#include "Printing.h"
#include <QAbstractTextDocumentLayout>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QRadioButton>
#include <QSettings>
#include <QStatusBar>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTextList>
#include <QTextTable>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QDateTime>
#include <QInputDialog>
#include <QRegularExpression>
#include <QLocale>
#include <functional>

static QAction* lact(QObject* parent, const QString& text, std::function<void()> fn, const QString& icon = {}) {
    auto* a = new QAction(text, parent);
    if (!icon.isEmpty()) { a->setIcon(smartIcon(icon)); a->setProperty("iconId", icon); }
    QObject::connect(a, &QAction::triggered, parent, [fn] { fn(); });
    return a;
}

void MainWindow::buildLotusActions() {
    aRevert = lact(this, "&Revert to Saved", [this] { revertToSaved(); });
    aPasteSpecial = lact(this, "Paste &Special...", [this] { pasteSpecial(); });
    aGoTo = lact(this, "&Go To...", [this] { goTo(); });
    aFullPage = lact(this, "&Full Page", [this] { setOverview(aFullPage->isChecked() ? DocWindow::FullPage : DocWindow::NoOverview); }, "fullpage");
    aFacing = lact(this, "F&acing Pages", [this] { setOverview(aFacing->isChecked() ? DocWindow::FacingPages : DocWindow::NoOverview); });
    aStandardView = lact(this, "&Standard", [this] { setOverview(DocWindow::NoOverview); });
    for (QAction* a : {aFullPage, aFacing}) a->setCheckable(true);
    aCleanScreen = lact(this, "Show Clean Scree&n", [this] { cleanScreen(aCleanScreen->isChecked()); });
    aCleanScreen->setCheckable(true);
    aWordUnderline = lact(this, "&Word Underline", [this] { wordUnderline(); });
    aFastFormat = lact(this, "Fas&t Format", [this] { fastFormat(); }, "fastformat");
    aFastFormat->setCheckable(true);
    aRedefineStyle = lact(this, "&Define Style", [this] { redefineStyle(); });
    aSelectStyle = lact(this, "S&elect a Style", [this] { selectStyle(); });
    aEnlarge = lact(this, "&Enlarge Text", [this] { resizeText(true); });
    aReduce = lact(this, "&Reduce Text", [this] { resizeText(false); });
    aIndentMore = lact(this, "In&dent", [this] { indentStep(true); });
    aIndentLess = lact(this, "O&utdent", [this] { indentStep(false); });
    aWordCount = lact(this, "&Word Count...", [this] { wordCount(); });
    aToc = lact(this, "Generate TO&C...", [this] { generateToc(); });
    aPromote = lact(this, "&Promote", [this] { outlineMove(0); });
    aDemote = lact(this, "&Demote", [this] { outlineMove(1); });
    aMoveUp = lact(this, "Move &Up", [this] { outlineMove(2); });
    aMoveDown = lact(this, "Move Do&wn", [this] { outlineMove(3); });
    aExpand = lact(this, "&Expand", [this] { outlineMove(4); });
    aContract = lact(this, "&Contract", [this] { outlineMove(5); });
    aInfoBox = lact(this, "Te&xt Properties...", [this] { showInfoBox(); }, "infobox");
    aSpacing = lact(this, "&Spacing...", [this] { lineSpacing(); });
    aSelWord = lact(this, "&Word", [this] { selectUnit(0); });
    aSelSentence = lact(this, "&Sentence", [this] { selectUnit(1); });
    aSelPara = lact(this, "&Paragraph", [this] { selectUnit(2); });
    aSelRow = lact(this, "Select &Row", [this] { selectUnit(3); });
    aSelCol = lact(this, "Select C&olumn", [this] { selectUnit(4); });
    aSelTable = lact(this, "Select Entire Ta&ble", [this] { selectUnit(5); });
    aCloseAll = lact(this, "Close &All Windows", [this] { m_mdi->closeAllSubWindows(); });
    aTileTB = lact(this, "Tile &Top-Bottom", [this] {
        auto list = m_mdi->subWindowList();
        if (list.isEmpty()) return;
        int h = m_mdi->viewport()->height() / int(list.size()), y = 0;
        for (QMdiSubWindow* sw : list) { sw->showNormal(); sw->setGeometry(0, y, m_mdi->viewport()->width(), h); y += h; }
    });
    aProfileWordPro = lact(this, "&Word Pro (Word Pro 97 style)", [this] { applyProfile(WordProProfile); });
    aProfileWordPro->setCheckable(true);
    if (auto* g = aProfileAmber->actionGroup()) g->addAction(aProfileWordPro);
}

// ================================================================ Ami Pro 3.0 menus

void MainWindow::buildMenusAmber() {
    QMenu* m = menuBar()->addMenu("&File");
    m->addActions({aNew, aOpen, aClose});
    m->addSeparator();
    m->addActions({aSave, aSaveAs, aRevert});
    m->addSeparator();
    m->addActions({aPicture, aDocInfo});
    m_recentMenu = m->addMenu("Open Rece&nt");
    rebuildRecent();
    m->addSeparator();
    QMenu* mg = m->addMenu("Mer&ge");
    mg->addActions({aMergeData, aMergeField, aMergeView});
    mg->addSeparator();
    mg->addAction(aMergeRun);
    m->addActions({aPrint, aPreview, aPdf});
    m->addSeparator();
    m->addAction(aExit);

    m = menuBar()->addMenu("&Edit");
    m->addActions({aUndo, aRedo, aCut, aCopy, aPaste, aPasteSpecial});
    m->addSeparator();
    m->addActions({aFind, aGoTo});
    m->addSeparator();
    QMenu* ins = m->addMenu("&Insert");
    ins->addAction("&Bullet", this, [this] { if (ed()) ed()->textCursor().insertText(QString::fromUtf8("•\t")); });
    ins->addAction("&Date/Time", this, [this] { insertDate(); });
    ins->addAction(aInsertChar);
    ins->addSeparator();
    ins->addAction(aMergeField);
    ins->addAction("G&lossary Record...", this, [this] { glossaryLookup(); });
    ins->addAction("Define Glossary Record...", this, [this] { glossaryDefine(); });
    ins->addSeparator();
    ins->addAction(aPageBreak);
    QMenu* pf = m->addMenu("Power &Fields");
    pf->addActions({aFieldInsert, aFieldUpdate, aFieldUpdateAll, aFieldNext, aFieldPrev});
    m->addSeparator();
    m->addAction(aSelectAll);

    m = menuBar()->addMenu("&View");
    m->addActions({aFullPage, aStandardView, aFacing});
    m->addSeparator();
    m->addActions({aLayout, aOutline, aDraft, aCollapse});
    m->addSeparator();
    m->addActions({aShowIcons, aCleanScreen, aShowRuler, aShowStyles, aShowFields, aShowClock});
    m->addSeparator();
    m->addAction("View &Preferences...", this, [this] { userSetup(); });
    QMenu* ui = m->addMenu("&Interface");
    ui->addActions({aProfileAmber, aProfileClassic, aProfileWordPro});
    ui->addSeparator();
    ui->addAction(aRetroWrite);

    m = menuBar()->addMenu("&Text");
    m->addAction("&Font...", this, [this] { quickFormat(); });
    QMenu* al = m->addMenu("&Alignment");
    al->addActions({aLeft, aCenter, aRight, aJustify});
    m->addAction("In&dention...", this, [this] { indentsDialog(); });
    m->addAction(aSpacing);
    m->addSeparator();
    m->addActions({aNormal, aBold, aItalic, aUnderline, aWordUnderline});
    QMenu* caps = m->addMenu("&Caps");
    caps->addActions({aUpper, aLower, aInitial});
    caps->addAction("&Small Caps", this, [this] { setCaps(1); });
    QMenu* fx = m->addMenu("Special &Effects");
    fx->addActions({aSuper, aSub, aStrike, aColor});
    m->addSeparator();
    m->addAction(aFastFormat);

    m = menuBar()->addMenu("&Style");
    m->addActions({aStyleCreate, aStyleModify, aRedefineStyle});
    m->addSeparator();
    m->addActions({aStyleSave, aStyleUse});
    m->addAction("Style Ma&nagement...", this, [this] { styleManager(); });
    m->addSeparator();
    m->addAction(aSelectStyle);
    m->addAction(aShowStyles);
    m->addAction(aStyleReset);

    m = menuBar()->addMenu("&Page");
    m->addAction("&Header/Footer...", this, [this] { pageLayout(); });
    m->addAction(aPageLayout);
    m->addSeparator();
    m->addAction("&Page Numbering...", this, [this] { pageLayout(); });
    m->addAction("&Breaks...", this, [this] { if (ed()) ed()->insertPageBreak(); });

    m = menuBar()->addMenu("F&rame");
    m->addActions({aFrameCreate, aFrameModify, aPicture, aFrameDelete});

    m = menuBar()->addMenu("Too&ls");
    m->addActions({aSpell, aThesaurus});
    m->addActions({aSpellAsYouType, aUserDict});
    m->addAction(aTable);
    m->addSeparator();
    m->addAction(aDrawing);
    m->addAction(aTrack);
    QMenu* rv = m->addMenu("Re&view Revisions");
    rv->addActions({aRevNext, aRevPrev, aRevAccept, aRevReject});
    rv->addSeparator();
    rv->addActions({aRevAcceptAll, aRevRejectAll});
    m->addAction(aToc);
    m->addSeparator();
    m->addActions({aSort, aWordCount, aReadability});
    m->addSeparator();
    m->addActions({aUserSetup, aTypeover});

    // context menus: Table appears in a table, Outline in outline mode, as in Ami Pro
    m_ctxTable = menuBar()->addMenu("T&able");
    m_ctxTable->addAction(aShadeCells);
    m_ctxTable->addSeparator();
    QMenu* ic = m_ctxTable->addMenu("&Insert Column/Row");
    ic->addActions({aRowAbove, aRowBelow, aColLeft, aColRight});
    QMenu* dc = m_ctxTable->addMenu("&Delete Column/Row");
    dc->addActions({aDelRow, aDelCol});
    m_ctxTable->addAction(aDelTable);
    m_ctxTable->addSeparator();
    m_ctxTable->addActions({aSelCol, aSelRow, aSelTable});
    m_ctxTable->addSeparator();
    m_ctxTable->addActions({aMergeCells, aSplitCells});
    QMenu* qa = m_ctxTable->addMenu("Quick &Add");
    qa->addAction("&Row", this, [this] { tableMath(true, false); });
    qa->addAction("&Column", this, [this] { tableMath(false, false); });
    m_ctxOutline = menuBar()->addMenu("&Outline");
    m_ctxOutline->addActions({aPromote, aDemote, aMoveUp, aMoveDown, aExpand, aContract});

    m_windowMenu = menuBar()->addMenu("&Window");
    connect(m_windowMenu, &QMenu::aboutToShow, this, &MainWindow::rebuildWindowMenu);

    m = menuBar()->addMenu("&Help");
    m->addAction("&Keyboard", this, [this] {
        QMessageBox::information(this, "Keyboard",
            "<table cellpadding=3>"
            "<tr><td><b>F2 – F11</b></td><td>Body Text, Body Single, Bullet, Bullet 1, Number List, Subhead, Title, Header, Footer</td></tr>"
            "<tr><td><b>Ctrl+Y</b></td><td>Select a style from a list</td></tr>"
            "<tr><td><b>Ctrl+A</b></td><td>Modify style</td></tr>"
            "<tr><td><b>Ctrl+B / I / U / W</b></td><td>Bold, italic, underline, word underline</td></tr>"
            "<tr><td><b>Ctrl+N</b></td><td>Normal (the style's own look)</td></tr>"
            "<tr><td><b>Ctrl+T</b></td><td>Fast Format: copy formatting, then select text to apply it</td></tr>"
            "<tr><td><b>Ctrl+L / E / R / J</b></td><td>Left, center, right, justify</td></tr>"
            "<tr><td><b>Ctrl+D / Ctrl+M</b></td><td>Full page / draft mode</td></tr>"
            "<tr><td><b>Ctrl+Q</b></td><td>Show or hide SmartIcons</td></tr>"
            "<tr><td><b>Ctrl+F / Ctrl+G</b></td><td>Find &amp; Replace / Go To</td></tr>"
            "<tr><td><b>Ctrl+K</b></td><td>Glossary record</td></tr>"
            "<tr><td><b>Alt+← → ↑ ↓</b></td><td>Outline: promote, demote, move up, move down</td></tr>"
            "<tr><td><b>Alt+Backspace</b></td><td>Undo</td></tr>"
            "<tr><td><b>Shift+Del / Ctrl+Ins / Shift+Ins</b></td><td>Cut, copy, paste (Ctrl+X/C/V also work)</td></tr></table>");
    });
    m->addSeparator();
    m->addAction("&About Amber Pro...", this, [this] {
        QMessageBox::about(this, "About Amber Pro",
            "<b>Amber Pro 2.3</b><br>A paragraph-style word processor modeled on Lotus Ami Pro 3.0 for OS/2. "
            "View › Interface also offers the DeScribe and Word Pro looks.<br><br>Built with Qt " QT_VERSION_STR ".");
    });
}

// ================================================================ Word Pro menus

void MainWindow::buildMenusWordPro() {
    QMenu* m = menuBar()->addMenu("&File");
    m->addActions({aNew, aOpen, aClose});
    m->addSeparator();
    m->addActions({aSave, aSaveAs});
    m->addSeparator();
    QMenu* ie = m->addMenu("&Import/Export");
    ie->addActions({aImport, aExport, aPdf});
    m->addAction(aPicture);
    m_recentMenu = m->addMenu("Open Rece&nt");
    rebuildRecent();
    m->addSeparator();
    m->addActions({aPrint, aPreview});
    QMenu* sm = m->addMenu("C&hoose Another SmartMaster");
    for (const QString& l : QStringList{"Document", "Letter", "Memo", "Fax cover", "Outline", "Resume"})
        sm->addAction(l, this, [this, l] { newFromLayout(l); });
    QMenu* dp = m->addMenu("&Document Properties");
    dp->addAction(aDocInfo);
    dp->addAction("&Page...", this, [this] { showInfoBox(); if (m_infoBox) m_infoBox->showFor(1); });
    dp->addAction("P&rint Setup...", this, [this] { pageLayout(); });
    QMenu* us = m->addMenu("&User Setup");
    us->addAction(aUserSetup);
    m->addSeparator();
    m->addAction(aExit);

    m = menuBar()->addMenu("&Edit");
    m->addActions({aUndo, aRedo});
    m->addSeparator();
    m->addActions({aCut, aCopy, aPaste, aPasteSpecial});
    m->addSeparator();
    m->addActions({aGoTo, aFind, aSpell, aThesaurus, aUserDict});
    m->addAction("G&lossary...", this, [this] { glossaryLookup(); });
    m->addAction("Define Glossary Entry...", this, [this] { glossaryDefine(); });
    m->addAction(aWordCount);
    m->addSeparator();
    m->addAction(aTrack);
    QMenu* rv = m->addMenu("Re&view Marked Edits");
    rv->addActions({aRevNext, aRevPrev, aRevAccept, aRevReject});
    rv->addSeparator();
    rv->addActions({aRevAcceptAll, aRevRejectAll});
    m->addSeparator();
    m->addAction(aSelectAll);

    m = menuBar()->addMenu("&View");
    m->addActions({aLayout, aDraft, aPageSorter, aFacing});
    m->addSeparator();
    m->addActions({aFullPage, aStandardView});
    m->addSeparator();
    QMenu* sh = m->addMenu("Show/&Hide");
    sh->addActions({aShowIcons, aShowRuler, aCleanScreen, aOutline, aShowStyles, aSpellAsYouType, aShowFields, aShowClock});
    m->addAction("Set &View Preferences...", this, [this] { userSetup(); });
    m->addSeparator();
    m->addActions({aSplitLR, aSplitTB, aSplitClear});
    m->addSeparator();
    QMenu* ui = m->addMenu("&Interface");
    ui->addActions({aProfileAmber, aProfileClassic, aProfileWordPro});
    ui->addSeparator();
    ui->addAction(aRetroWrite);

    m = menuBar()->addMenu("&Create");
    m->addActions({aFrameCreate, aTable, aDrawing});
    m->addAction(aPicture);
    m->addSeparator();
    QMenu* odp = m->addMenu("Other Doc&ument Part");
    odp->addAction(aToc);
    m->addSeparator();
    m->addAction(aMergeField);

    // context menus: Text normally, Frame in a frame, Table in a table
    m_ctxText = menuBar()->addMenu("&Text");
    m_ctxText->addAction(aInfoBox);
    m_ctxText->addSeparator();
    m_ctxText->addAction("&Font && Color...", this, [this] { quickFormat(); });
    m_ctxText->addAction("&Bullets && Numbers...", this, [this] { showInfoBox(); });
    QMenu* ns = m_ctxText->addMenu("Named St&yles");
    ns->addAction("&Create...", this, [this] { styleDialog(true); });
    ns->addAction("&Redefine...", this, [this] { redefineStyle(); });
    ns->addAction(aSelectStyle);
    ns->addAction("&Manage...", this, [this] { styleManager(); });
    ns->addSeparator();
    ns->addAction("Reset to &Style", this, [this] { clearFormatting(); });
    m_ctxText->addSeparator();
    m_ctxText->addAction(aNormal);
    QMenu* at = m_ctxText->addMenu("&Attributes");
    at->addActions({aBold, aItalic, aUnderline, aWordUnderline, aStrike, aSuper, aSub});
    at->addAction("S&mall Caps", this, [this] { setCaps(1); });
    at->addSeparator();
    at->addActions({aEnlarge, aReduce});
    m_ctxText->addAction(aFastFormat);
    QMenu* al = m_ctxText->addMenu("Ali&gnment");
    al->addActions({aLeft, aCenter, aRight, aJustify});
    al->addSeparator();
    al->addActions({aIndentMore, aIndentLess});
    m_ctxText->addSeparator();
    QMenu* ol = m_ctxText->addMenu("&Outline");
    ol->addActions({aPromote, aDemote, aMoveUp, aMoveDown});
    ol->addSeparator();
    ol->addActions({aExpand, aContract});
    m_ctxText->addSeparator();
    m_ctxText->addAction(aPageBreak);
    QMenu* io = m_ctxText->addMenu("Ins&ert Other");
    io->addAction("&Date/Time", this, [this] { insertDate(); });
    io->addAction(aInsertChar);
    io->addAction(aMergeField);
    io->addSeparator();
    io->addActions({aFieldInsert, aFieldUpdateAll});
    m_ctxText->addSeparator();
    QMenu* mg = m_ctxText->addMenu("&Merge");
    mg->addActions({aMergeRun, aMergeData, aMergeView});
    m_ctxText->addAction(aSort);
    QMenu* se = m_ctxText->addMenu("Sele&ct");
    se->addActions({aSelWord, aSelSentence, aSelPara});

    m_ctxFrame = menuBar()->addMenu("F&rame");
    m_ctxFrame->addAction("&Frame Properties...", this, [this] { showInfoBox(); if (m_infoBox) m_infoBox->showFor(2); });
    m_ctxFrame->addAction(aFrameModify);
    m_ctxFrame->addSeparator();
    m_ctxFrame->addActions({aPicture, aDrawing, aFrameDelete});

    m_ctxTable = menuBar()->addMenu("T&able");
    m_ctxTable->addAction("&Cell Properties...", this, [this] { showInfoBox(); if (m_infoBox) m_infoBox->showFor(3); });
    m_ctxTable->addAction(aShadeCells);
    m_ctxTable->addSeparator();
    QMenu* ti = m_ctxTable->addMenu("&Insert");
    ti->addActions({aRowBelow, aRowAbove, aColRight, aColLeft});
    QMenu* td = m_ctxTable->addMenu("&Delete");
    td->addActions({aDelRow, aDelCol, aDelTable});
    m_ctxTable->addSeparator();
    m_ctxTable->addActions({aMergeCells, aSplitCells});
    m_ctxTable->addSeparator();
    QMenu* ss = m_ctxTable->addMenu("Insert &SmartSum");
    ss->addAction("&Row", this, [this] { tableMath(true, false); });
    ss->addAction("&Column", this, [this] { tableMath(false, false); });
    QMenu* ts = m_ctxTable->addMenu("Selec&t");
    ts->addActions({aSelRow, aSelCol, aSelTable});

    QMenu* w = menuBar()->addMenu("&Window");
    w->addAction("&New Window", this, [this] { newDocument(); });
    w->addAction("&Close Window", this, [this] { m_mdi->closeActiveSubWindow(); });
    w->addAction(aCloseAll);
    w->addSeparator();
    w->addAction("Tile &Left-Right", m_mdi, &QMdiArea::tileSubWindows);
    w->addAction(aTileTB);
    w->addAction("Ca&scade", m_mdi, &QMdiArea::cascadeSubWindows);
    m_windowMenu = w;

    m = menuBar()->addMenu("&Help");
    m->addAction("&Help Topics...", this, [this] {
        QMessageBox::information(this, "Help Topics",
            "<table cellpadding=3>"
            "<tr><td><b>Alt+Enter</b></td><td>Text Properties (the InfoBox)</td></tr>"
            "<tr><td><b>Ctrl+Y</b></td><td>Apply a named style</td></tr>"
            "<tr><td><b>Ctrl+N</b></td><td>Reset to the style's own look</td></tr>"
            "<tr><td><b>Ctrl+T</b></td><td>Fast Format</td></tr>"
            "<tr><td><b>F4 / Shift+F4</b></td><td>Enlarge / reduce text</td></tr>"
            "<tr><td><b>F7 / Shift+F7</b></td><td>Indent / outdent</td></tr>"
            "<tr><td><b>Ctrl+Enter</b></td><td>Page break</td></tr>"
            "<tr><td><b>Ctrl++ / Ctrl+−</b></td><td>Insert / delete a table row</td></tr>"
            "<tr><td><b>Alt+arrows, Alt+PgUp/PgDn</b></td><td>Outline: promote, demote, move, collapse, expand</td></tr>"
            "<tr><td><b>Ctrl+Q</b></td><td>Show or hide SmartIcons</td></tr>"
            "<tr><td><b>Ctrl+G / Ctrl+F / Ctrl+K</b></td><td>Go To / Find &amp; Replace / Glossary</td></tr></table>");
    });
    m->addSeparator();
    m->addAction("&About Amber Pro...", this, [this] {
        QMessageBox::about(this, "About Amber Pro",
            "<b>Amber Pro 2.3</b> — Word Pro interface<br>The menus, InfoBox and keys follow Lotus Word Pro 97 "
            "for OS/2. All artwork is original.");
    });
}

// ================================================================ context menus & SmartIcons

void MainWindow::updateContextMenus() {
    DocEdit* e = ed();
    bool inTable = e && e->textCursor().currentTable();
    bool inFrame = e && currentFloatingFrame(e);
    bool outline = e && e->viewMode() == DocEdit::Outline;
    if (m_ctxTable) m_ctxTable->menuAction()->setVisible(inTable);
    if (m_ctxFrame) m_ctxFrame->menuAction()->setVisible(inFrame);
    if (m_ctxText) m_ctxText->menuAction()->setVisible(e != nullptr);
    if (m_ctxOutline) m_ctxOutline->menuAction()->setVisible(outline);
    rebuildContextIcons();
}

void MainWindow::rebuildContextIcons() {
    if (!m_ctxIcons) {
        m_ctxIcons = new QToolBar("Context SmartIcons", this);
        m_ctxIcons->setObjectName("ContextSmartIcons");
        m_ctxIcons->setIconSize(QSize(18, 18));
        addToolBar(Qt::TopToolBarArea, m_ctxIcons);
    }
    if (m_profile != WordProProfile) {
        m_ctxIcons->hide();
        m_ctxIconsKey.clear();
        return;
    }
    DocEdit* e = ed();
    QString key = !e ? "none" : e->textCursor().currentTable() ? "table" : currentFloatingFrame(e) ? "frame"
                : e->viewMode() == DocEdit::Outline ? "outline" : "text";
    m_ctxIcons->setVisible(aShowIcons->isChecked() && key != "none");
    if (key == m_ctxIconsKey) return;
    m_ctxIconsKey = key;
    m_ctxIcons->clear();
    auto icon = [](QAction* a, const char* id) { a->setIcon(smartIcon(id)); return a; };
    if (key == "table") {
        m_ctxIcons->addAction(icon(aRowBelow, "rowins"));
        m_ctxIcons->addAction(icon(aColRight, "colins"));
        m_ctxIcons->addAction(icon(aDelRow, "rowdel"));
        m_ctxIcons->addAction(icon(aDelCol, "coldel"));
        m_ctxIcons->addAction(icon(aMergeCells, "connect"));
        m_ctxIcons->addSeparator();
        m_ctxIcons->addAction(icon(aRowSum, "sum"));
        m_ctxIcons->addAction(icon(aShadeCells, "table"));
    } else if (key == "frame") {
        m_ctxIcons->addAction(icon(aFrameModify, "frame"));
        m_ctxIcons->addAction(icon(aPicture, "picture"));
    } else if (key == "outline") {
        m_ctxIcons->addAction(icon(aPromote, "left"));
        m_ctxIcons->addAction(icon(aDemote, "right"));
        m_ctxIcons->addAction(icon(aMoveUp, "undo"));
    }
    if (key == "text" || key == "frame" || key == "table") {
        m_ctxIcons->addSeparator();
        m_ctxIcons->addActions({aBold, aItalic, aUnderline});
        m_ctxIcons->addSeparator();
        m_ctxIcons->addActions({aLeft, aCenter, aRight, aJustify});
        m_ctxIcons->addSeparator();
        m_ctxIcons->addActions({aBullet, aNumber, aFastFormat});
    }
}

// ================================================================ commands

void MainWindow::showInfoBox() {
    if (!m_infoBox) {
        m_infoBox = new InfoBox([this] { return ed(); }, this);
        connect(m_infoBox, &InfoBox::createStyleRequested, this, [this] { styleDialog(true); m_infoBox->refresh(); });
        connect(m_infoBox, &InfoBox::manageStylesRequested, this, [this] { styleManager(); m_infoBox->refresh(); });
        connect(m_infoBox, &InfoBox::pageChanged, this, [this] { updateStatus(); });
        m_infoBox->move(mapToGlobal(QPoint(width() - 380, 140)));
    }
    DocEdit* e = ed();
    int what = !e ? 0 : e->textCursor().currentTable() ? 3 : 0;
    m_infoBox->showFor(what);
}

void MainWindow::fastFormat() {
    DocEdit* e = ed();
    if (!e) return;
    if (m_ffArmed) {
        m_ffArmed = false;
        aFastFormat->setChecked(false);
        e->viewport()->unsetCursor();
        message("Fast Format is off");
        return;
    }
    QTextCharFormat f = e->textCursor().charFormat();
    for (int p : {int(Prop::RevType), int(Prop::RevAuthor), int(Prop::RevTime), int(Prop::RevOrigFg), int(Prop::MergeField)}) f.clearProperty(p);
    if (f.isAnchor()) f.setAnchor(false);
    m_ffFormat = f;
    m_ffArmed = true;
    aFastFormat->setChecked(true);
    e->viewport()->setCursor(Qt::PointingHandCursor);
    message("Fast Format: select text to give it this formatting. Press Ctrl+T or Esc to stop.");
}

bool MainWindow::eventFilter(QObject* o, QEvent* ev) {
    if (m_ffArmed) {
        DocEdit* e = ed();
        if (e && o == e->viewport() && ev->type() == QEvent::MouseButtonRelease) {
            QTextCursor c = e->textCursor();
            if (c.hasSelection()) {
                c.mergeCharFormat(m_ffFormat);
                message("Formatted. Select more text, or press Ctrl+T or Esc to stop.");
            }
        }
        if (e && o == e && ev->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(ev)->key() == Qt::Key_Escape) {
            fastFormat();
            return true;
        }
    }
    return QMainWindow::eventFilter(o, ev);
}

void MainWindow::selectStyle() {
    DocEdit* e = ed();
    if (!e) return;
    QMenu menu(this);
    for (const QString& n : e->styles.namesByKey()) {
        const ParaStyle* s = e->styles.find(n);
        QAction* a = menu.addAction(s->key.isEmpty() || m_profile == WordProProfile ? n : n + "\t" + classicKeyName(s->key));
        a->setCheckable(true);
        a->setChecked(n == e->currentStyleName());
        connect(a, &QAction::triggered, this, [this, e, n] { e->applyStyle(n); updateStatus(); });
    }
    QRect cr = e->cursorRect();
    menu.exec(e->viewport()->mapToGlobal(cr.bottomLeft()));
}

void MainWindow::redefineStyle() {
    DocEdit* e = ed();
    if (!e || !e->currentStyle()) return;
    ParaStyle before = *e->currentStyle(), after = before;
    QTextCharFormat cf = e->textCursor().charFormat();
    QTextBlockFormat bf = e->textCursor().blockFormat();
    QString fam = cf.fontFamilies().toStringList().value(0);
    if (!fam.isEmpty()) after.font = fam;
    if (cf.fontPointSize() > 0) after.size = cf.fontPointSize();
    after.bold = cf.fontWeight() >= QFont::DemiBold;
    after.italic = cf.fontItalic();
    if (!cf.hasProperty(Prop::RevType)) after.underline = cf.fontUnderline();
    after.align = bf.alignment() & Qt::AlignHorizontal_Mask;
    if (!after.isList()) { after.left = pxToIn(bf.leftMargin()); after.first = pxToIn(bf.textIndent()); }
    after.sb = pxToPt(bf.topMargin());
    after.sa = pxToPt(bf.bottomMargin());
    if (bf.lineHeightType() == QTextBlockFormat::ProportionalHeight && bf.lineHeight() > 0) after.lh = bf.lineHeight() / 100.0;
    const auto changed = e->styles.modify(before, after);
    for (const auto& pr : changed) e->restyleAll(pr.first, pr.second);
    updateStylesBox();
    message(QString("“%1” now looks like this paragraph").arg(after.name));
}

void MainWindow::wordUnderline() {
    DocEdit* e = ed();
    if (!e) return;
    QTextCursor c = e->textCursor();
    if (!c.hasSelection()) { message("Select the words to underline"); return; }
    int s = c.selectionStart(), z = c.selectionEnd();
    // toggle: if the first non-space character is underlined, remove underlining
    QTextCursor probe(e->document());
    QString text = c.selectedText();
    int firstWord = 0;
    while (firstWord < text.size() && text[firstWord].isSpace()) ++firstWord;
    probe.setPosition(s + firstWord + 1);
    bool on = !probe.charFormat().fontUnderline();
    QTextCursor w(e->document());
    w.beginEditBlock();
    for (int i = s; i < z; ) {
        QChar ch = e->document()->characterAt(i);
        bool space = ch.isSpace() || ch == QChar::ParagraphSeparator;
        int j = i;
        while (j < z && (e->document()->characterAt(j).isSpace() || e->document()->characterAt(j) == QChar::ParagraphSeparator) == space) ++j;
        QTextCursor r(e->document());
        r.setPosition(i);
        r.setPosition(j, QTextCursor::KeepAnchor);
        QTextCharFormat f;
        f.setFontUnderline(space ? false : on);
        r.mergeCharFormat(f);
        i = j;
    }
    w.endEditBlock();
}

void MainWindow::resizeText(bool larger) {
    DocEdit* e = ed();
    if (!e) return;
    static const QList<double> steps = {6, 7, 8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 48, 60, 72, 96};
    double cur = e->currentCharFormat().fontPointSize();
    if (cur <= 0) cur = 12;
    double next = cur;
    if (larger) { for (double s : steps) if (s > cur + 0.01) { next = s; break; } }
    else { for (int i = int(steps.size()) - 1; i >= 0; --i) if (steps[i] < cur - 0.01) { next = steps[i]; break; } }
    QTextCharFormat f;
    f.setFontPointSize(next);
    e->mergeCurrentCharFormat(f);
    message(QString("%1 pt").arg(next));
}

void MainWindow::indentStep(bool more) {
    DocEdit* e = ed();
    if (!e) return;
    double left, first;
    e->blockIndents(left, first);
    left = std::max(0.0, left + (more ? 1 : -1) * inToPx(0.5));
    e->setBlockIndents(left, first);
}

void MainWindow::wordCount() {
    DocEdit* e = ed();
    if (!e) return;
    auto count = [](const QString& t, int& words, int& chars) {
        static const QRegularExpression ws("\\s+");
        QString s = t.trimmed();
        words = s.isEmpty() ? 0 : int(s.split(ws, Qt::SkipEmptyParts).size());
        chars = 0;
        for (QChar c : t) if (!c.isSpace() && c != QChar::ParagraphSeparator) ++chars;
    };
    int w, c;
    count(e->document()->toPlainText(), w, c);
    int paras = 0;
    for (QTextBlock b = e->document()->begin(); b.isValid(); b = b.next()) if (!b.text().trimmed().isEmpty()) ++paras;
    QLocale loc;
    QString msg = QString("<table cellpadding=3><tr><td>Words</td><td align=right><b>%1</b></td></tr>"
                          "<tr><td>Characters (no spaces)</td><td align=right>%2</td></tr>"
                          "<tr><td>Paragraphs</td><td align=right>%3</td></tr>"
                          "<tr><td>Pages</td><td align=right>%4</td></tr>")
                      .arg(loc.toString(w)).arg(loc.toString(c)).arg(paras).arg(e->pageCount());
    if (e->textCursor().hasSelection()) {
        int sw, sc;
        count(e->textCursor().selection().toPlainText(), sw, sc);
        msg += QString("<tr><td>Words selected</td><td align=right>%1</td></tr>").arg(loc.toString(sw));
    }
    QMessageBox::information(this, "Word Count", msg + "</table>");
}

void MainWindow::generateToc() {
    DocEdit* e = ed();
    if (!e) return;
    QTextDocument* d = e->document();
    struct H { QTextBlock b; int lvl; };
    auto headings = [&] {
        QList<H> hs;
        for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) {
            int lvl = b.blockFormat().headingLevel();
            if (lvl > 0 && !QTextCursor(b).currentTable() && !b.text().trimmed().isEmpty() &&
                b.blockFormat().stringProperty(Prop::StyleName).left(4) != "TOC ")
                hs.append({b, lvl});
        }
        return hs;
    };
    QList<H> hs = headings();
    if (hs.isEmpty()) { message("There are no headings yet. Paragraphs in Title, Subhead or Heading styles go in the table of contents."); return; }
    if (e->viewMode() != DocEdit::Layout) setViewMode(DocEdit::Layout);
    // styles for the entries
    for (int lvl = 1; lvl <= 3; ++lvl) {
        QString n = QString("TOC %1").arg(lvl);
        if (e->styles.find(n)) continue;
        ParaStyle s = e->styles.bodyText();
        s.name = n; s.key.clear(); s.next.clear(); s.lvl = 0; s.bullet = "none";
        s.parent = e->styles.bodyText().name;
        s.left = 0.25 * (lvl - 1); s.first = 0; s.sa = lvl == 1 ? 3 : 0; s.bold = lvl == 1;
        e->styles.set(s);
    }
    const double textW = e->page.widthPx() - inToPx(e->page.ml + e->page.mr);
    QTextBlockFormat tabs;
    tabs.setTabPositions({QTextOption::Tab(textW - 2, QTextOption::RightTab)});
    QTextCursor c = e->textCursor();
    c.beginEditBlock();
    c.movePosition(QTextCursor::StartOfBlock);
    int startBlock = c.blockNumber();
    c.insertBlock();
    c.movePosition(QTextCursor::PreviousBlock);
    e->applyStyleToBlock(c, *e->styles.find(e->styles.roleStyle("subhead")), nullptr);
    { QTextBlockFormat nb; nb.setHeadingLevel(0); nb.setProperty(Prop::StyleName, QString("TOC 1")); }
    c.insertText("Contents");
    QTextBlockFormat noHead;
    noHead.setHeadingLevel(0);
    c.mergeBlockFormat(noHead);
    QList<int> entryBlocks;
    for (const H& h : hs) {
        c.movePosition(QTextCursor::EndOfBlock);
        c.insertBlock();
        const ParaStyle* st = e->styles.find(QString("TOC %1").arg(std::min(h.lvl, 3)));
        e->applyStyleToBlock(c, *st, nullptr);
        c.mergeBlockFormat(tabs);
        c.insertText(h.b.text() + "\t0");
        entryBlocks << c.blockNumber();
    }
    c.endEditBlock();
    // fill in page numbers now that the contents have taken their space
    d->documentLayout()->documentSize();
    QList<H> after = headings();
    QTextCursor fix(d);
    fix.joinPreviousEditBlock();
    for (int i = 0; i < entryBlocks.size() && i < after.size(); ++i) {
        int page = int(d->documentLayout()->blockBoundingRect(after[i].b).top() / e->page.heightPx()) + 1;
        QTextBlock eb = d->findBlockByNumber(entryBlocks[i]);
        QTextCursor t(eb);
        t.movePosition(QTextCursor::EndOfBlock);
        t.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
        t.insertText(QString::number(page));
    }
    fix.endEditBlock();
    updateStylesBox();
    message(QString("Table of contents with %1 entries, inserted at line %2").arg(entryBlocks.size()).arg(startBlock + 1));
}

void MainWindow::outlineMove(int op) {
    DocEdit* e = ed();
    if (!e) return;
    if (op == 4 || op == 5) {
        if (e->viewMode() != DocEdit::Outline) setViewMode(DocEdit::Outline);
        e->setCollapsed(op == 5);
        aCollapse->setChecked(op == 5);
        return;
    }
    QTextCursor c = e->textCursor();
    if (op == 0 || op == 1) {
        // promote/demote between body text and the heading levels of this style sheet
        QMap<int, QString> byLevel;
        for (const ParaStyle& s : e->styles.styles) if (s.lvl > 0 && !byLevel.contains(s.lvl)) byLevel[s.lvl] = s.name;
        if (byLevel.isEmpty()) { message("This style sheet has no outline levels"); return; }
        const ParaStyle* cur = e->currentStyle();
        int lvl = cur ? cur->lvl : 0;
        QString target;
        if (op == 0) {
            if (lvl == 0) target = byLevel.last();
            else for (auto it = byLevel.begin(); it != byLevel.end(); ++it) if (it.key() < lvl) target = it.value();
        } else {
            if (lvl == 0) { message("Body text is already the lowest level"); return; }
            auto it = byLevel.upperBound(lvl);
            target = it != byLevel.end() ? it.value() : e->styles.roleStyle("body");
        }
        if (target.isEmpty()) { message("This is already the top level"); return; }
        e->applyStyle(target);
        updateStatus();
        return;
    }
    // move the paragraph up or down past its neighbor
    QTextBlock b = c.block();
    QTextBlock other = op == 2 ? b.previous() : b.next();
    if (!other.isValid() || QTextCursor(b).currentTable() || QTextCursor(other).currentTable()) return;
    int col = c.positionInBlock();
    QTextCursor w(e->document());
    w.beginEditBlock();
    QTextCursor sel(b);
    sel.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    QTextDocumentFragment frag = sel.selection();
    QTextBlockFormat bf = b.blockFormat();
    bf.clearProperty(QTextFormat::ObjectIndex);
    QTextCharFormat bcf = b.charFormat();
    // remove the block
    QTextCursor del(b);
    if (b.next().isValid()) { del.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor); }
    else { del.movePosition(QTextCursor::PreviousBlock); del.movePosition(QTextCursor::EndOfBlock); del.setPosition(b.position() + b.length() - 1, QTextCursor::KeepAnchor); }
    del.removeSelectedText();
    // reinsert before the previous block or after the next one
    QTextBlock anchor = op == 2 ? e->document()->findBlock(other.position()) : e->document()->findBlock(other.position());
    QTextCursor ins(anchor);
    if (op == 2) {
        ins.movePosition(QTextCursor::StartOfBlock);
        ins.insertBlock();
        ins.movePosition(QTextCursor::PreviousBlock);
    } else {
        ins.movePosition(QTextCursor::EndOfBlock);
        ins.insertBlock();
    }
    ins.setBlockFormat(bf);
    ins.setBlockCharFormat(bcf);
    ins.insertFragment(frag);
    ins.setBlockFormat(bf);
    w.endEditBlock();
    QTextCursor back(ins.block());
    back.setPosition(ins.block().position() + std::min(col, ins.block().length() - 1));
    e->setTextCursor(back);
    e->assignMissingStyles();
}

void MainWindow::setOverview(int mode) {
    DocWindow* w = activeDoc();
    if (!w) return;
    w->setOverview(DocWindow::Overview(mode));
    aFullPage->setChecked(mode == DocWindow::FullPage);
    aFacing->setChecked(mode == DocWindow::FacingPages);
    aPageSorter->setChecked(mode == DocWindow::PageSorter);
    updateStatus();
}

void MainWindow::cleanScreen(bool on) {
    static QToolButton* back = nullptr;
    if (on == m_cleanScreen) return;
    m_cleanScreen = on;
    if (on) {
        m_cleanState = saveState();
        menuBar()->hide();
        statusBar()->hide();
        m_icons->hide();
        if (m_ctxIcons) m_ctxIcons->hide();
        m_stylesDock->hide();
        for (QMdiSubWindow* sw : m_mdi->subWindowList()) if (auto* w = qobject_cast<DocWindow*>(sw->widget())) w->setRulerVisible(false);
        if (!back) {
            back = new QToolButton(this);
            back->setText("Return");
            back->setToolTip("Leave Clean Screen");
            connect(back, &QToolButton::clicked, this, [this] { aCleanScreen->setChecked(false); cleanScreen(false); });
        }
        back->adjustSize();
        back->move(width() - back->width() - 8, 6);
        back->show();
        back->raise();
    } else {
        menuBar()->show();
        statusBar()->show();
        restoreState(m_cleanState);
        m_icons->setVisible(aShowIcons->isChecked());
        m_stylesDock->setVisible(aShowStyles->isChecked());
        for (QMdiSubWindow* sw : m_mdi->subWindowList()) if (auto* w = qobject_cast<DocWindow*>(sw->widget())) w->setRulerVisible(m_showRuler);
        if (back) back->hide();
        rebuildContextIcons();
    }
}

void MainWindow::revertToSaved() {
    DocWindow* w = activeDoc();
    if (!w) return;
    if (w->filePath.isEmpty()) { message("This document hasn't been saved as an Amber Pro file yet"); return; }
    if (w->isModified() &&
        QMessageBox::question(this, "Revert to Saved", QString("Throw away your changes and go back to the saved copy of %1?").arg(w->displayName())) != QMessageBox::Yes)
        return;
    QString err;
    if (!w->load(w->filePath, &err)) QMessageBox::warning(this, "Revert to Saved", err);
    applyLookTo(w);
    updateStylesBox();
}

void MainWindow::pasteSpecial() {
    DocEdit* e = ed();
    if (!e) return;
    const QMimeData* md = QApplication::clipboard()->mimeData();
    if (!md || (!md->hasText() && !md->hasHtml())) { message("The clipboard is empty"); return; }
    QDialog d(this);
    d.setWindowTitle("Paste Special");
    auto* v = new QVBoxLayout(&d);
    auto* fmt = new QRadioButton("Formatted text");
    auto* plain = new QRadioButton("Unformatted text (takes this paragraph's style)");
    (md->hasHtml() ? fmt : plain)->setChecked(true);
    fmt->setEnabled(md->hasHtml());
    v->addWidget(fmt);
    v->addWidget(plain);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    v->addWidget(bb);
    if (d.exec() != QDialog::Accepted) return;
    if (fmt->isChecked()) e->paste();
    else e->textCursor().insertText(md->text());
}

void MainWindow::goTo() {
    DocEdit* e = ed();
    if (!e) return;
    QStringList choices = {"Page...", "Line...", "Next frame", "Next table", "Next revision", "Top of document", "End of document"};
    bool ok = false;
    QString pick = QInputDialog::getItem(this, "Go To", "Go to:", choices, 0, false, &ok);
    if (!ok) return;
    if (pick == "Page...") goToPage();
    else if (pick == "Line...") goToLine();
    else if (pick == "Next frame") { if (!e->nextFrame()) message("There are no frames"); }
    else if (pick == "Next revision") { if (!e->selectNextRevision()) message("There are no revisions"); }
    else if (pick == "Next table") {
        int here = e->textCursor().position();
        QTextTable* found = nullptr, *first = nullptr;
        for (QTextFrame* f : e->document()->rootFrame()->childFrames())
            if (auto* t = qobject_cast<QTextTable*>(f)) { if (!first) first = t; if (!found && t->firstPosition() > here) found = t; }
        if (!found) found = first;
        if (found) e->setTextCursor(found->cellAt(0, 0).firstCursorPosition()); else message("There are no tables");
    } else e->moveCursor(pick.startsWith("Top") ? QTextCursor::Start : QTextCursor::End);
    e->ensureCursorVisible();
}

void MainWindow::lineSpacing() {
    DocEdit* e = ed();
    if (!e) return;
    QTextBlockFormat bf = e->textCursor().blockFormat();
    QDialog d(this);
    d.setWindowTitle("Spacing");
    auto* f = new QFormLayout(&d);
    auto* ls = new QComboBox;
    ls->addItem("Single", 100.0); ls->addItem("1.15", 115.0); ls->addItem("1½", 150.0); ls->addItem("Double", 200.0);
    double cur = bf.lineHeightType() == QTextBlockFormat::ProportionalHeight ? bf.lineHeight() : 100.0;
    ls->setCurrentIndex(std::max(0, ls->findData(cur)));
    auto mk = [](double v) { auto* s = new QDoubleSpinBox; s->setRange(0, 72); s->setSuffix(" pt"); s->setValue(v); return s; };
    auto* above = mk(pxToPt(bf.topMargin()));
    auto* below = mk(pxToPt(bf.bottomMargin()));
    f->addRow("Line spacing:", ls);
    f->addRow("Space above paragraph:", above);
    f->addRow("Space below paragraph:", below);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    f->addRow(bb);
    if (d.exec() != QDialog::Accepted) return;
    QTextBlockFormat n;
    n.setLineHeight(ls->currentData().toDouble(), QTextBlockFormat::ProportionalHeight);
    n.setTopMargin(ptToPx(above->value()));
    n.setBottomMargin(ptToPx(below->value()));
    e->applyRulerStyle(n);
}

void MainWindow::selectUnit(int unit) {
    DocEdit* e = ed();
    if (!e) return;
    QTextCursor c = e->textCursor();
    if (unit == 0) c.select(QTextCursor::WordUnderCursor);
    else if (unit == 2) {
        c.movePosition(QTextCursor::StartOfBlock);
        c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    } else if (unit == 1) {
        QTextBlock b = c.block();
        QString t = b.text();
        int p = c.positionInBlock(), s = p, z = p;
        while (s > 0 && !QString(".!?").contains(t[s - 1])) --s;
        while (s < t.size() && t[s].isSpace()) ++s;
        while (z < t.size() && !QString(".!?").contains(t[z])) ++z;
        if (z < t.size()) ++z;
        c.setPosition(b.position() + s);
        c.setPosition(b.position() + z, QTextCursor::KeepAnchor);
    } else {
        QTextTable* t = c.currentTable();
        if (!t) { message("Put the cursor in a table first"); return; }
        QTextTableCell cell = t->cellAt(c);
        int r0 = unit == 4 ? 0 : cell.row(), c0 = unit == 3 ? 0 : cell.column();
        int r1 = unit == 4 || unit == 5 ? t->rows() - 1 : cell.row();
        int c1 = unit == 3 || unit == 5 ? t->columns() - 1 : cell.column();
        if (unit == 5) { r0 = 0; c0 = 0; }
        c.setPosition(t->cellAt(r0, c0).firstPosition());
        c.setPosition(t->cellAt(r1, c1).lastPosition(), QTextCursor::KeepAnchor);
    }
    e->setTextCursor(c);
}
