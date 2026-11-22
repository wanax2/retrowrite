// The classic (DeScribe-style) interface profile and the commands it brought along.
#include "MainWindow.h"
#include "Dialogs.h"
#include "DocEdit.h"
#include "DocWindow.h"
#include "FileFormats.h"
#include "Icons.h"
#include "InfoBox.h"
#include "Spelling.h"
#include "Printing.h"
#include "Ruler.h"
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDate>
#include <QDir>
#include <QSet>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QDoubleSpinBox>
#include <QStatusBar>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>

static QAction* act(QObject* parent, const QString& text, std::function<void()> fn) {
    auto* a = new QAction(text, parent);
    QObject::connect(a, &QAction::triggered, parent, [fn] { fn(); });
    return a;
}

// ================================================================ actions

void MainWindow::buildClassicActions() {
    aSearchFwd = act(this, "Search &forward", [this] { searchAgain(false); });
    aSearchBack = act(this, "Search &backward", [this] { searchAgain(true); });
    aGoLine = act(this, "Go to &line...", [this] { goToLine(); });
    aGoPage = act(this, "Go to p&age...", [this] { goToPage(); });
    aAppendCut = act(this, "App&end (Cut)", [this] { appendToClipboard(true); });
    aAppendCopy = act(this, "&Append (Copy)", [this] { appendToClipboard(false); });
    aClearClip = act(this, "Clea&r clipboard", [this] { QApplication::clipboard()->clear(); message("Clipboard cleared"); });
    aCopyRuler = act(this, "C&opy ruler style", [this] {
        if (!ed()) return;
        m_rulerClip = ed()->rulerStyle();
        m_hasRulerClip = true;
        message("Ruler style copied. Select paragraphs and choose Paste ruler style.");
    });
    aPasteRuler = act(this, "Paste ruler st&yle", [this] {
        if (!ed()) return;
        if (!m_hasRulerClip) { message("Copy a ruler style first"); return; }
        ed()->applyRulerStyle(m_rulerClip);
    });
    aInsertChar = act(this, "&Insert character...", [this] { insertCharacter(); });
    aReadability = act(this, "&Readability...", [this] { readability(); });
    aQuickFormat = act(this, "&Quick format...", [this] { quickFormat(); });
    aStyleStatus = act(this, "&Style status...", [this] { styleStatus(); });
    aStyleManager = act(this, "Style &manager...", [this] { styleManager(); });
    aIndents = act(this, "&Indents...", [this] { indentsDialog(); });
    aCapsNone = act(this, "N&one", [this] { setCaps(0); });
    aSmallCaps = act(this, "&Small capitals", [this] { setCaps(1); });
    aAllCaps = act(this, "&All capitals", [this] { setCaps(2); });
    aRowSum = act(this, "&Sum", [this] { tableMath(true, false); });
    aRowAvg = act(this, "&Average", [this] { tableMath(true, true); });
    aColSum = act(this, "&Sum", [this] { tableMath(false, false); });
    aColAvg = act(this, "&Average", [this] { tableMath(false, true); });
    aGlossDefine = act(this, "&Define...", [this] { glossaryDefine(); });
    aGlossLookup = act(this, "&Lookup", [this] { glossaryLookup(); });
    aRevPrev = act(this, "&Previous", [this] { previousRevision(); });
    aImport = act(this, "&Import...", [this] { importFile(); });
    aExport = act(this, "&Export...", [this] { exportFile(); });
    aPrintPage = act(this, "&Current page", [this] { printCurrentPage(); });
    aNextFrame = act(this, "&Next frame", [this] { if (ed() && !ed()->nextFrame()) message("This document has no frames"); });
    aShowMarks = act(this, "Show paragraph &marks", [this] { if (ed()) ed()->setShowMarks(aShowMarks->isChecked()); });
    aShowMarks->setCheckable(true);
    aNextDoc = act(this, "Open &next document", [this] { m_mdi->activateNextSubWindow(); });
    aDelete = act(this, "Delete selectio&n", [this] { if (ed()) ed()->textCursor().removeSelectedText(); });
    aModernKeys = act(this, "&Modern keyboard (Ctrl+S saves, Ctrl+Z undoes)", [this] {
        m_modernKeys = aModernKeys->isChecked();
        QSettings().setValue("classicModernKeys", m_modernKeys);
        applyShortcuts();
    });
    aModernKeys->setCheckable(true);

    auto* group = new QActionGroup(this);
    aProfileAmber = act(this, "&Amber Pro (Ami Pro 3 style)", [this] { applyProfile(AmberProfile); });
    aProfileClassic = act(this, "&Classic (DeScribe style)", [this] { applyProfile(ClassicProfile); });
    for (QAction* a : {aProfileAmber, aProfileClassic}) { a->setCheckable(true); group->addAction(a); }
    aRetroWrite = act(this, "&RetroWrite DOS looks...", [this] { openInRetroWrite(); });
    aRetroWrite->setStatusTip("Open this document in RetroWrite (WordPerfect, WordStar, Turbo C ...)");

    // window arrangement needs real actions so their keys work while the menu is closed
    auto* tile = act(this, "Arrange (&Tile)", [this] { m_mdi->tileSubWindows(); });
    tile->setObjectName("tile");
    addAction(tile);
    auto* cascade = act(this, "Arrange (&Cascade)", [this] { m_mdi->cascadeSubWindows(); });
    cascade->setObjectName("cascade");
    addAction(cascade);
}

QString MainWindow::classicKeyName(const QString& fkey) const {
    int i = StyleSheet::functionKeys().indexOf(fkey);
    if (i < 0) return fkey;
    if (m_profile != ClassicProfile) return fkey;
    return i < 9 ? QString("Alt+%1").arg(i + 1) : i == 9 ? QString("Alt+0") : QString("none");
}

// ================================================================ profile switch

static void relabel(QAction* a, const QString& text);

static QString stylesBoxKey(int profile) { return QString("stylesBox%1").arg(profile); }

static void relabel(QAction* a, const QString& text) {
    if (!a->property("amberText").isValid()) a->setProperty("amberText", a->text());
    a->setText(text);
}

void MainWindow::applyProfile(Profile p) {
    static QPalette base = QApplication::palette();
    // each look remembers whether its Styles box is showing; Word Pro starts without one, like the original
    if (m_profileApplied) QSettings().setValue(stylesBoxKey(m_profile), m_stylesDock->isVisible());
    const bool stylesWanted = QSettings().value(stylesBoxKey(p), p != WordProProfile).toBool();
    m_profileApplied = true;
    m_profile = p;
    QSettings().setValue("profile", int(p));
    aProfileAmber->setChecked(p == AmberProfile);
    aProfileClassic->setChecked(p == ClassicProfile);
    aProfileWordPro->setChecked(p == WordProProfile);
    const bool c = p == ClassicProfile;
    const bool wp = p == WordProProfile;
    if (m_cleanScreen) cleanScreen(false);
    if (m_infoBox && !wp) m_infoBox->hide();
    if (m_spellBar) m_spellBar->hide();
    if (m_spellDlg) m_spellDlg->hide();

    // all three originals ran on OS/2 Presentation Manager: gray dialogs, navy selection
    QPalette pal = base;
    const QColor gray = c ? QColor(192, 192, 192) : wp ? QColor(212, 208, 200) : QColor(204, 204, 204);
    pal.setColor(QPalette::Window, gray);
    pal.setColor(QPalette::Button, gray);
    pal.setColor(QPalette::Highlight, QColor(0, 0, 128));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::AlternateBase, gray.lighter(115));
    QApplication::setPalette(pal);
    m_mdi->setBackground(c ? QColor(0, 128, 128) : wp ? QColor(128, 128, 128) : QColor(112, 112, 112));

    // put every label back, then apply the chosen program's wording
    for (QAction* a : findChildren<QAction*>())
        if (a->property("amberText").isValid()) a->setText(a->property("amberText").toString());
    if (c) {
        const QList<QPair<QAction*, const char*>> L = {
            {aLeft, "Flush &left"}, {aRight, "Flush &right"}, {aCenter, "&Centered"}, {aJustify, "&Justified"},
            {aFind, "&Define search..."}, {aUndo, "&Undo..."}, {aLayout, "&WYSIWYG"}, {aDraft, "&Draft"},
            {aOutline, "&Outline"}, {aShowStyles, "St&yle palette"}, {aShowIcons, "&Button bar"},
            {aDocInfo, "In&formation..."}, {aPageLayout, "&Page definition..."}, {aFrameModify, "Frame &manager..."},
            {aFrameCreate, "&Create frame..."}, {aPicture, "Ne&w picture..."}, {aTable, "&Create..."},
            {aDelTable, "&Delete"}, {aMergeCells, "J&oin cells"}, {aSplitCells, "S&plit cell"},
            {aShadeCells, "Cell s&hading..."}, {aSort, "&Sort..."}, {aUserSetup, "&Global preferences..."},
            {aExit, "E&xit"}, {aStrike, "&Strikeout"}, {aNormal, "&Normal"}, {aStyleCreate, "&Create style..."},
            {aPrint, "&Document"}, {aPreview, "Print pre&view..."}, {aTrack, "&Mark revisions"},
            {aRevNext, "&Next"}, {aRevAccept, "&Accept"}, {aRevReject, "&Reject"}, {aMergeRun, "&Merge..."},
            {aMergeField, "&Insert fields..."}, {aBullet, "Bulleted list"}, {aNumber, "Numbered list"},
            {aSpell, "Spe&ll document"}, {aUserDict, "&User dictionary..."}, {aSpellAsYouType, "Spell as you &type"},
            {aDrawing, "Ne&w drawing..."}, {aFieldInsert, "&Insert power field..."}, {aFieldUpdateAll, "Update &all fields"},
            {aShowFields, "&Shade fields"}};
        for (auto& [a, t] : L) relabel(a, t);
    } else if (wp) {
        // wording from Word Pro 1.7's own menus
        const QList<QPair<QAction*, const char*>> L = {
            {aNew, "&New Document..."}, {aPicture, "Impo&rt Picture..."}, {aExit, "E&xit Word Pro"},
            {aDocInfo, "&Document..."}, {aPageLayout, "&Page..."}, {aUserSetup, "Word Pro &Preferences..."},
            {aFind, "&Find && Replace Text..."}, {aLayout, "&Layout"}, {aDraft, "&Draft"}, {aOutline, "&Outline"},
            {aFullPage, "Zoom to &Full Page"}, {aShowIcons, "&SmartIcons"}, {aShowRuler, "&Ruler"},
            {aCleanScreen, "&Clean Screen"}, {aFrameCreate, "F&rame..."}, {aTable, "&Table..."},
            {aToc, "&Table of Contents..."}, {aTrack, "Mar&kup Edits"}, {aRevNext, "Re&view Marked Edits"},
            {aStyleCreate, "&Create Style..."}, {aStyleModify, "&Redefine Style..."}, {aRedefineStyle, "Redefine Style from &Text"},
            {aSelectStyle, "&Apply Style..."}, {aShowStyles, "Styles &Box"}, {aNormal, "&Normal"},
            {aCollapse, "&Collapse"}, {aCloseAll, "Close &All Windows"}, {aTileTB, "&Tile Top-Bottom"},
            {aSpell, "Check &Spelling..."}, {aThesaurus, "C&heck Thesaurus..."}, {aSpellAsYouType, "&Misspelled Words"},
            {aShowFields, "&Power Fields"}, {aFieldInsert, "&Power Field..."}, {aFieldUpdateAll, "&Update All Power Fields"},
            {aUserDict, "User &Dictionary..."}, {aDrawing, "Dra&wing..."}};
        for (auto& [a, t] : L) relabel(a, t);
    } else {
        // wording from Ami Pro 3.0's own menus
        const QList<QPair<QAction*, const char*>> L = {
            {aFind, "Find && &Replace..."}, {aLayout, "&Layout Mode"}, {aDraft, "&Draft Mode"},
            {aOutline, "&Outline Mode"}, {aShowIcons, "Show Smart&Icons"}, {aShowRuler, "Show &Ruler"},
            {aShowStyles, "Show St&yles Box"}, {aStyleCreate, "&Create Style..."}, {aStyleModify, "&Modify Style..."},
            {aPageLayout, "&Modify Page Layout..."}, {aStyleSave, "Save as a Style &Sheet..."},
            {aStyleUse, "&Use Another Style Sheet..."}, {aUserSetup, "&User Setup..."}, {aDocInfo, "Doc &Info..."},
            {aPicture, "&Import Picture..."}, {aCenter, "&Center"}, {aLeft, "&Left"}, {aRight, "&Right"},
            {aNormal, "&Normal"}, {aTrack, "Revision &Marking..."}, {aUserDict, "Edit User &Dictionary..."}};
        for (auto& [a, t] : L) relabel(a, t);
    }

    m_stylesDock->setWindowTitle(c ? "Style palette" : "Styles");
    if (auto* b = findChild<QPushButton*>("stylesModify")) b->setText(c ? "Manager..." : wp ? "Redefine..." : "Modify...");
    if (auto* b = findChild<QPushButton*>("stylesNew")) b->setText(c ? "Status..." : wp ? "Create..." : "New...");
    m_styleList->setColumnCount(c || wp ? 1 : 2);
    m_styleList->setRootIsDecorated(c);
    m_styleList->setIndentation(c ? 14 : 0);
    for (QWidget* w : m_amberStatusWidgets) w->setVisible(!c);
    m_sbClassicText->setVisible(c);
    m_sbClassicPage->setVisible(c);
    m_sbPrevPage->setVisible(c);
    m_sbNextPage->setVisible(c);

    aShowStyles->setChecked(stylesWanted);
    m_stylesDock->setVisible(stylesWanted);
    buildMenus();
    buildToolbar();
    rebuildContextIcons();
    applyShortcuts();
    for (QMdiSubWindow* sw : m_mdi->subWindowList())
        if (auto* w = qobject_cast<DocWindow*>(sw->widget())) applyLookTo(w);
    updateStylesBox();
    updateStatus();
}

void MainWindow::applyLookTo(DocWindow* w) {
    const bool c = m_profile == ClassicProfile;
    const bool wp = m_profile == WordProProfile;
    w->edit()->setLook(c ? QColor(192, 192, 192) : wp ? QColor(170, 170, 176) : QColor(150, 150, 150), c);
    w->ruler()->setClassicLook(c);
}

void MainWindow::applyShortcuts() {
    using K = QKeySequence;
    // start from a clean slate: every action keeps no key until a map gives it one
    for (QAction* a : findChildren<QAction*>()) {
        if (a->parent() != this) continue;
        if (m_styleKeyActions.contains(a)) continue;
        a->setShortcuts({});
    }
    QAction* tile = findChild<QAction*>("tile");
    QAction* cascade = findChild<QAction*>("cascade");

    // style keys: F-keys in Ami Pro, Alt+digit in DeScribe, named-style picker (Ctrl+Y) only in Word Pro
    const QStringList fk = StyleSheet::functionKeys();
    for (QAction* a : m_styleKeyActions) {
        int i = fk.indexOf(a->property("styleKey").toString());
        if (m_profile == AmberProfile) a->setShortcut(K(fk[i]));
        else if (m_profile == ClassicProfile && i < 9) a->setShortcut(K(Qt::ALT | Qt::Key(Qt::Key_1 + i)));
        else if (m_profile == ClassicProfile && i == 9) a->setShortcut(K(Qt::ALT | Qt::Key_0));
        else a->setShortcut({});
    }

    // keys shared by Ami Pro and Word Pro (both from their accelerator tables), plus a few modern extras
    const QList<QPair<QAction*, QList<K>>> lotus = {
        {aOpen, {K(Qt::CTRL | Qt::Key_O)}},
        {aSave, {K(Qt::CTRL | Qt::Key_S)}},
        {aPrint, {K(Qt::CTRL | Qt::Key_P)}},
        {aExit, {K(Qt::ALT | Qt::Key_F4)}},
        {aUndo, {K(Qt::CTRL | Qt::Key_Z), K(Qt::ALT | Qt::Key_Backspace)}},
        {aRedo, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_Z), K(Qt::SHIFT | Qt::ALT | Qt::Key_Backspace)}},
        {aCut, {K(Qt::CTRL | Qt::Key_X), K(Qt::SHIFT | Qt::Key_Delete)}},
        {aCopy, {K(Qt::CTRL | Qt::Key_C), K(Qt::CTRL | Qt::Key_Insert)}},
        {aPaste, {K(Qt::CTRL | Qt::Key_V), K(Qt::SHIFT | Qt::Key_Insert)}},
        {aFind, {K(Qt::CTRL | Qt::Key_F)}},
        {aGoTo, {K(Qt::CTRL | Qt::Key_G)}},
        {aGlossLookup, {K(Qt::CTRL | Qt::Key_K)}},
        {aShowIcons, {K(Qt::CTRL | Qt::Key_Q)}},
        {aNormal, {K(Qt::CTRL | Qt::Key_N)}},
        {aBold, {K(Qt::CTRL | Qt::Key_B)}},
        {aItalic, {K(Qt::CTRL | Qt::Key_I)}},
        {aUnderline, {K(Qt::CTRL | Qt::Key_U)}},
        {aWordUnderline, {K(Qt::CTRL | Qt::Key_W)}},
        {aFastFormat, {K(Qt::CTRL | Qt::Key_T)}},
        {aLeft, {K(Qt::CTRL | Qt::Key_L)}},
        {aCenter, {K(Qt::CTRL | Qt::Key_E)}},
        {aRight, {K(Qt::CTRL | Qt::Key_R)}},
        {aJustify, {K(Qt::CTRL | Qt::Key_J)}},
        {aPromote, {K(Qt::ALT | Qt::Key_Left)}},
        {aDemote, {K(Qt::ALT | Qt::Key_Right)}},
        {aMoveUp, {K(Qt::ALT | Qt::Key_Up)}},
        {aMoveDown, {K(Qt::ALT | Qt::Key_Down)}},
        {aPageBreak, {K(Qt::CTRL | Qt::Key_Return)}},
        {aTypeover, {K(Qt::Key_Insert)}},
        {aTrack, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_E)}},
        {aRevNext, {K(Qt::ALT | Qt::Key_N)}},
    };

    if (m_profile == AmberProfile) {
        for (auto& [a, keys] : lotus) a->setShortcuts(keys);
        // Ami Pro 3.0 only
        aFullPage->setShortcut(K(Qt::CTRL | Qt::Key_D));
        aDraft->setShortcut(K(Qt::CTRL | Qt::Key_M));
        aStyleModify->setShortcut(K(Qt::CTRL | Qt::Key_A));
        aSelectStyle->setShortcut(K(Qt::CTRL | Qt::Key_Y));
        aExpand->setShortcut(K(Qt::ALT | Qt::Key_PageDown));
        aContract->setShortcut(K(Qt::ALT | Qt::Key_PageUp));
        aSuper->setShortcut(K(Qt::CTRL | Qt::SHIFT | Qt::Key_Equal));
        aSub->setShortcut(K(Qt::CTRL | Qt::Key_Equal));
        return;
    }
    if (m_profile == WordProProfile) {
        for (auto& [a, keys] : lotus) a->setShortcuts(keys);
        // Word Pro 1.7 only
        aSelectStyle->setShortcut(K(Qt::CTRL | Qt::Key_Y));
        aInfoBox->setShortcut(K(Qt::ALT | Qt::Key_Return));
        aEnlarge->setShortcut(K(Qt::Key_F4));
        aReduce->setShortcut(K(Qt::SHIFT | Qt::Key_F4));
        aIndentMore->setShortcut(K(Qt::Key_F7));
        aIndentLess->setShortcut(K(Qt::SHIFT | Qt::Key_F7));
        aContract->setShortcut(K(Qt::ALT | Qt::Key_PageUp));
        aExpand->setShortcut(K(Qt::ALT | Qt::Key_PageDown));
        aCollapse->setShortcut(K(Qt::SHIFT | Qt::ALT | Qt::Key_PageUp));
        aSpell->setShortcut(K(Qt::CTRL | Qt::Key_F2));
        aRowBelow->setShortcut(K(Qt::CTRL | Qt::Key_Plus));
        aDelRow->setShortcut(K(Qt::CTRL | Qt::Key_Minus));
        return;
    }

    // DeScribe: the original key map
    const QList<QPair<QAction*, QList<K>>> map = {
        {aNew, {K(Qt::CTRL | Qt::Key_N)}},
        {aOpen, {K(Qt::CTRL | Qt::Key_O)}},
        {aImport, {K(Qt::CTRL | Qt::Key_I)}},
        {aExport, {K(Qt::CTRL | Qt::Key_E)}},
        {aPrint, {K(Qt::CTRL | Qt::Key_P)}},
        {aPrintPage, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_P)}},
        {aExit, {K(Qt::Key_F3)}},
        {aUndo, {K(Qt::ALT | Qt::Key_Backspace)}},
        {aCut, {K(Qt::CTRL | Qt::Key_X), K(Qt::SHIFT | Qt::Key_Delete)}},
        {aCopy, {K(Qt::CTRL | Qt::Key_C), K(Qt::CTRL | Qt::Key_Insert)}},
        {aPaste, {K(Qt::CTRL | Qt::Key_V), K(Qt::SHIFT | Qt::Key_Insert)}},
        {aSelectAll, {K(Qt::CTRL | Qt::Key_A)}},
        {aPageBreak, {K(Qt::ALT | Qt::SHIFT | Qt::Key_S), K(Qt::CTRL | Qt::Key_Return)}},
        {aGoLine, {K(Qt::CTRL | Qt::Key_L)}},
        {aGoPage, {K(Qt::CTRL | Qt::Key_G)}},
        {aFind, {K(Qt::CTRL | Qt::Key_S), K(Qt::CTRL | Qt::SHIFT | Qt::Key_S)}},
        {aSearchFwd, {K(Qt::CTRL | Qt::Key_F)}},
        {aSearchBack, {K(Qt::CTRL | Qt::Key_B)}},
        {aLeft, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_L)}},
        {aRight, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_R)}},
        {aCenter, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_C)}},
        {aJustify, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_J)}},
        {aBold, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_B)}},
        {aItalic, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_I)}},
        {aUnderline, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_U)}},
        {aNextFrame, {K(Qt::CTRL | Qt::Key_J)}},
        {aNextDoc, {K(Qt::CTRL | Qt::Key_Z)}},
        {tile, {K(Qt::CTRL | Qt::Key_T)}},
        {aGlossLookup, {K(Qt::ALT | Qt::Key_L)}},
        {aSpell, {K(Qt::CTRL | Qt::Key_Q)}},
        {aSpellWord, {K(Qt::CTRL | Qt::Key_W)}},
    };
    // keys DeScribe left alone keep their usual meaning
    const QList<QPair<QAction*, QList<K>>> basics = {
        {aRedo, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)}}, {aTypeover, {K(Qt::Key_Insert)}},
        {aTrack, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_E)}}, {aRevNext, {K(Qt::ALT | Qt::Key_N)}},
        {aSuper, {K(Qt::CTRL | Qt::SHIFT | Qt::Key_Equal)}}, {aSub, {K(Qt::CTRL | Qt::Key_Equal)}},
        {aNormal, {K(Qt::CTRL | Qt::Key_Space)}}};
    for (auto& [a, keys] : basics) a->setShortcuts(keys);
    if (!m_modernKeys) {
        // in the original, Ctrl+B searched backward and Ctrl+I imported: bold/italic live on Ctrl+Shift
        for (auto& [a, keys] : map) a->setShortcuts(keys);
        return;
    }
    // modern: today's keys first, then the classic ones where they don't collide
    for (auto it = m_amberKeys.begin(); it != m_amberKeys.end(); ++it) it.key()->setShortcut(it.value());
    QSet<QString> used;
    for (QAction* a : findChildren<QAction*>())
        for (const K& k : a->shortcuts()) used.insert(k.toString());
    for (auto& [a, keys] : map) {
        QList<K> add = a->shortcuts();
        for (const K& k : keys) if (!used.contains(k.toString())) { add << k; used.insert(k.toString()); }
        a->setShortcuts(add);
    }
    Q_UNUSED(cascade);
}

// ================================================================ classic menus

void MainWindow::buildMenusClassic() {
    QMenu* m = menuBar()->addMenu("&File");
    QMenu* nw = m->addMenu("&New");
    for (const QString& l : QStringList{"Document", "Letter", "Memo", "Fax cover", "Outline", "Resume"})
        nw->addAction(l, this, [this, l] { newFromLayout(l); });
    nw->addSeparator();
    nw->addAction(aNew);
    m->addAction(aOpen);
    m_recentMenu = m->addMenu("&Recall");
    rebuildRecent();
    QMenu* co = m->addMenu("C&loseOpen");
    co->addAction(aNextDoc);
    co->addAction("Open &previous document", m_mdi, &QMdiArea::activatePreviousSubWindow);
    m->addSeparator();
    m->addActions({aSave, aSaveAs, aClose});
    m->addSeparator();
    m->addActions({aImport, aExport, aPdf});
    m->addSeparator();
    QMenu* pr = m->addMenu("&Print");
    pr->addActions({aPrint, aPrintPage, aPreview});
    m->addSeparator();
    m->addAction(aDocInfo);
    m->addAction("S&tatistics...", this, [this] { readability(); });
    m->addSeparator();
    m->addAction(aExit);

    m = menuBar()->addMenu("&Edit");
    m->addAction(aUndo);
    m->addAction(aRedo);
    m->addSeparator();
    m->addActions({aCut, aAppendCut, aCopy, aAppendCopy, aPaste, aDelete, aClearClip});
    m->addSeparator();
    m->addActions({aCopyRuler, aPasteRuler});
    m->addSeparator();
    m->addAction(aSelectAll);
    m->addSeparator();
    m->addActions({aInsertChar, aDate, aPageBreak});

    m = menuBar()->addMenu("&View");
    m->addActions({aDraft, aOutline, aLayout, aCollapse});
    m->addSeparator();
    m->addActions({aShowStyles, aShowIcons, aShowRuler, aShowMarks, aShowClock});
    m->addSeparator();
    m->addActions({aGoLine, aGoPage});
    m->addSeparator();
    QMenu* ui = m->addMenu("&Interface");
    ui->addActions({aProfileAmber, aProfileClassic, aProfileWordPro});
    ui->addSeparator();
    ui->addAction(aRetroWrite);

    m = menuBar()->addMenu("Wor&ds");
    m->addAction(aFind);
    m->addActions({aSearchFwd, aSearchBack});
    m->addSeparator();
    m->addActions({aSpellAsYouType, aProperNames, aSpell});
    m->addSeparator();
    m->addActions({aSpellSel, aSpellWord});
    m->addSeparator();
    m->addActions({aThesaurus, aUserDict});
    m->addSeparator();
    m->addAction(aReadability);

    m = menuBar()->addMenu("&Style");
    m->addAction(aStyleManager);
    m->addSeparator();
    m->addActions({aStyleStatus, aStyleCreate});
    m->addSeparator();
    m->addAction(aQuickFormat);
    m->addSeparator();
    QMenu* al = m->addMenu("Ali&gnment");
    al->addActions({aLeft, aRight, aCenter, aJustify});
    QMenu* at = m->addMenu("&Attributes");
    at->addActions({aNormal, aBold, aItalic, aStrike});
    at->addSeparator();
    at->addAction(aUnderline);
    QMenu* ef = m->addMenu("&Effects");
    ef->addAction(aCapsNone);
    ef->addActions({aSuper, aSub});
    ef->addActions({aSmallCaps, aAllCaps});
    m->addAction("&Font/Size...", this, [this] { quickFormat(); });
    m->addAction(aColor);
    m->addAction(aIndents);
    m->addAction("&Outlining/Bullets...", this, [this] { styleDialog(false); });
    m->addSeparator();
    m->addActions({aStyleSave, aStyleUse});

    m = menuBar()->addMenu("&Page");
    QMenu* fr = m->addMenu("F&rames");
    fr->addActions({aFrameCreate, aFrameDelete});
    m->addAction(aFrameModify);
    m->addAction(aPageLayout);
    m->addSeparator();
    m->addActions({aPicture, aDrawing});
    m->addSeparator();
    m->addAction("Page n&umbers...", this, [this] { pageLayout(); });
    QMenu* fl = m->addMenu("F&ields");
    fl->addActions({aFieldInsert, aFieldUpdate, aFieldUpdateAll, aFieldNext, aFieldPrev});
    fl->addSeparator();
    fl->addAction(aShowFields);
    m->addAction("&Header/Footer...", this, [this] { pageLayout(); });
    m->addSeparator();
    m->addAction(aNextFrame);

    m = menuBar()->addMenu("&Utilities");
    m->addAction(aSort);
    QMenu* tb = m->addMenu("&Tables");
    tb->addAction(aTable);
    tb->addSeparator();
    tb->addAction(aDelTable);
    tb->addSeparator();
    QMenu* rm = tb->addMenu("&Row math");
    rm->addActions({aRowSum, aRowAvg});
    QMenu* cm = tb->addMenu("Co&lumn math");
    cm->addActions({aColSum, aColAvg});
    tb->addSeparator();
    tb->addActions({aRowAbove, aRowBelow, aColLeft, aColRight, aDelRow, aDelCol});
    tb->addSeparator();
    tb->addActions({aShadeCells, aMergeCells, aSplitCells});
    m->addSeparator();
    QMenu* gl = m->addMenu("&Glossaries");
    gl->addActions({aGlossDefine, aGlossLookup});
    QMenu* rv = m->addMenu("&Revision marking");
    rv->addAction(aTrack);
    rv->addSeparator();
    rv->addActions({aRevAccept, aRevReject, aRevNext, aRevPrev});
    rv->addSeparator();
    rv->addActions({aRevAcceptAll, aRevRejectAll});
    m->addSeparator();
    QMenu* mg = m->addMenu("&Merge");
    mg->addAction(aMergeRun);
    mg->addSeparator();
    mg->addActions({aMergeField, aMergeData, aMergeView});
    m->addSeparator();
    m->addAction(aTypeover);

    m = menuBar()->addMenu("&Options");
    m->addAction(aUserSetup);
    m->addAction("&Document preferences...", this, [this] { pageLayout(); });
    m->addSeparator();
    m->addAction(aModernKeys);

    m_windowMenu = menuBar()->addMenu("&Window");
    connect(m_windowMenu, &QMenu::aboutToShow, this, [this] {
        m_windowMenu->clear();
        m_windowMenu->addAction(findChild<QAction*>("cascade"));
        m_windowMenu->addAction(findChild<QAction*>("tile"));
        m_windowMenu->addAction("&New window", this, [this] { newDocument(); });
        m_windowMenu->addSeparator();
        int i = 1;
        for (QMdiSubWindow* sw : m_mdi->subWindowList()) {
            auto* w = qobject_cast<DocWindow*>(sw->widget());
            QAction* a = m_windowMenu->addAction(QString("&%1 %2").arg(i++).arg(w ? w->displayName() : sw->windowTitle()));
            a->setCheckable(true);
            a->setChecked(sw == m_mdi->activeSubWindow());
            connect(a, &QAction::triggered, this, [this, sw] { m_mdi->setActiveSubWindow(sw); });
        }
    });

    m = menuBar()->addMenu("&Help");
    m->addAction("&Shortcut keys...", this, [this] {
        QMessageBox::information(this, "Shortcut Keys",
            "<table cellpadding=3>"
            "<tr><td><b>Alt+1 – Alt+9</b></td><td>Apply the style that has that key</td></tr>"
            "<tr><td><b>Ctrl+S / Ctrl+Shift+S</b></td><td>Define / modify search</td></tr>"
            "<tr><td><b>Ctrl+F / Ctrl+B</b></td><td>Search forward / backward</td></tr>"
            "<tr><td><b>Ctrl+Shift+B / I / U</b></td><td>Bold, italic, underline</td></tr>"
            "<tr><td><b>Ctrl+Shift+L / R / C / J</b></td><td>Flush left, flush right, centered, justified</td></tr>"
            "<tr><td><b>Ctrl+L / Ctrl+G</b></td><td>Go to line / page</td></tr>"
            "<tr><td><b>Ctrl+I / Ctrl+E</b></td><td>Import / export</td></tr>"
            "<tr><td><b>Ctrl+P / Ctrl+Shift+P</b></td><td>Print document / current page</td></tr>"
            "<tr><td><b>Alt+Shift+S</b></td><td>Break page</td></tr>"
            "<tr><td><b>Alt+L</b></td><td>Glossary lookup</td></tr>"
            "<tr><td><b>Ctrl+J</b></td><td>Next frame</td></tr>"
            "<tr><td><b>Ctrl+Z / Ctrl+T</b></td><td>Next document / tile windows</td></tr>"
            "<tr><td><b>Alt+Backspace</b></td><td>Undo</td></tr>"
            "<tr><td><b>F3</b></td><td>Exit</td></tr></table>"
            "<p>Options › Modern keyboard keeps Ctrl+S, Ctrl+Z, Ctrl+B and the rest working the modern way.</p>");
    });
    m->addSeparator();
    m->addAction("&About Amber Pro...", this, [this] {
        QMessageBox::about(this, "About Amber Pro",
            "<b>Amber Pro 2.3</b> — classic interface<br>The menus, keys and style tree follow the great OS/2 word "
            "processors of the mid-1990s. All artwork is original.");
    });
}

// ================================================================ commands

void MainWindow::newFromLayout(const QString& layout) {
    DocWindow* w = newDocument();
    DocEdit* e = w->edit();
    QTextDocument* d = e->document();
    QTextCursor c(d);
    const StyleSheet& ss = e->styles;
    const QString body = ss.roleStyle("body"), single = ss.roleStyle("single"), h1 = ss.roleStyle("title"),
                  h2 = ss.roleStyle("subhead"), bullet = ss.roleStyle("bullet"), number = ss.roleStyle("number");
    bool first = true;
    auto para = [&](const QString& style, const QString& text, bool bold = false, Qt::Alignment al = Qt::AlignLeft) {
        if (!first) c.insertBlock();
        first = false;
        e->applyStyleToBlock(c, *ss.find(style), nullptr);
        if (al != Qt::AlignLeft) { QTextBlockFormat bf; bf.setAlignment(al); c.mergeBlockFormat(bf); }
        QTextCharFormat f = ss.find(style)->charFormat();
        if (bold) f.setFontWeight(QFont::Bold);
        c.insertText(text, f);
    };
    const QString today = QLocale().toString(QDate::currentDate(), QLocale::LongFormat);
    c.beginEditBlock();
    if (layout == "Letter") {
        para(single, "[Your name]", true);
        para(single, "[Street address]");
        para(single, "[City, State ZIP]");
        para(single, "");
        para(single, today);
        para(single, "");
        para(single, "[Recipient name]");
        para(single, "[Street address]");
        para(single, "[City, State ZIP]");
        para(single, "");
        para(body, "Dear [Name]:");
        para(body, "[Type the letter here.]");
        para(body, "Sincerely,");
        para(single, "");
        para(single, "");
        para(single, "[Your name]");
    } else if (layout == "Memo") {
        para(h1, "MEMORANDUM");
        para(single, "To:\t[Name]");
        para(single, "From:\t[Name]");
        para(single, "Date:\t" + today);
        para(single, "Subject:\t[Subject]");
        para(single, "");
        para(body, "[Type the memo here.]");
        QTextBlockFormat tabs;
        tabs.setTabPositions({QTextOption::Tab(inToPx(1.0), QTextOption::LeftTab)});
        for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) if (b.text().contains('\t')) QTextCursor(b).mergeBlockFormat(tabs);
    } else if (layout == "Fax cover") {
        para(h1, "FAX", false, Qt::AlignHCenter);
        para(body, "");
        QTextTableFormat tf;
        tf.setBorder(1);
        tf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
        tf.setCellPadding(5);
        tf.setCellSpacing(0);
        tf.setBorderCollapse(true);
        tf.setWidth(QTextLength(QTextLength::PercentageLength, 100));
        QTextTable* t = c.insertTable(4, 4, tf);
        const QStringList labels = {"To:", "From:", "Fax:", "Fax:", "Phone:", "Phone:", "Date:", "Pages:"};
        for (int r = 0; r < 4; ++r)
            for (int k = 0; k < 2; ++k) {
                QTextCursor cc = t->cellAt(r, k * 2).firstCursorPosition();
                e->applyStyleToBlock(cc, *ss.find(single), nullptr);
                QTextCharFormat bf = ss.find(single)->charFormat();
                bf.setFontWeight(QFont::Bold);
                cc.insertText(labels[r * 2 + k], bf);
                QTextCursor vc = t->cellAt(r, k * 2 + 1).firstCursorPosition();
                e->applyStyleToBlock(vc, *ss.find(single), nullptr);
                if (r == 3 && k == 0) vc.insertText(today);
            }
        c.setPosition(t->lastPosition() + 1);
        first = false;
        para(body, "");
        para(h2, "Message");
        para(body, "[Type the message here.]");
    } else if (layout == "Outline") {
        para(h1, "[Outline title]");
        para(h2, "First topic");
        para(number, "Point");
        para(number, "Point");
        para(h2, "Second topic");
        para(number, "Point");
        para(number, "Point");
    } else if (layout == "Resume") {
        para(h1, "[Your Name]", false, Qt::AlignHCenter);
        para(single, "[Street address] • [City, State ZIP] • [Phone] • [Email]", false, Qt::AlignHCenter);
        for (const QString& sec : QStringList{"Experience", "Education", "Skills"}) {
            para(h2, sec);
            para(body, "[Details]");
            para(bullet, "[Item]");
        }
    } else {
        para(body, "");
    }
    c.endEditBlock();
    w->meta.title = layout == "Document" ? w->meta.title : layout;
    d->clearUndoRedoStacks();
    d->setModified(false);
    e->moveCursor(QTextCursor::Start);
    emit w->titleChanged();
    message(QString("New document from the %1 layout").arg(layout));
}

void MainWindow::importFile() {
    DocEdit* e = ed();
    if (!e) return;
    QString path = QFileDialog::getOpenFileName(this, "Import", QSettings().value("lastDir").toString(), FileFormats::openFilter());
    if (path.isEmpty()) return;
    DocWindow tmp;
    QString err;
    if (!tmp.load(path, &err)) { QMessageBox::warning(this, "Import", "That file couldn't be imported.\n\n" + err); return; }
    QTextDocument* src = tmp.edit()->document();
    for (const ParaStyle& s : tmp.edit()->styles.styles)
        if (!e->styles.find(s.name)) { ParaStyle copy = s; copy.key.clear(); e->styles.set(copy); }
    for (const DocEdit::Piece& p : tmp.edit()->pieces(0, src->characterCount())) {
        if (!p.f.isImageFormat()) continue;
        QString n = p.f.toImageFormat().name();
        QVariant v = src->resource(QTextDocument::ImageResource, QUrl(n));
        if (v.isValid()) e->document()->addResource(QTextDocument::ImageResource, QUrl(n), v);
    }
    QTextCursor all(src);
    all.select(QTextCursor::Document);
    e->textCursor().insertFragment(all.selection());
    updateStylesBox();
    message("Imported " + QFileInfo(path).fileName());
}

void MainWindow::exportFile() {
    DocWindow* w = activeDoc();
    if (!w) return;
    QString filter;
    QString def = QDir(QSettings().value("lastDir").toString()).filePath(w->meta.title + ".docx");
    QString path = QFileDialog::getSaveFileName(this, "Export", def,
        "Microsoft Word (*.docx);;OpenDocument Text (*.odt);;PDF (*.pdf);;HTML (*.html);;Markdown (*.md);;Plain text (*.txt)", &filter);
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += "." + FileFormats::defaultSuffixForFilter(filter);
    QString err;
    if (FileFormats::save(path, w->edit(), w->meta, &err)) message("Exported " + QFileInfo(path).fileName());
    else QMessageBox::warning(this, "Export", "The file couldn't be written.\n\n" + err);
}

void MainWindow::searchAgain(bool backward) {
    DocEdit* e = ed();
    if (!e) return;
    QString text = m_find ? m_find->findText() : QString();
    if (text.isEmpty()) { aFind->trigger(); return; }
    QTextDocument::FindFlags fl = m_find->flags();
    if (backward) fl |= QTextDocument::FindBackward;
    QTextCursor c = e->document()->find(text, e->textCursor(), fl);
    if (c.isNull()) {
        QTextCursor wrap(e->document());
        if (backward) wrap.movePosition(QTextCursor::End);
        c = e->document()->find(text, wrap, fl);
    }
    if (c.isNull()) { message(QString("“%1” was not found").arg(text)); return; }
    e->setTextCursor(c);
    e->ensureCursorVisible();
}

void MainWindow::goToLine() {
    DocEdit* e = ed();
    if (!e) return;
    bool ok = false;
    int n = QInputDialog::getInt(this, "Go to Line", "Line number:", e->lineNumber(), 1, 1000000, 1, &ok);
    if (ok && !e->goToLine(n)) message(QString("The document has fewer than %1 lines").arg(n));
}

void MainWindow::goToPage() {
    DocEdit* e = ed();
    if (!e) return;
    if (e->viewMode() != DocEdit::Layout) setViewMode(DocEdit::Layout);
    bool ok = false;
    int n = QInputDialog::getInt(this, "Go to Page", QString("Page (1 to %1):").arg(e->pageCount()), e->currentPage(), 1, e->pageCount(), 1, &ok);
    if (ok) e->goToPage(n);
}

void MainWindow::appendToClipboard(bool cut) {
    DocEdit* e = ed();
    if (!e) return;
    QTextCursor c = e->textCursor();
    if (!c.hasSelection()) { message("Select the text to append first"); return; }
    QString add = c.selection().toPlainText();
    QClipboard* cb = QApplication::clipboard();
    QString now = cb->text();
    cb->setText(now.isEmpty() ? add : now + "\n" + add);
    if (cut) c.removeSelectedText();
    message(cut ? "Cut and appended to the clipboard" : "Appended to the clipboard");
}

void MainWindow::insertCharacter() {
    DocEdit* e = ed();
    if (!e) return;
    const QString chars = QString::fromUtf8(
        "©®™§¶†‡•–—…«»‘’“”"
        "°±×÷¼½¾¹²³‰∞≠≤≥≈√"
        "€£¥¢ƒµαβγδμπΣΩ←→↑↓"
        "àáâäçèéêëíïñóôöúüß"
        "☐☑✓✗★☆●○■□▲▼♠♣♥♦");
    QDialog d(this);
    d.setWindowTitle("Insert Character");
    auto* grid = new QGridLayout(&d);
    grid->setSpacing(2);
    const int cols = 18;
    for (int i = 0; i < chars.size(); ++i) {
        auto* b = new QToolButton;
        b->setText(chars.mid(i, 1));
        b->setFixedSize(30, 30);
        QFont f = b->font();
        f.setPointSize(12);
        b->setFont(f);
        b->setToolTip(QString("U+%1").arg(chars[i].unicode(), 4, 16, QChar('0')).toUpper());
        connect(b, &QToolButton::clicked, &d, [e, ch = chars.mid(i, 1)] { e->textCursor().insertText(ch); });
        grid->addWidget(b, i / cols, i % cols);
    }
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    grid->addWidget(bb, chars.size() / cols + 1, 0, 1, cols);
    d.exec();
}

static int syllables(const QString& wordIn) {
    QString w = wordIn.toLower();
    w.remove(QRegularExpression("[^a-z]"));
    if (w.isEmpty()) return 0;
    if (w.size() <= 3) return 1;
    w.remove(QRegularExpression("(?:[^laeiouy]es|ed|[^laeiouy]e)$"));
    w.remove(QRegularExpression("^y"));
    int n = int(w.count(QRegularExpression("[aeiouy]{1,2}")));
    return std::max(1, n);
}

void MainWindow::readability() {
    DocEdit* e = ed();
    if (!e) return;
    QString t = e->textCursor().hasSelection() ? e->textCursor().selection().toPlainText() : e->document()->toPlainText();
    static const QRegularExpression wordRe("[A-Za-zÀ-ɏ']+");
    int words = 0, syl = 0, complex = 0, chars = 0;
    for (auto it = wordRe.globalMatch(t); it.hasNext();) {
        QString w = it.next().captured();
        ++words;
        int s = syllables(w);
        syl += s;
        if (s >= 3) ++complex;
        chars += int(w.size());
    }
    int sentences = std::max(1, int(t.count(QRegularExpression("[.!?]+(\\s|$)"))));
    int paras = 0;
    for (QTextBlock b = e->document()->begin(); b.isValid(); b = b.next()) if (!b.text().trimmed().isEmpty()) ++paras;
    if (words == 0) { message("There is no text to measure"); return; }
    double wps = double(words) / sentences, spw = double(syl) / words;
    double ease = 206.835 - 1.015 * wps - 84.6 * spw;
    double grade = 0.39 * wps + 11.8 * spw - 15.59;
    double fog = 0.4 * (wps + 100.0 * complex / words);
    QString band = ease >= 80 ? "easy" : ease >= 60 ? "plain English" : ease >= 50 ? "fairly difficult" : ease >= 30 ? "difficult" : "very difficult";
    QLocale loc;
    QMessageBox::information(this, "Readability",
        QString("<table cellpadding=3>"
                "<tr><td>Words</td><td align=right>%1</td></tr>"
                "<tr><td>Sentences</td><td align=right>%2</td></tr>"
                "<tr><td>Paragraphs</td><td align=right>%3</td></tr>"
                "<tr><td>Words per sentence</td><td align=right>%4</td></tr>"
                "<tr><td>Letters per word</td><td align=right>%5</td></tr>"
                "<tr><td>Flesch reading ease</td><td align=right><b>%6</b></td></tr>"
                "<tr><td>Flesch-Kincaid grade</td><td align=right><b>%7</b></td></tr>"
                "<tr><td>Gunning fog index</td><td align=right>%8</td></tr></table>"
                "<p>Reading ease %6 is %9.</p>")
            .arg(loc.toString(words)).arg(sentences).arg(paras)
            .arg(wps, 0, 'f', 1).arg(double(chars) / words, 0, 'f', 1)
            .arg(ease, 0, 'f', 0).arg(std::max(0.0, grade), 0, 'f', 1).arg(fog, 0, 'f', 1).arg(band));
}

void MainWindow::quickFormat() {
    DocEdit* e = ed();
    if (!e) return;
    QTextCharFormat cf = e->currentCharFormat();
    QFont cur = cf.font();
    if (cf.fontPointSize() <= 0) cur.setPointSizeF(e->document()->defaultFont().pointSizeF());
    bool ok = false;
    QFont f = QFontDialog::getFont(&ok, cur, this, "Quick Format");
    if (!ok) return;
    QTextCharFormat m;
    m.setFontFamilies(QStringList{f.family()});
    m.setFontPointSize(f.pointSizeF());
    m.setFontWeight(f.weight());
    m.setFontItalic(f.italic());
    m.setFontUnderline(f.underline());
    m.setFontStrikeOut(f.strikeOut());
    e->mergeCurrentCharFormat(m);
}

void MainWindow::styleStatus() {
    DocEdit* e = ed();
    if (!e) return;
    const ParaStyle* s = e->currentStyle();
    if (!s) return;
    QStringList attrs;
    if (s->bold) attrs << "bold";
    if (s->italic) attrs << "italic";
    if (s->underline) attrs << "underline";
    QString kids = e->styles.children(s->name).join(", ");
    QMessageBox::information(this, "Style Status",
        QString("<b>%1</b><br><br><table cellpadding=2>"
                "<tr><td>Font</td><td>%2 %3 pt %4</td></tr>"
                "<tr><td>Alignment</td><td>%5</td></tr>"
                "<tr><td>Indents</td><td>left %6 in, first line %7 in</td></tr>"
                "<tr><td>Spacing</td><td>%8 pt above, %9 pt below, line %10</td></tr>"
                "<tr><td>Key</td><td>%11</td></tr>"
                "<tr><td>Styles based on it</td><td>%12</td></tr></table>")
            .arg(e->styles.path(s->name).toHtmlEscaped(), s->font).arg(s->size).arg(attrs.join(", "))
            .arg(alignName(s->align)).arg(s->left).arg(s->first).arg(s->sb).arg(s->sa).arg(s->lh)
            .arg(s->key.isEmpty() ? QString("none") : classicKeyName(s->key))
            .arg(kids.isEmpty() ? QString("none") : kids.toHtmlEscaped()));
}

void MainWindow::styleManager() {
    DocEdit* e = ed();
    if (!e) return;
    QDialog d(this);
    d.setWindowTitle("Style Manager");
    d.resize(460, 380);
    auto* top = new QVBoxLayout(&d);
    auto* path = new QLabel;
    top->addWidget(path);
    auto* row = new QHBoxLayout;
    auto* tree = new QTreeWidget;
    tree->setHeaderHidden(true);
    row->addWidget(tree, 1);
    auto* col = new QVBoxLayout;
    auto* bCreate = new QPushButton("&Create...");
    auto* bChange = new QPushButton("C&hange...");
    auto* bDelete = new QPushButton("&Delete");
    col->addWidget(bCreate);
    col->addWidget(bChange);
    col->addWidget(bDelete);
    col->addStretch();
    row->addLayout(col);
    top->addLayout(row);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    top->addWidget(bb);

    QStringList keyLabels;
    for (const QString& k : StyleSheet::functionKeys()) keyLabels << classicKeyName(k);
    std::function<void(const QString&)> fill = [&](const QString& select) {
        tree->clear();
        std::function<void(QTreeWidgetItem*, const QString&)> add = [&](QTreeWidgetItem* parent, const QString& n) {
            auto* it = parent ? new QTreeWidgetItem(parent, {n}) : new QTreeWidgetItem(tree, {n});
            if (n == select) tree->setCurrentItem(it);
            for (const QString& c : e->styles.children(n)) add(it, c);
        };
        for (const QString& r : e->styles.roots()) add(nullptr, r);
        tree->expandAll();
    };
    auto current = [&] { return tree->currentItem() ? tree->currentItem()->text(0) : QString(); };
    connect(tree, &QTreeWidget::currentItemChanged, &d, [&] {
        QString n = current();
        path->setText("Path: " + e->styles.path(n));
        bDelete->setEnabled(!n.isEmpty() && n != "Document" && n != "Body Text" && e->styles.styles.size() > 1);
    });
    connect(bCreate, &QPushButton::clicked, &d, [&] {
        StyleDialog sd(e->styles, current().isEmpty() ? e->currentStyleName() : current(), true, &d, keyLabels);
        if (sd.exec() != QDialog::Accepted) return;
        ParaStyle s = sd.result();
        e->styles.set(s);
        fill(s.name);
        e->document()->setModified(true);
    });
    auto change = [&] {
        if (current().isEmpty()) return;
        StyleDialog sd(e->styles, current(), false, &d, keyLabels);
        if (sd.exec() != QDialog::Accepted) return;
        ParaStyle s = sd.result();
        ParaStyle before = *e->styles.find(sd.originalName());
        for (const auto& pr : e->styles.modify(before, s)) e->restyleAll(pr.first, pr.second);
        fill(s.name);
    };
    connect(bChange, &QPushButton::clicked, &d, change);
    connect(tree, &QTreeWidget::itemDoubleClicked, &d, change);
    connect(bDelete, &QPushButton::clicked, &d, [&] {
        QString n = current();
        const ParaStyle* s = e->styles.find(n);
        if (!s) return;
        QString heir = !s->parent.isEmpty() && e->styles.find(s->parent) ? s->parent : e->styles.roleStyle("body");
        if (QMessageBox::question(&d, "Delete Style",
                QString("Delete “%1”? Paragraphs that use it will use “%2”, and styles based on it will be based on “%2”.").arg(n, heir)) != QMessageBox::Yes)
            return;
        ParaStyle gone = *s;
        ParaStyle to = *e->styles.find(heir);
        QTextCursor w(e->document());
        w.beginEditBlock();
        for (QTextBlock b = e->document()->begin(); b.isValid(); b = b.next())
            if (b.blockFormat().stringProperty(Prop::StyleName) == n) e->applyStyleToBlock(QTextCursor(b), to, &gone);
        w.endEditBlock();
        e->styles.remove(n);
        fill(heir);
    });
    fill(e->currentStyleName());
    d.exec();
    updateStylesBox();
}

void MainWindow::indentsDialog() {
    DocEdit* e = ed();
    if (!e) return;
    double left, first;
    e->blockIndents(left, first);
    double right = e->textCursor().blockFormat().rightMargin();
    QDialog d(this);
    d.setWindowTitle("Indents");
    auto* f = new QFormLayout(&d);
    auto mk = [](double v) { auto* s = new QDoubleSpinBox; s->setRange(-3, 7); s->setSingleStep(0.05); s->setDecimals(2); s->setSuffix(" in"); s->setValue(v); return s; };
    auto* l = mk(pxToIn(left));
    auto* fi = mk(pxToIn(first));
    auto* r = mk(pxToIn(right));
    f->addRow("Left:", l);
    f->addRow("First line (relative):", fi);
    f->addRow("Right:", r);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    f->addRow(bb);
    if (d.exec() != QDialog::Accepted) return;
    e->setBlockIndents(inToPx(std::max(0.0, l->value())), inToPx(fi->value()));
    QTextBlockFormat rf;
    rf.setRightMargin(inToPx(std::max(0.0, r->value())));
    QTextCursor c = e->textCursor();
    c.mergeBlockFormat(rf);
}

void MainWindow::setCaps(int mode) {
    if (!ed()) return;
    QTextCharFormat f;
    f.setFontCapitalization(mode == 1 ? QFont::SmallCaps : mode == 2 ? QFont::AllUppercase : QFont::MixedCase);
    ed()->mergeCurrentCharFormat(f);
}

static bool parseNumber(QString s, double& v) {
    s = s.trimmed();
    bool neg = s.startsWith('(') && s.endsWith(')');
    s.remove(QRegularExpression("[\\s$€£,%()]"));
    if (s.isEmpty()) return false;
    bool ok = false;
    v = s.toDouble(&ok);
    if (neg) v = -v;
    return ok;
}

void MainWindow::tableMath(bool row, bool average) {
    DocEdit* e = ed();
    if (!e) return;
    QTextCursor c = e->textCursor();
    QTextTable* t = c.currentTable();
    if (!t) { message("Put the cursor in the cell that should hold the result"); return; }
    QTextTableCell target = t->cellAt(c);
    double sum = 0;
    int n = 0, decimals = 0;
    int count = row ? target.column() : target.row();
    for (int i = 0; i < count; ++i) {
        QTextTableCell cell = row ? t->cellAt(target.row(), i) : t->cellAt(i, target.column());
        QTextCursor cc = cell.firstCursorPosition();
        cc.setPosition(cell.lastCursorPosition().position(), QTextCursor::KeepAnchor);
        QString txt = cc.selectedText();
        double v;
        if (parseNumber(txt, v)) {
            sum += v;
            ++n;
            int dot = txt.indexOf('.');
            if (dot >= 0) decimals = std::max(decimals, int(txt.trimmed().size()) - dot - 1);
        }
    }
    if (!n) { message(row ? "No numbers to the left of this cell" : "No numbers above this cell"); return; }
    double result = average ? sum / n : sum;
    if (average) decimals = std::max(decimals, 2);
    QTextCursor rc = target.firstCursorPosition();
    rc.setPosition(target.lastCursorPosition().position(), QTextCursor::KeepAnchor);
    rc.insertText(QLocale().toString(result, 'f', decimals));
    QTextBlockFormat bf;
    bf.setAlignment(Qt::AlignRight);
    rc.mergeBlockFormat(bf);
    message(QString("%1 of %2 cells: %3").arg(average ? "Average" : "Sum").arg(n).arg(QLocale().toString(result, 'f', decimals)));
}

void MainWindow::glossaryDefine() {
    DocEdit* e = ed();
    if (!e) return;
    QSettings s;
    QVariantMap g = s.value("glossary").toMap();
    QDialog d(this);
    d.setWindowTitle("Define Glossary Entry");
    auto* f = new QFormLayout(&d);
    auto* name = new QLineEdit;
    name->setPlaceholderText("a short word, e.g. sig");
    auto* text = new QPlainTextEdit(e->textCursor().selection().toPlainText());
    text->setMinimumHeight(110);
    auto* list = new QListWidget;
    list->addItems(g.keys());
    list->setMaximumHeight(110);
    connect(list, &QListWidget::currentTextChanged, &d, [&](const QString& k) { name->setText(k); text->setPlainText(g.value(k).toString()); });
    f->addRow("Name:", name);
    f->addRow("Text:", text);
    f->addRow("Existing entries:", list);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    auto* del = bb->addButton("Delete entry", QDialogButtonBox::DestructiveRole);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(del, &QPushButton::clicked, &d, [&] {
        g.remove(name->text().trimmed());
        s.setValue("glossary", g);
        d.reject();
        message("Glossary entry deleted");
    });
    f->addRow(bb);
    if (d.exec() != QDialog::Accepted) return;
    QString k = name->text().trimmed();
    if (k.isEmpty() || text->toPlainText().isEmpty()) { message("A glossary entry needs a name and some text"); return; }
    g[k] = text->toPlainText();
    s.setValue("glossary", g);
    message(QString("Type “%1” and press %2 to insert it").arg(k, aGlossLookup->shortcut().isEmpty() ? QString("Glossary Lookup") : aGlossLookup->shortcut().toString(QKeySequence::NativeText)));
}

void MainWindow::glossaryLookup() {
    DocEdit* e = ed();
    if (!e) return;
    QVariantMap g = QSettings().value("glossary").toMap();
    if (g.isEmpty()) { message("The glossary is empty. Use Utilities › Glossaries › Define first."); return; }
    QTextCursor c = e->textCursor();
    QTextCursor w = c;
    w.movePosition(QTextCursor::StartOfWord, QTextCursor::KeepAnchor);
    QString word = w.selectedText().trimmed();
    QString key;
    for (auto it = g.begin(); it != g.end(); ++it) if (it.key().compare(word, Qt::CaseInsensitive) == 0) key = it.key();
    if (key.isEmpty()) {
        bool ok = false;
        key = QInputDialog::getItem(this, "Glossary Lookup", "Entry:", g.keys(), 0, false, &ok);
        if (!ok) return;
        w = c;
    }
    w.insertText(g.value(key).toString());
}

void MainWindow::previousRevision() {
    DocEdit* e = ed();
    if (!e) return;
    int before = e->textCursor().selectionStart();
    auto ps = e->pieces(0, before);
    for (int i = int(ps.size()) - 1; i >= 0; --i) {
        int t = ps[i].f.intProperty(Prop::RevType);
        if (t == RevNone) continue;
        int z = ps[i].b, a = ps[i].a;
        while (i > 0 && ps[i - 1].b == a && ps[i - 1].f.intProperty(Prop::RevType) == t) a = ps[--i].a;
        QTextCursor c(e->document());
        c.setPosition(a);
        c.setPosition(z, QTextCursor::KeepAnchor);
        e->setTextCursor(c);
        e->ensureCursorVisible();
        return;
    }
    message("No earlier revisions");
}

void MainWindow::printCurrentPage() {
    DocEdit* e = ed();
    if (!e) return;
    updateFieldsForOutput();
    Printing::print(e, this, e->currentPage());
}
