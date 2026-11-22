#include "MainWindow.h"
#include "Dialogs.h"
#include "DocEdit.h"
#include "DocWindow.h"
#include "Icons.h"
#include "MailMerge.h"
#include "Printing.h"
#include "Ruler.h"
#include <algorithm>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QCollator>
#include <QDir>
#include <QPushButton>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QProcess>
#include <QCoreApplication>
#include <QSpinBox>
#include <QStatusBar>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

static QAction* makeAction(QObject* parent, const QString& text, const QKeySequence& key, std::function<void()> fn,
                           const QString& icon = {}) {
    auto* a = new QAction(text, parent);
    if (!key.isEmpty()) a->setShortcut(key);
    if (!icon.isEmpty()) { a->setIcon(smartIcon(icon)); a->setProperty("iconId", icon); }
    QObject::connect(a, &QAction::triggered, parent, [fn] { fn(); });
    return a;
}

MainWindow::MainWindow() {
    setWindowIcon(appIcon());
    m_mdi = new QMdiArea;
    m_mdi->setViewMode(QMdiArea::SubWindowView);
    m_mdi->setBackground(QColor(96, 110, 122));
    m_mdi->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_mdi->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setCentralWidget(m_mdi);
    connect(m_mdi, &QMdiArea::subWindowActivated, this, [this] {
        updateStatus();
        updateStylesBox();
        updateWindowTitle();
        updateActions();
    });

    loadSettings();
    buildActions();
    buildClassicActions();
    buildLotusActions();
    buildToolActions();
    for (QAction* a : findChildren<QAction*>()) if (a->parent() == this) addAction(a);  // keys work with menus hidden
    for (QAction* a : findChildren<QAction*>()) if (!a->shortcut().isEmpty()) m_amberKeys.insert(a, a->shortcut());
    m_icons = addToolBar("SmartIcons");
    m_icons->setObjectName("SmartIcons");
    m_icons->setMovable(true);
    buildStylesBox();
    buildStatusBar();

    m_autosave = new QTimer(this);
    connect(m_autosave, &QTimer::timeout, this, &MainWindow::autoSave);
    if (m_autosaveMinutes > 0) m_autosave->start(m_autosaveMinutes * 60000);
    m_clockTimer = new QTimer(this);
    connect(m_clockTimer, &QTimer::timeout, this, [this] {
        m_sbClock->setText(QLocale().toString(QDateTime::currentDateTime(), "MM/dd/yy  h:mm AP"));
    });
    m_clockTimer->start(15000);
    m_sbClock->setText(QLocale().toString(QDateTime::currentDateTime(), "MM/dd/yy  h:mm AP"));

    QSettings s;
    restoreGeometry(s.value("geometry").toByteArray());
    restoreState(s.value("state").toByteArray());
    if (!s.contains("geometry")) resize(1180, 860);
    aShowStyles->setChecked(m_stylesDock->isVisible() || !s.contains("state"));
    m_stylesDock->setVisible(aShowStyles->isChecked());
    m_modernKeys = s.value("classicModernKeys", false).toBool();
    aModernKeys->setChecked(m_modernKeys);
    applyProfile(Profile(s.value("profile", 0).toInt()));
    updateActions();
}

// ================================================================ settings

void MainWindow::loadSettings() {
    QSettings s;
    QString user = qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER", "Author"));
    m_author = s.value("author", user).toString();
    m_autosaveMinutes = s.value("autosaveMinutes", 10).toInt();
    m_recent = s.value("recent").toStringList();
    m_showRuler = s.value("showRuler", true).toBool();
}

void MainWindow::saveSettings() {
    QSettings s;
    s.setValue("author", m_author);
    s.setValue("autosaveMinutes", m_autosaveMinutes);
    s.setValue("recent", m_recent);
    s.setValue("showRuler", m_showRuler);
    s.setValue("showIcons", aShowIcons->isChecked());
    s.setValue("showClock", aShowClock->isChecked());
    s.setValue("geometry", saveGeometry());
    s.setValue("state", saveState());
}

// ================================================================ actions & menus

void MainWindow::buildActions() {
    auto E = [this] { return ed(); };
    aNew = makeAction(this, "&New", QKeySequence::New, [this] { newDocument(); }, "new");
    aOpen = makeAction(this, "&Open...", QKeySequence::Open, [this] {
        QSettings s;
        QStringList files = QFileDialog::getOpenFileNames(this, "Open", s.value("lastDir").toString(), FileFormats::openFilter());
        for (auto& f : files) openPath(f);
    }, "open");
    aSave = makeAction(this, "&Save", QKeySequence::Save, [this] { if (auto* w = activeDoc()) saveDoc(w, false); }, "save");
    aSaveAs = makeAction(this, "Save &As...", QKeySequence::SaveAs, [this] { if (auto* w = activeDoc()) saveDoc(w, true); });
    aPdf = makeAction(this, "Export &PDF...", {}, [this] {
        DocWindow* w = activeDoc();
        if (!w) return;
        QSettings s;
        QString def = QDir(s.value("lastDir").toString()).filePath(w->meta.title + ".pdf");
        QString path = QFileDialog::getSaveFileName(this, "Export PDF", def, "PDF (*.pdf)");
        if (path.isEmpty()) return;
        QString err;
        updateFieldsForOutput();
        if (Printing::exportPdf(w->edit(), path, &err)) message("Exported " + QFileInfo(path).fileName());
        else QMessageBox::warning(this, "Export PDF", err);
    });
    aPrint = makeAction(this, "&Print...", QKeySequence::Print, [this] { if (ed()) { updateFieldsForOutput(); Printing::print(ed(), this); } }, "print");
    aPreview = makeAction(this, "Print Pre&view...", {}, [this] { if (ed()) { updateFieldsForOutput(); Printing::preview(ed(), this); } }, "preview");
    aDocInfo = makeAction(this, "&Doc Info...", {}, [this] { docInfo(); });
    aClose = makeAction(this, "&Close", {},  // Ctrl+F4 is handled by the document window itself
                         [this] { m_mdi->closeActiveSubWindow(); });
    aExit = makeAction(this, "E&xit", QKeySequence(Qt::ALT | Qt::Key_F4), [this] { close(); });

    aUndo = makeAction(this, "&Undo", QKeySequence::Undo, [E] { if (E()) E()->undo(); }, "undo");
    aRedo = makeAction(this, "&Redo", QKeySequence::Redo, [E] { if (E()) E()->redo(); });
    aCut = makeAction(this, "Cu&t", QKeySequence::Cut, [E] {
        if (!E()) return;
        if (E()->tracking()) { QKeyEvent ev(QEvent::KeyPress, Qt::Key_X, Qt::ControlModifier); QApplication::sendEvent(E(), &ev); }
        else E()->cut();
    }, "cut");
    aCopy = makeAction(this, "&Copy", QKeySequence::Copy, [E] { if (E()) E()->copy(); }, "copy");
    aPaste = makeAction(this, "&Paste", QKeySequence::Paste, [E] { if (E()) E()->paste(); }, "paste");
    aSelectAll = makeAction(this, "Select &All", QKeySequence::SelectAll, [E] { if (E()) E()->selectAll(); });
    aFind = makeAction(this, "&Find && Replace...", QKeySequence::Find, [this] {
        if (!ed()) return;
        if (!m_find) m_find = new FindDialog([this] { return ed(); }, this);
        m_find->setFindText(ed()->textCursor().selectedText());
        m_find->show();
        m_find->raise();
        m_find->activateWindow();
    }, "find");
    aDate = makeAction(this, "Insert &Date", {}, [this] { insertDate(); }, "date");
    aPageBreak = makeAction(this, "Insert Page &Break", QKeySequence(Qt::CTRL | Qt::Key_Return), [E] { if (E()) E()->insertPageBreak(); });

    m_modeGroup = new QActionGroup(this);
    aLayout = makeAction(this, "&Layout Mode", {}, [this] { setViewMode(DocEdit::Layout); });
    aDraft = makeAction(this, "&Draft Mode", {}, [this] { setViewMode(DocEdit::Draft); });
    aOutline = makeAction(this, "&Outline Mode", {}, [this] { setViewMode(DocEdit::Outline); });
    for (QAction* a : {aLayout, aDraft, aOutline}) { a->setCheckable(true); m_modeGroup->addAction(a); }
    aLayout->setChecked(true);
    aCollapse = makeAction(this, "&Headings Only (Outline)", {}, [this] {
        if (!ed()) return;
        ed()->setCollapsed(aCollapse->isChecked());
        if (ed()->viewMode() != DocEdit::Outline) setViewMode(DocEdit::Outline);
    });
    aCollapse->setCheckable(true);
    aShowIcons = makeAction(this, "Show &SmartIcons", {}, [this] { m_icons->setVisible(aShowIcons->isChecked()); });
    aShowRuler = makeAction(this, "Show &Ruler", {}, [this] {
        m_showRuler = aShowRuler->isChecked();
        for (auto* sw : m_mdi->subWindowList()) if (auto* w = qobject_cast<DocWindow*>(sw->widget())) w->setRulerVisible(m_showRuler);
    });
    aShowStyles = makeAction(this, "Show Styles &Box", {}, [this] { m_stylesDock->setVisible(aShowStyles->isChecked()); }, "styles");
    aShowClock = makeAction(this, "Show &Clock", {}, [this] { m_sbClock->setVisible(aShowClock->isChecked()); });
    QSettings s;
    for (QAction* a : {aShowIcons, aShowRuler, aShowStyles, aShowClock}) a->setCheckable(true);
    aShowIcons->setChecked(s.value("showIcons", true).toBool());
    aShowRuler->setChecked(m_showRuler);
    aShowClock->setChecked(s.value("showClock", true).toBool());

    auto charToggle = [this](std::function<void(QTextCharFormat&, bool)> set, std::function<bool(const QTextCharFormat&)> get) {
        return [this, set, get] {
            if (!ed()) return;
            QTextCharFormat f;
            set(f, !get(ed()->currentCharFormat()));
            ed()->mergeCurrentCharFormat(f);
            updateStatus();
        };
    };
    aBold = makeAction(this, "&Bold", QKeySequence::Bold, charToggle(
        [](QTextCharFormat& f, bool on) { f.setFontWeight(on ? QFont::Bold : QFont::Normal); },
        [](const QTextCharFormat& f) { return f.fontWeight() >= QFont::DemiBold; }), "bold");
    aItalic = makeAction(this, "&Italic", QKeySequence::Italic, charToggle(
        [](QTextCharFormat& f, bool on) { f.setFontItalic(on); }, [](const QTextCharFormat& f) { return f.fontItalic(); }), "italic");
    aUnderline = makeAction(this, "&Underline", QKeySequence::Underline, charToggle(
        [](QTextCharFormat& f, bool on) { f.setFontUnderline(on); }, [](const QTextCharFormat& f) { return f.fontUnderline(); }), "underline");
    aStrike = makeAction(this, "S&trikethrough", {}, charToggle(
        [](QTextCharFormat& f, bool on) { f.setFontStrikeOut(on); }, [](const QTextCharFormat& f) { return f.fontStrikeOut(); }));
    aSuper = makeAction(this, "Su&perscript", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Equal), charToggle(
        [](QTextCharFormat& f, bool on) { f.setVerticalAlignment(on ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignNormal); },
        [](const QTextCharFormat& f) { return f.verticalAlignment() == QTextCharFormat::AlignSuperScript; }));
    aSub = makeAction(this, "Su&bscript", QKeySequence(Qt::CTRL | Qt::Key_Equal), charToggle(
        [](QTextCharFormat& f, bool on) { f.setVerticalAlignment(on ? QTextCharFormat::AlignSubScript : QTextCharFormat::AlignNormal); },
        [](const QTextCharFormat& f) { return f.verticalAlignment() == QTextCharFormat::AlignSubScript; }));
    for (QAction* a : {aBold, aItalic, aUnderline, aStrike, aSuper, aSub}) a->setCheckable(true);
    aNormal = makeAction(this, "&Normal (style's own look)", QKeySequence(Qt::CTRL | Qt::Key_Space), [this] { clearFormatting(); });
    aColor = makeAction(this, "Text &Color...", {}, [this] { textColor(); });
    aLeft = makeAction(this, "Align &Left", QKeySequence(Qt::CTRL | Qt::Key_L), [E] { if (E()) E()->setAlignment(Qt::AlignLeft); }, "left");
    aCenter = makeAction(this, "C&enter", QKeySequence(Qt::CTRL | Qt::Key_E), [E] { if (E()) E()->setAlignment(Qt::AlignHCenter); }, "center");
    aRight = makeAction(this, "Align &Right", QKeySequence(Qt::CTRL | Qt::Key_R), [E] { if (E()) E()->setAlignment(Qt::AlignRight); }, "right");
    aJustify = makeAction(this, "&Justify", QKeySequence(Qt::CTRL | Qt::Key_J), [E] { if (E()) E()->setAlignment(Qt::AlignJustify); }, "justify");
    aUpper = makeAction(this, "&UPPERCASE", {}, [this] { changeCase(0); });
    aLower = makeAction(this, "lo&wercase", {}, [this] { changeCase(1); });
    aInitial = makeAction(this, "Initial &Caps", {}, [this] { changeCase(2); });

    aStyleCreate = makeAction(this, "&Create Style...", {}, [this] { styleDialog(true); });
    aStyleModify = makeAction(this, "&Modify Style...", {}, [this] { styleDialog(false); });
    aStyleSave = makeAction(this, "&Save as Style Sheet...", {}, [this] { saveStyleSheet(); });
    aStyleUse = makeAction(this, "&Use Another Style Sheet...", {}, [this] { useStyleSheet(); });
    aStyleReset = makeAction(this, "&Reset Default Styles", {}, [this] {
        if (!ed()) return;
        StyleSheet d = StyleSheet::defaults();
        for (const ParaStyle& s : d.styles) {
            const ParaStyle* old = ed()->styles.find(s.name);
            ParaStyle before = old ? *old : s;
            ed()->styles.set(s);
            ed()->restyleAll(before, s);
        }
        updateStylesBox();
        message("Default styles restored");
    });
    aBullet = makeAction(this, "Bulleted list", {}, [this] { if (ed()) ed()->applyStyle(ed()->styles.roleStyle("bullet")); updateStatus(); }, "bullet");
    aNumber = makeAction(this, "Numbered list", {}, [this] { if (ed()) ed()->applyStyle(ed()->styles.roleStyle("number")); updateStatus(); }, "number");

    // function keys apply styles
    for (const QString& k : StyleSheet::functionKeys()) {
        auto* a = new QAction(this);
        a->setShortcut(QKeySequence(k));
        a->setShortcutContext(Qt::WindowShortcut);
        connect(a, &QAction::triggered, this, [this, k] { applyStyleKey(k); });
        a->setProperty("styleKey", k);
        addAction(a);
        m_styleKeyActions << a;
    }

    aPageLayout = makeAction(this, "&Modify Page Layout...", {}, [this] { pageLayout(); });

    aFrameCreate = makeAction(this, "&Create Frame...", {}, [this] { createFrame(); }, "frame");
    aFrameModify = makeAction(this, "&Modify Frame Layout...", {}, [this] { modifyFrame(); });
    aFrameDelete = makeAction(this, "&Delete Frame", {}, [this] { deleteFrame(); });
    aPicture = makeAction(this, "Insert &Picture...", {}, [this] { insertPicture(); }, "picture");

    aTable = makeAction(this, "&Create Table...", {}, [this] { createTable(); }, "table");
    aRowAbove = makeAction(this, "Insert Row &Above", {}, [this] { tableOp(0); });
    aRowBelow = makeAction(this, "Insert Row &Below", {}, [this] { tableOp(1); });
    aColLeft = makeAction(this, "Insert Column &Left", {}, [this] { tableOp(2); });
    aColRight = makeAction(this, "Insert Column &Right", {}, [this] { tableOp(3); });
    aDelRow = makeAction(this, "Delete R&ow", {}, [this] { tableOp(4); });
    aDelCol = makeAction(this, "Delete Colu&mn", {}, [this] { tableOp(5); });
    aMergeCells = makeAction(this, "&Merge Cells", {}, [this] { tableOp(6); });
    aSplitCells = makeAction(this, "&Split Cell", {}, [this] { tableOp(7); });
    aShadeCells = makeAction(this, "S&hade Cells...", {}, [this] { tableOp(8); });
    aDelTable = makeAction(this, "&Delete Table", {}, [this] { tableOp(9); });

    aTrack = makeAction(this, "&Revision Marking", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E), [this] {
        if (!ed()) return;
        ed()->author = m_author;
        ed()->setTracking(aTrack->isChecked());
        message(aTrack->isChecked() ? "Revision marking is on. Insertions show in blue, deletions in red."
                                    : "Revision marking is off");
        updateStatus();
    }, "revision");
    aTrack->setCheckable(true);
    aRevNext = makeAction(this, "&Next Revision", QKeySequence(Qt::ALT | Qt::Key_N), [this] {
        if (ed() && !ed()->selectNextRevision()) message("No revisions in this document");
    });
    aRevAccept = makeAction(this, "&Accept Revision", {}, [this] { if (ed()) { ed()->resolveSelection(true); ed()->selectNextRevision(); updateStatus(); } });
    aRevReject = makeAction(this, "Re&ject Revision", {}, [this] { if (ed()) { ed()->resolveSelection(false); ed()->selectNextRevision(); updateStatus(); } });
    aRevAcceptAll = makeAction(this, "Accept A&ll Revisions", {}, [this] { if (ed()) { ed()->resolveAll(true); updateStatus(); message("All revisions accepted"); } });
    aRevRejectAll = makeAction(this, "Reject All Re&visions", {}, [this] { if (ed()) { ed()->resolveAll(false); updateStatus(); message("All revisions rejected"); } });

    aMergeData = makeAction(this, "Select &Data File...", {}, [this] { selectMergeData(); });
    aMergeField = makeAction(this, "Insert Merge &Field...", {}, [this] { insertMergeField(); }, "merge");
    aMergeView = makeAction(this, "&View Data...", {}, [this] {
        DocWindow* w = activeDoc();
        if (!w || w->meta.merge.isEmpty()) { message("Select a data file first (Tools › Merge › Select Data File)"); return; }
        viewMergeData(w->meta.merge, this);
    });
    aMergeRun = makeAction(this, "&Merge to New Document...", {}, [this] { runMerge(); });

    aSort = makeAction(this, "&Sort Paragraphs", {}, [this] { sortParagraphs(); });
    aTypeover = makeAction(this, "&Typeover", QKeySequence(Qt::Key_Insert), [this] {
        if (ed()) ed()->setOverwriteMode(aTypeover->isChecked());
        updateStatus();
    });
    aTypeover->setCheckable(true);
    aUserSetup = makeAction(this, "&User Setup...", {}, [this] { userSetup(); });
}

void MainWindow::buildMenus() {
    menuBar()->clear();
    m_ctxText = m_ctxFrame = m_ctxTable = m_ctxOutline = nullptr;
    if (m_profile == ClassicProfile) buildMenusClassic();
    else if (m_profile == WordProProfile) buildMenusWordPro();
    else buildMenusAmber();
    updateContextMenus();
}

void MainWindow::buildToolbar() {
    m_icons->clear();
    if (m_profile == ClassicProfile) {
        m_icons->setWindowTitle("Button bar");
        m_icons->setIconSize(QSize(24, 24));
        struct B { QAction* a; const char* icon; };
        const QList<B> bar = {
            {aShowStyles, "palette"}, {aFrameCreate, "textframe"}, {aPicture, "picframe"}, {aClose, "closewin"},
            {aNew, "new"}, {aOpen, "open"}, {aSave, "save"}, {aSaveAs, "saveas"}, {aPrint, "print"}, {aPrintPage, "printpage"},
            {aDraft, "draft"}, {aTable, "table"}, {aFind, "search"}, {aPreview, "preview"}, {aSearchFwd, "searchnext"},
            {aCut, "cut"}, {aCopy, "copy"}, {aPaste, "paste"}, {aShowMarks, "marks"},
            {aLeft, "left"}, {aRight, "right"}, {aCenter, "center"}, {aJustify, "justify"},
            {aBold, "bold"}, {aItalic, "italic"}, {aUnderline, "underline"}, {aQuickFormat, "font"}, {aPageLayout, "pagedef"},
            {aOutline, "outline"}, {aLayout, "layout"}, {aShowRuler, "ruler"}, {aBullet, "bullets"},
            {aTrack, "revision"}, {aMergeField, "merge"}, {aGlossLookup, "glossary"}};
        for (const B& b : bar) {
            b.a->setIcon(classicIcon(b.icon));
            m_icons->addAction(b.a);
        }
        m_icons->setVisible(aShowIcons->isChecked());
        return;
    }
    m_icons->setWindowTitle("SmartIcons");
    m_icons->setIconSize(QSize(18, 18));
    for (QAction* a : findChildren<QAction*>()) {
        QString id = a->property("iconId").toString();
        a->setIcon(id.isEmpty() ? QIcon() : smartIcon(id));
    }
    if (m_profile == WordProProfile) {
        // Word Pro's universal SmartIcons; the context set lives in its own bar (rebuildContextIcons).
        m_icons->setWindowTitle("Universal SmartIcons");
        m_icons->setIconSize(QSize(20, 20));
        m_icons->addActions({aNew, aOpen, aSave, aPrint, aFullPage});
        m_icons->addSeparator();
        m_icons->addActions({aUndo, aCut, aCopy, aPaste});
        m_icons->addSeparator();
        m_icons->addActions({aFind, aSpell, aThesaurus, aInfoBox, aFastFormat});
        m_icons->addSeparator();
        m_icons->addActions({aFrameCreate, aTable, aDrawing, aTrack});
        m_icons->setVisible(aShowIcons->isChecked());
        return;
    }
    m_icons->addActions({aNew, aOpen, aSave, aPrint, aPreview});
    m_icons->addSeparator();
    m_icons->addActions({aCut, aCopy, aPaste, aUndo});
    m_icons->addSeparator();
    m_icons->addActions({aBold, aItalic, aUnderline});
    m_icons->addSeparator();
    m_icons->addActions({aLeft, aCenter, aRight, aJustify});
    m_icons->addSeparator();
    m_icons->addActions({aBullet, aNumber, aFrameCreate, aPicture, aTable, aDate});
    m_icons->addSeparator();
    m_icons->addActions({aFind, aSpell, aThesaurus, aShowStyles, aTrack, aMergeField, aDrawing});
    m_icons->addSeparator();
    auto* modeBtn = new QAction(smartIcon("mode"), "Layout / Draft / Outline", this);
    connect(modeBtn, &QAction::triggered, this, [this] {
        if (!ed()) return;
        setViewMode((ed()->viewMode() + 1) % 3);
    });
    m_icons->addAction(modeBtn);
    m_icons->setVisible(aShowIcons->isChecked());
}

void MainWindow::buildStylesBox() {
    m_stylesDock = new QDockWidget("Styles", this);
    m_stylesDock->setObjectName("StylesBox");
    m_stylesDock->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(4, 4, 4, 4);
    m_styleList = new QTreeWidget;
    m_styleList->setColumnCount(2);
    m_styleList->setHeaderHidden(true);
    m_styleList->setRootIsDecorated(false);
    m_styleList->header()->setStretchLastSection(false);
    m_styleList->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_styleList->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_styleList->setFocusPolicy(Qt::NoFocus);
    lay->addWidget(m_styleList);
    auto* row = new QHBoxLayout;
    auto* mod = new QPushButton("Modify...");
    auto* nw = new QPushButton("New...");
    mod->setObjectName("stylesModify");
    nw->setObjectName("stylesNew");
    row->addWidget(mod);
    row->addWidget(nw);
    lay->addLayout(row);
    m_stylesDock->setWidget(w);
    addDockWidget(Qt::RightDockWidgetArea, m_stylesDock);
    connect(m_styleList, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it) {
        if (!ed() || m_updating) return;
        ed()->applyStyle(it->text(0));
        ed()->setFocus();
        updateStatus();
    });
    connect(m_styleList, &QTreeWidget::itemDoubleClicked, this, [this] { styleDialog(false); });
    connect(mod, &QPushButton::clicked, this, [this] { if (m_profile == ClassicProfile) styleManager(); else styleDialog(false); });
    connect(nw, &QPushButton::clicked, this, [this] { if (m_profile == ClassicProfile) styleStatus(); else styleDialog(true); });
    connect(m_stylesDock, &QDockWidget::visibilityChanged, this, [this](bool v) {
        if (!isMinimized()) aShowStyles->setChecked(v);
    });
}

void MainWindow::buildStatusBar() {
    QStatusBar* sb = statusBar();
    sb->setSizeGripEnabled(true);
    m_sbStyle = new QToolButton;
    m_sbStyle->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_sbStyle->setPopupMode(QToolButton::InstantPopup);
    m_sbStyle->setMinimumWidth(130);
    m_sbStyle->setToolTip("Paragraph style");
    auto* styleMenu = new QMenu(m_sbStyle);
    m_sbStyle->setMenu(styleMenu);
    connect(styleMenu, &QMenu::aboutToShow, this, [this, styleMenu] {
        styleMenu->clear();
        if (!ed()) return;
        for (const QString& n : ed()->styles.namesByKey()) {
            const ParaStyle* s = ed()->styles.find(n);
            QAction* a = styleMenu->addAction(s->key.isEmpty() ? n : n + "\t" + s->key);
            a->setCheckable(true);
            a->setChecked(n == ed()->currentStyleName());
            connect(a, &QAction::triggered, this, [this, n] { ed()->applyStyle(n); ed()->setFocus(); updateStatus(); });
        }
    });
    m_sbFont = new QFontComboBox;
    m_sbFont->setMaximumWidth(190);
    m_sbFont->setToolTip("Typeface");
    m_sbSize = new QComboBox;
    m_sbSize->setEditable(true);
    for (int s : {8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 48, 60, 72}) m_sbSize->addItem(QString::number(s));
    m_sbSize->setMaximumWidth(64);
    m_sbSize->setToolTip("Point size");
    connect(m_sbFont, &QFontComboBox::currentFontChanged, this, [this](const QFont& f) {
        if (m_updating || !ed()) return;
        QTextCharFormat cf;
        cf.setFontFamilies(QStringList{f.family()});
        ed()->mergeCurrentCharFormat(cf);
        ed()->setFocus();
    });
    connect(m_sbSize, &QComboBox::textActivated, this, [this](const QString& t) {
        if (m_updating || !ed()) return;
        double v = t.toDouble();
        if (v < 1 || v > 400) return;
        QTextCharFormat cf;
        cf.setFontPointSize(v);
        ed()->mergeCurrentCharFormat(cf);
        ed()->setFocus();
    });
    m_sbMode = new QToolButton;
    m_sbMode->setText("Layout");
    m_sbMode->setToolTip("View mode: click to switch");
    connect(m_sbMode, &QToolButton::clicked, this, [this] { if (ed()) setViewMode((ed()->viewMode() + 1) % 3); });
    m_sbPage = new QLabel("Pg 1 of 1");
    m_sbPage->setMinimumWidth(90);
    m_sbPage->setAlignment(Qt::AlignCenter);
    m_sbRev = new QToolButton;
    m_sbRev->setText("Rev");
    m_sbRev->setCheckable(true);
    m_sbRev->setToolTip("Revision marking");
    connect(m_sbRev, &QToolButton::clicked, this, [this](bool on) { aTrack->setChecked(on); aTrack->trigger(); aTrack->setChecked(on); });
    m_sbIns = new QToolButton;
    m_sbIns->setText("Ins");
    m_sbIns->setToolTip("Insert / Typeover");
    connect(m_sbIns, &QToolButton::clicked, this, [this] { aTypeover->trigger(); });
    m_sbClock = new QLabel;
    m_sbClock->setVisible(aShowClock->isChecked());

    sb->addWidget(m_sbStyle);
    sb->addWidget(m_sbFont);
    sb->addWidget(m_sbSize);
    sb->addPermanentWidget(m_sbMode);
    sb->addPermanentWidget(m_sbPage);
    sb->addPermanentWidget(m_sbRev);
    sb->addPermanentWidget(m_sbIns);
    sb->addPermanentWidget(m_sbClock);
    m_amberStatusWidgets = {m_sbStyle, m_sbFont, m_sbSize, m_sbMode, m_sbPage, m_sbRev, m_sbIns};

    // classic status line: "Text line 3.  Font: Times New Roman 12  Style: \Document\Indented"   Page 1 « »
    m_sbClassicText = new QLabel;
    m_sbClassicText->setMinimumWidth(200);
    m_sbClassicText->setTextFormat(Qt::PlainText);
    m_sbClassicPage = new QLabel("Page 1");
    m_sbClassicPage->setFrameShape(QFrame::Panel);
    m_sbClassicPage->setFrameShadow(QFrame::Sunken);
    m_sbClassicPage->setMinimumWidth(70);
    m_sbClassicPage->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    m_sbPrevPage = new QToolButton;
    m_sbPrevPage->setText(QString::fromUtf8("\u00AB"));
    m_sbPrevPage->setToolTip("Previous page");
    m_sbNextPage = new QToolButton;
    m_sbNextPage->setText(QString::fromUtf8("\u00BB"));
    m_sbNextPage->setToolTip("Next page");
    connect(m_sbPrevPage, &QToolButton::clicked, this, [this] { if (ed()) { ed()->goToPage(std::max(1, ed()->currentPage() - 1)); ed()->setFocus(); } });
    connect(m_sbNextPage, &QToolButton::clicked, this, [this] { if (ed()) { ed()->goToPage(std::min(ed()->pageCount(), ed()->currentPage() + 1)); ed()->setFocus(); } });
    sb->addWidget(m_sbClassicText, 1);
    sb->addPermanentWidget(m_sbClassicPage);
    sb->addPermanentWidget(m_sbPrevPage);
    sb->addPermanentWidget(m_sbNextPage);
}

// ================================================================ documents

DocWindow* MainWindow::activeDoc() const {
    QMdiSubWindow* sw = m_mdi->activeSubWindow();
    if (!sw && !m_mdi->subWindowList().isEmpty()) sw = m_mdi->subWindowList().last();
    return sw ? qobject_cast<DocWindow*>(sw->widget()) : nullptr;
}

DocEdit* MainWindow::ed() const {
    DocWindow* w = activeDoc();
    return w ? w->edit() : nullptr;
}

DocWindow* MainWindow::newDocument(bool welcome) {
    auto* w = new DocWindow;
    w->setRulerVisible(m_showRuler);
    w->edit()->author = m_author;
    if (m_profile == ClassicProfile) {
        w->edit()->styles = StyleSheet::scribeDefaults();
        QTextCursor c(w->edit()->document());
        w->edit()->applyStyleToBlock(c, *w->edit()->styles.find("Document"), nullptr);
        w->edit()->document()->setModified(false);
        w->edit()->document()->clearUndoRedoStacks();
    }
    applyLookTo(w);
    if (welcome) w->loadWelcome(int(m_profile));
    else {
        static int n = 0;
        w->meta.title = ++n == 1 ? QString("Untitled") : QString("Untitled %1").arg(n);
    }
    QMdiSubWindow* sw = m_mdi->addSubWindow(w);
    sw->setWindowIcon(appIcon());
    sw->setAttribute(Qt::WA_DeleteOnClose);
    w->canClose = [this](DocWindow* d) { return maybeSave(d); };
    auto retitle = [w, sw] {
        sw->setWindowTitle(w->displayName() + "[*]");
        sw->setWindowModified(w->isModified());
    };
    connect(w, &DocWindow::titleChanged, this, [this, retitle] { retitle(); updateWindowTitle(); });
    connect(w->edit(), &DocEdit::statusChanged, this, [this, w] { if (w == activeDoc()) updateStatus(); });
    connect(w->edit(), &DocEdit::pagesChanged, this, [this, w] { if (w == activeDoc()) updateStatus(); });
    connect(w->edit(), &QTextEdit::currentCharFormatChanged, this, [this, w] { if (w == activeDoc()) updateStatus(); });
    setupPane(w->edit());
    w->edit()->setShowFields(aShowFields->isChecked());
    if (aSpellAsYouType->isChecked()) w->edit()->setSpellCheck(true);
    connect(w, &DocWindow::paneCreated, this, [this](DocEdit* e) { setupPane(e); });
    connect(w, &DocWindow::currentPaneChanged, this, [this, w] { if (w == activeDoc()) { updateStatus(); updateStylesBox(); } });
    retitle();
    sw->resize(m_mdi->size() * 0.92);
    sw->showMaximized();
    w->edit()->setFocus();
    updateStatus();
    updateStylesBox();
    updateActions();
    return w;
}

void MainWindow::openPath(const QString& path) {
    for (auto* sw : m_mdi->subWindowList()) {
        auto* w = qobject_cast<DocWindow*>(sw->widget());
        if (w && QFileInfo(w->filePath) == QFileInfo(path)) { m_mdi->setActiveSubWindow(sw); return; }
    }
    // reuse an untouched empty window
    DocWindow* target = activeDoc();
    if (!(target && target->filePath.isEmpty() && !target->isModified() && target->edit()->document()->isEmpty()))
        target = newDocument();
    QString err;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    bool ok = target->load(path, &err);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, "Open", QString("Amber Pro couldn't open %1.\n\n%2").arg(QFileInfo(path).fileName(), err));
        if (target->edit()->document()->isEmpty()) {
            if (auto* sw = qobject_cast<QMdiSubWindow*>(target->parentWidget())) { target->canClose = nullptr; sw->close(); }
        }
        return;
    }
    target->edit()->author = m_author;
    target->edit()->applyPageSetup();
    target->setModified(false);  // a freshly opened file has no changes (page setup alone isn't one)
    QSettings().setValue("lastDir", QFileInfo(path).absolutePath());
    addRecent(path);
    if (!FileFormats::isNative(path))
        message(QString("Opened %1. Use Save As to keep it as an Amber Pro document, or save it back as %2.")
                    .arg(QFileInfo(path).fileName(), QFileInfo(path).suffix().toUpper()));
    else message("Opened " + QFileInfo(path).fileName());
    updateStatus();
    updateStylesBox();
    updateActions();
}

bool MainWindow::saveDoc(DocWindow* w, bool saveAs) {
    QString path = w->filePath;
    if (saveAs || path.isEmpty()) {
        QSettings s;
        QString def = QDir(s.value("lastDir").toString()).filePath(w->meta.title + ".amp");
        QString filter;
        path = QFileDialog::getSaveFileName(this, "Save As", def, FileFormats::saveFilter(), &filter);
        if (path.isEmpty()) return false;
        if (QFileInfo(path).suffix().isEmpty()) path += "." + FileFormats::defaultSuffixForFilter(filter);
        s.setValue("lastDir", QFileInfo(path).absolutePath());
    }
    QString err;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    bool ok = w->saveTo(path, &err);
    QApplication::restoreOverrideCursor();
    if (!ok) { QMessageBox::warning(this, "Save", QString("The file couldn't be saved.\n\n%1").arg(err)); return false; }
    addRecent(path);
    if (FileFormats::isNative(path)) message("Saved " + QFileInfo(path).fileName());
    else message(QString("Saved a copy as %1. The window still holds your Amber Pro document.").arg(QFileInfo(path).fileName()));
    return FileFormats::isNative(path) || !saveAs ? true : true;
}

bool MainWindow::maybeSave(DocWindow* w) {
    if (!w->isModified()) return true;
    auto r = QMessageBox::question(this, "Amber Pro", QString("Save changes to %1?").arg(w->displayName()),
                                   QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (r == QMessageBox::Cancel) return false;
    if (r == QMessageBox::Discard) return true;
    if (!saveDoc(w, w->filePath.isEmpty())) return false;
    return !w->isModified();
}

void MainWindow::closeEvent(QCloseEvent* e) {
    m_mdi->closeAllSubWindows();
    if (!m_mdi->subWindowList().isEmpty()) { e->ignore(); return; }
    saveSettings();
    e->accept();
}

void MainWindow::addRecent(const QString& path) {
    QString p = QFileInfo(path).absoluteFilePath();
    m_recent.removeAll(p);
    m_recent.prepend(p);
    while (m_recent.size() > 8) m_recent.removeLast();
    QSettings().setValue("recent", m_recent);
    rebuildRecent();
}

void MainWindow::rebuildRecent() {
    m_recentMenu->clear();
    int i = 1;
    for (const QString& p : m_recent) {
        m_recentMenu->addAction(QString("&%1 %2").arg(i++).arg(QFileInfo(p).fileName()), this, [this, p] { openPath(p); })->setToolTip(p);
    }
    m_recentMenu->setEnabled(!m_recent.isEmpty());
}

void MainWindow::message(const QString& t) { statusBar()->showMessage(t, 6000); }

// ================================================================ updates

void MainWindow::updateWindowTitle() {
    DocWindow* w = activeDoc();
    setWindowTitle(w ? QString("Amber Pro - [%1%2]").arg(w->displayName(), w->isModified() ? " *" : "") : QString("Amber Pro"));
}

void MainWindow::updateStatus() {
    DocEdit* e = ed();
    m_updating = true;
    if (!e) {
        m_sbStyle->setText("-");
        m_sbPage->setText("");
        m_updating = false;
        return;
    }
    if (m_profile == ClassicProfile) {
        QTextCharFormat ccf = e->currentCharFormat();
        QString cfam = ccf.fontFamilies().toStringList().value(0);
        if (cfam.isEmpty()) cfam = e->document()->defaultFont().family();
        double cpt = ccf.fontPointSize() > 0 ? ccf.fontPointSize() : e->document()->defaultFont().pointSizeF();
        QString extra;
        if (e->tracking()) extra += "  Revisions marked.";
        if (e->overwriteMode()) extra += "  Typeover.";
        m_sbClassicText->setText(QString("Text line %1%2.  Font: %3 %4  Style: %5%6")
                                     .arg(e->lineNumber())
                                     .arg(e->document()->isModified() ? " (modified)" : "")
                                     .arg(cfam).arg(cpt).arg(e->styles.path(e->currentStyleName())).arg(extra));
        m_sbClassicPage->setText(e->viewMode() == DocEdit::Layout ? QString("Page %1").arg(e->currentPage())
                                                                  : QString("%1 words").arg(e->wordCount()));
    }
    m_sbStyle->setText(e->currentStyleName() + "  ▴");
    QTextCharFormat cf = e->currentCharFormat();
    QString fam = cf.fontFamilies().toStringList().value(0);
    if (fam.isEmpty()) fam = e->document()->defaultFont().family();
    if (m_sbFont->currentFont().family() != fam) m_sbFont->setCurrentFont(QFont(fam));
    double pt = cf.fontPointSize() > 0 ? cf.fontPointSize() : e->document()->defaultFont().pointSizeF();
    m_sbSize->setEditText(QString::number(pt));
    if (e->viewMode() == DocEdit::Layout) m_sbPage->setText(QString("Pg %1 of %2").arg(e->currentPage()).arg(e->pageCount()));
    else m_sbPage->setText(QString("%1 words").arg(e->wordCount()));
    m_sbMode->setText(e->viewMode() == DocEdit::Layout ? "Layout" : e->viewMode() == DocEdit::Draft ? "Draft" : "Outline");
    int revs = e->revisionCount();
    m_sbRev->setChecked(e->tracking());
    m_sbRev->setText(revs ? QString("Rev %1").arg(revs) : QString("Rev"));
    m_sbRev->setToolTip(QString("Revision marking is %1. %2 revision%3 in this document.")
                            .arg(e->tracking() ? "on" : "off").arg(revs).arg(revs == 1 ? "" : "s"));
    m_sbIns->setText(e->overwriteMode() ? "Type" : "Ins");
    aTrack->setChecked(e->tracking());
    aTypeover->setChecked(e->overwriteMode());
    aBold->setChecked(cf.fontWeight() >= QFont::DemiBold);
    aItalic->setChecked(cf.fontItalic());
    aUnderline->setChecked(cf.fontUnderline() && !cf.hasProperty(Prop::RevType));
    aStrike->setChecked(cf.fontStrikeOut() && !cf.hasProperty(Prop::RevType));
    aSuper->setChecked(cf.verticalAlignment() == QTextCharFormat::AlignSuperScript);
    aSub->setChecked(cf.verticalAlignment() == QTextCharFormat::AlignSubScript);
    aLayout->setChecked(e->viewMode() == DocEdit::Layout);
    aDraft->setChecked(e->viewMode() == DocEdit::Draft);
    aOutline->setChecked(e->viewMode() == DocEdit::Outline);
    aCollapse->setChecked(e->collapsed());
    // highlight current style in the box
    QString cur = e->currentStyleName();
    QList<QTreeWidgetItem*> hits = m_styleList->findItems(cur, Qt::MatchExactly | Qt::MatchRecursive, 0);
    if (!hits.isEmpty()) m_styleList->setCurrentItem(hits.first());
    bool inTable = e->textCursor().currentTable() != nullptr;
    for (QAction* a : {aRowAbove, aRowBelow, aColLeft, aColRight, aDelRow, aDelCol, aMergeCells, aSplitCells, aShadeCells, aDelTable})
        a->setEnabled(inTable);
    bool inFrame = currentFloatingFrame(e) != nullptr;
    aFrameModify->setEnabled(inFrame);
    aFrameDelete->setEnabled(inFrame);
    m_updating = false;
    updateContextMenus();
}

void MainWindow::updateStylesBox() {
    m_updating = true;
    m_styleList->clear();
    if (DocEdit* e = ed()) {
        if (m_profile == ClassicProfile) {
            // the style palette is a tree, like the original
            std::function<void(QTreeWidgetItem*, const QString&)> add = [&](QTreeWidgetItem* parent, const QString& n) {
                auto* it = parent ? new QTreeWidgetItem(parent, {n}) : new QTreeWidgetItem(m_styleList, {n});
                const ParaStyle* s = e->styles.find(n);
                if (s && !s->key.isEmpty()) it->setToolTip(0, QString("%1  (%2)").arg(e->styles.path(n), classicKeyName(s->key)));
                for (const QString& c : e->styles.children(n)) add(it, c);
            };
            for (const QString& r : e->styles.roots()) add(nullptr, r);
            m_styleList->expandAll();
        } else {
            for (const QString& n : e->styles.namesByKey()) {
                auto* it = new QTreeWidgetItem({n, e->styles.find(n)->key});
                it->setForeground(1, QColor(110, 110, 110));
                m_styleList->addTopLevelItem(it);
            }
        }
    }
    m_updating = false;
    updateStatus();
}

void MainWindow::updateActions() {
    bool has = ed() != nullptr;
    for (QAction* a : findChildren<QAction*>()) {
        if (a == aNew || a == aOpen || a == aExit || a == aShowIcons || a == aShowRuler || a == aShowStyles ||
            a == aShowClock || a == aUserSetup || a->menu()) continue;
        if (a->parent() == this) a->setEnabled(has);
    }
    if (has) updateStatus();
}

void MainWindow::rebuildWindowMenu() {
    m_windowMenu->clear();
    m_windowMenu->addAction("&Cascade", m_mdi, &QMdiArea::cascadeSubWindows);
    m_windowMenu->addAction("&Tile", m_mdi, &QMdiArea::tileSubWindows);
    m_windowMenu->addAction("&Next", QKeySequence(Qt::CTRL | Qt::Key_F6), m_mdi, &QMdiArea::activateNextSubWindow);
    m_windowMenu->addAction("&Previous", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F6), m_mdi, &QMdiArea::activatePreviousSubWindow);
    auto list = m_mdi->subWindowList();
    if (!list.isEmpty()) m_windowMenu->addSeparator();
    int i = 1;
    for (QMdiSubWindow* sw : list) {
        auto* w = qobject_cast<DocWindow*>(sw->widget());
        QAction* a = m_windowMenu->addAction(QString("&%1 %2").arg(i++).arg(w ? w->displayName() : sw->windowTitle()));
        a->setCheckable(true);
        a->setChecked(sw == m_mdi->activeSubWindow());
        connect(a, &QAction::triggered, this, [this, sw] { m_mdi->setActiveSubWindow(sw); });
    }
}

// ================================================================ commands

void MainWindow::setViewMode(int m) {
    if (!ed()) return;
    ed()->setViewMode(DocEdit::ViewMode(m));
    updateStatus();
}

void MainWindow::applyStyleKey(const QString& key) {
    if (!ed()) return;
    QString n = ed()->styles.styleForKey(key);
    if (n.isEmpty()) { message(QString("No style is assigned to %1. Use Style › Modify Style to assign one.").arg(key)); return; }
    ed()->applyStyle(n);
    updateStatus();
}

void MainWindow::styleDialog(bool create) {
    DocEdit* e = ed();
    if (!e) return;
    StyleDialog d(e->styles, e->currentStyleName(), create, this);
    if (d.exec() != QDialog::Accepted) return;
    ParaStyle s = d.result();
    if (create) {
        e->styles.set(s);
        e->applyStyle(s.name);
        message(QString("Created style “%1”").arg(s.name));
    } else {
        ParaStyle before = *e->styles.find(d.originalName());
        const auto changed = e->styles.modify(before, s);
        for (const auto& pr : changed) e->restyleAll(pr.first, pr.second);
        message(changed.size() > 1 ? QString("Updated style “%1” and %2 styles based on it").arg(s.name).arg(changed.size() - 1)
                                   : QString("Updated style “%1”").arg(s.name));
    }
    updateStylesBox();
}

void MainWindow::saveStyleSheet() {
    DocEdit* e = ed();
    if (!e) return;
    QString path = QFileDialog::getSaveFileName(this, "Save as Style Sheet", QSettings().value("lastDir").toString(), "Amber Pro style sheet (*.sty)");
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += ".sty";
    QJsonObject o;
    o["format"] = "amberpro-styles";
    o["styles"] = e->styles.toJson();
    QJsonObject pg;
    pg["mt"] = e->page.mt; pg["mb"] = e->page.mb; pg["ml"] = e->page.ml; pg["mr"] = e->page.mr;
    pg["paper"] = e->page.paper; pg["landscape"] = e->page.landscape;
    o["page"] = pg;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { QMessageBox::warning(this, "Style Sheet", f.errorString()); return; }
    f.write(QJsonDocument(o).toJson());
    message("Saved style sheet " + QFileInfo(path).fileName());
}

void MainWindow::useStyleSheet() {
    DocEdit* e = ed();
    if (!e) return;
    QString path = QFileDialog::getOpenFileName(this, "Use Another Style Sheet", QSettings().value("lastDir").toString(), "Amber Pro style sheet (*.sty)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { QMessageBox::warning(this, "Style Sheet", f.errorString()); return; }
    QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if (o["format"].toString() != "amberpro-styles") { QMessageBox::warning(this, "Style Sheet", "That file is not an Amber Pro style sheet."); return; }
    StyleSheet ss = StyleSheet::fromJson(o["styles"].toArray());
    for (const ParaStyle& s : ss.styles) {
        const ParaStyle* old = e->styles.find(s.name);
        ParaStyle before = old ? *old : s;
        e->styles.set(s);
        if (old) e->restyleAll(before, s);
    }
    QJsonObject pg = o["page"].toObject();
    if (!pg.isEmpty()) {
        e->page.mt = pg["mt"].toDouble(1); e->page.mb = pg["mb"].toDouble(1);
        e->page.ml = pg["ml"].toDouble(1); e->page.mr = pg["mr"].toDouble(1);
        e->page.paper = pg["paper"].toString("Letter"); e->page.landscape = pg["landscape"].toBool();
        e->applyPageSetup();
    }
    e->document()->setModified(true);
    updateStylesBox();
    message("Applied style sheet " + QFileInfo(path).fileName());
}

void MainWindow::pageLayout() {
    DocEdit* e = ed();
    if (!e) return;
    PageDialog d(e->page, this);
    if (d.exec() != QDialog::Accepted) return;
    e->page = d.result();
    e->applyPageSetup();
    e->document()->setModified(true);
    updateStatus();
}

void MainWindow::createFrame() {
    DocEdit* e = ed();
    if (!e) return;
    FrameSettings fs;
    FrameDialog d(fs, true, this);
    if (d.exec() != QDialog::Accepted) return;
    QTextCursor c = e->textCursor();
    c.clearSelection();
    c.beginEditBlock();
    if (!c.currentTable()) c.movePosition(QTextCursor::StartOfBlock);
    QTextFrameFormat ff;
    QTextFrame* f = c.insertFrame(ff);
    applyFrameSettings(f, d.result());
    e->makeFrameAnchor(f);
    QTextCursor fc = f->firstCursorPosition();
    e->applyStyleToBlock(fc, *e->styles.find(e->styles.roleStyle("single")), nullptr);
    c.endEditBlock();
    e->setTextCursor(fc);
    e->setFocus();
}

void MainWindow::modifyFrame() {
    DocEdit* e = ed();
    QTextFrame* f = e ? currentFloatingFrame(e) : nullptr;
    if (!f) { message("Put the cursor inside a frame first"); return; }
    FrameDialog d(frameSettingsOf(f), false, this);
    if (d.exec() != QDialog::Accepted) return;
    applyFrameSettings(f, d.result());
    e->document()->setModified(true);
}

void MainWindow::deleteFrame() {
    DocEdit* e = ed();
    QTextFrame* f = e ? currentFloatingFrame(e) : nullptr;
    if (!f) { message("Put the cursor inside a frame first"); return; }
    if (QMessageBox::question(this, "Delete Frame", "Delete this frame and everything in it?") != QMessageBox::Yes) return;
    QTextCursor c(e->document());
    c.setPosition(f->firstPosition() - 1);
    c.setPosition(f->lastPosition() + 1, QTextCursor::KeepAnchor);
    c.removeSelectedText();
}

void MainWindow::insertPicture() {
    DocEdit* e = ed();
    if (!e) return;
    QString filter = "Pictures (";
    for (auto& f : QImageReader::supportedImageFormats()) filter += "*." + QString::fromLatin1(f) + " ";
    filter = filter.trimmed() + ")";
    QString path = QFileDialog::getOpenFileName(this, "Insert Picture", QSettings().value("pictureDir").toString(), filter);
    if (path.isEmpty()) return;
    QSettings().setValue("pictureDir", QFileInfo(path).absolutePath());
    QImage img(path);
    if (img.isNull()) { QMessageBox::warning(this, "Insert Picture", "That picture could not be read."); return; }
    QString name = "picture-" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    e->document()->addResource(QTextDocument::ImageResource, QUrl(name), img);
    QTextCursor c = e->textCursor();
    c.beginEditBlock();
    QTextFrame* frame = currentFloatingFrame(e);
    double maxW = frame ? frame->frameFormat().width().rawValue() - 2 * frame->frameFormat().padding() - 2 : inToPx(3.0);
    if (!frame) {
        FrameSettings fs;
        fs.widthIn = pxToIn(std::min<double>(img.width(), maxW)) + 0.15;
        QTextFrameFormat ff;
        c.clearSelection();
        if (!c.currentTable()) c.movePosition(QTextCursor::StartOfBlock);
        frame = c.insertFrame(ff);
        applyFrameSettings(frame, fs);
        e->makeFrameAnchor(frame);
        c = frame->firstCursorPosition();
        e->applyStyleToBlock(c, *e->styles.find(e->styles.roleStyle("single")), nullptr);
        maxW = inToPx(fs.widthIn) - 2 * ptToPx(fs.padPt) - 2;
    }
    QTextImageFormat imf;
    imf.setName(name);
    double w = std::min<double>(img.width(), maxW);
    imf.setWidth(w);
    imf.setHeight(img.height() * w / img.width());
    c.insertImage(imf);
    c.endEditBlock();
    e->setTextCursor(c);
}

void MainWindow::createTable() {
    DocEdit* e = ed();
    if (!e) return;
    TableDialog d(this);
    if (d.exec() != QDialog::Accepted) return;
    QTextCursor c = e->textCursor();
    c.beginEditBlock();
    QTextTableFormat tf;
    tf.setBorder(1);
    tf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    tf.setBorderBrush(QColor(68, 68, 68));
    tf.setCellPadding(4);
    tf.setCellSpacing(0);
    tf.setBorderCollapse(true);
    tf.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    QTextTable* t = c.insertTable(d.rows(), d.cols(), tf);
    const ParaStyle* single = e->styles.find(e->styles.roleStyle("single"));
    for (int r = 0; r < d.rows(); ++r)
        for (int col = 0; col < d.cols(); ++col) {
            QTextTableCell cell = t->cellAt(r, col);
            QTextCursor cc = cell.firstCursorPosition();
            e->applyStyleToBlock(cc, *single, nullptr);
            if (r == 0 && d.headerRow()) {
                QTextCharFormat bf = single->charFormat();
                bf.setFontWeight(QFont::Bold);
                cc.setBlockCharFormat(bf);
                QTextTableCellFormat cf = cell.format().toTableCellFormat();
                cf.setBackground(QColor(232, 232, 232));
                cell.setFormat(cf);
            }
        }
    c.endEditBlock();
    e->setTextCursor(t->cellAt(0, 0).firstCursorPosition());
    e->setFocus();
}

void MainWindow::tableOp(int op) {
    DocEdit* e = ed();
    if (!e) return;
    QTextCursor c = e->textCursor();
    QTextTable* t = c.currentTable();
    if (!t) { message("Put the cursor in a table first"); return; }
    QTextTableCell cell = t->cellAt(c);
    c.beginEditBlock();
    switch (op) {
    case 0: t->insertRows(cell.row(), 1); break;
    case 1: t->insertRows(cell.row() + cell.rowSpan(), 1); break;
    case 2: t->insertColumns(cell.column(), 1); break;
    case 3: t->insertColumns(cell.column() + cell.columnSpan(), 1); break;
    case 4:
        if (t->rows() == 1) { c.endEditBlock(); tableOp(9); return; }
        t->removeRows(cell.row(), 1);
        break;
    case 5:
        if (t->columns() == 1) { c.endEditBlock(); tableOp(9); return; }
        t->removeColumns(cell.column(), 1);
        break;
    case 6:
        if (!c.hasSelection()) message("Select the cells to merge first");
        else t->mergeCells(c);
        break;
    case 7: t->splitCell(cell.row(), cell.column(), 1, 1); break;
    case 8: {
        c.endEditBlock();
        QColor col = QColorDialog::getColor(QColor(232, 232, 232), this, "Shade Cells");
        if (!col.isValid()) return;
        c.beginEditBlock();
        int r0 = cell.row(), nr = 1, c0 = cell.column(), nc = 1;
        if (c.hasComplexSelection()) c.selectedTableCells(&r0, &nr, &c0, &nc);
        for (int r = r0; r < r0 + nr; ++r)
            for (int k = c0; k < c0 + nc; ++k) {
                QTextTableCell tc = t->cellAt(r, k);
                QTextTableCellFormat f = tc.format().toTableCellFormat();
                if (col == Qt::white) f.clearBackground(); else f.setBackground(col);
                tc.setFormat(f);
            }
        break;
    }
    case 9: {
        QTextCursor d(e->document());
        d.setPosition(t->firstPosition() - 1);
        d.setPosition(t->lastPosition() + 1, QTextCursor::KeepAnchor);
        d.removeSelectedText();
        break;
    }
    }
    c.endEditBlock();
    e->assignMissingStyles();
    updateStatus();
}

void MainWindow::changeCase(int mode) {
    DocEdit* e = ed();
    if (!e) return;
    QTextCursor c = e->textCursor();
    if (!c.hasSelection()) { message("Select some text first"); return; }
    int s = c.selectionStart(), z = c.selectionEnd();
    auto ps = e->pieces(s, z);
    QTextCursor w(e->document());
    w.beginEditBlock();
    bool startWord = true;
    QList<QString> texts;
    for (auto& p : ps) {
        QTextCursor t(e->document());
        t.setPosition(p.a);
        t.setPosition(p.b, QTextCursor::KeepAnchor);
        QString x = t.selectedText();
        if (mode == 0) x = x.toUpper();
        else if (mode == 1) x = x.toLower();
        else {
            for (int i = 0; i < x.size(); ++i) {
                if (x[i].isLetter()) { x[i] = startWord ? x[i].toUpper() : x[i].toLower(); startWord = false; }
                else startWord = x[i].isSpace() || x[i] == '-' || x[i] == QChar::ParagraphSeparator;
            }
        }
        texts << x;
    }
    for (int i = int(ps.size()) - 1; i >= 0; --i) {
        QTextCursor t(e->document());
        t.setPosition(ps[i].a);
        t.setPosition(ps[i].b, QTextCursor::KeepAnchor);
        t.insertText(texts[i], ps[i].f);
    }
    w.endEditBlock();
    QTextCursor sel(e->document());
    sel.setPosition(s);
    sel.setPosition(z, QTextCursor::KeepAnchor);
    e->setTextCursor(sel);
}

void MainWindow::sortParagraphs() {
    DocEdit* e = ed();
    if (!e) return;
    QTextCursor c = e->textCursor();
    QTextDocument* d = e->document();
    QTextBlock first = d->findBlock(c.selectionStart()), last = d->findBlock(c.selectionEnd());
    if (first == last) { message("Select two or more paragraphs to sort"); return; }
    if (QTextCursor(first).currentTable() || QTextCursor(last).currentTable()) { message("Sorting works on paragraphs outside tables"); return; }
    struct Item { QString key; QTextDocumentFragment frag; QTextBlockFormat bf; QString style; };
    QList<Item> items;
    for (QTextBlock b = first; b.isValid(); b = b.next()) {
        QTextCursor bc(b);
        bc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        items.append({b.text(), bc.selection(), b.blockFormat(), b.blockFormat().stringProperty(Prop::StyleName)});
        if (b == last) break;
    }
    QCollator coll;
    coll.setNumericMode(true);
    coll.setCaseSensitivity(Qt::CaseInsensitive);
    QList<Item> sorted = items;
    std::stable_sort(sorted.begin(), sorted.end(), [&](const Item& a, const Item& b) { return coll.compare(a.key, b.key) < 0; });
    int firstNum = first.blockNumber();
    QTextCursor w(d);
    w.beginEditBlock();
    for (int k = 0; k < sorted.size(); ++k) {
        QTextBlock b = d->findBlockByNumber(firstNum + k);
        QTextCursor bc(b);
        bc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        bc.removeSelectedText();
        bc.insertFragment(sorted[k].frag);
        const ParaStyle* st = e->styles.find(sorted[k].style);
        if (st && st->isList() == bool(QTextCursor(d->findBlockByNumber(firstNum + k)).currentList())) {
            QTextBlockFormat bf = sorted[k].bf;
            QTextCursor(d->findBlockByNumber(firstNum + k)).mergeBlockFormat(bf);
        }
    }
    w.endEditBlock();
    message(QString("Sorted %1 paragraphs").arg(sorted.size()));
}

void MainWindow::insertDate() {
    if (!ed()) return;
    ed()->textCursor().insertText(QLocale().toString(QDate::currentDate(), QLocale::LongFormat));
}

void MainWindow::textColor() {
    if (!ed()) return;
    QColor c = QColorDialog::getColor(ed()->currentCharFormat().foreground().color(), this, "Text Color");
    if (!c.isValid()) return;
    QTextCharFormat f;
    f.setForeground(c);
    ed()->mergeCurrentCharFormat(f);
}

void MainWindow::clearFormatting() {
    DocEdit* e = ed();
    if (!e) return;
    QTextCursor c = e->textCursor();
    if (!c.hasSelection()) c.select(QTextCursor::BlockUnderCursor);
    auto ps = e->pieces(c.selectionStart(), c.selectionEnd());
    QTextCursor w(e->document());
    w.beginEditBlock();
    for (auto& p : ps) {
        if (p.f.isImageFormat()) continue;
        const ParaStyle* st = e->styles.find(e->document()->findBlock(p.a).blockFormat().stringProperty(Prop::StyleName));
        if (!st) st = &e->styles.bodyText();
        QTextCharFormat f = st->charFormat();
        for (int prop : {int(Prop::RevType), int(Prop::RevAuthor), int(Prop::RevTime), int(Prop::RevOrigFg), int(Prop::MergeField)})
            if (p.f.hasProperty(prop)) f.setProperty(prop, p.f.property(prop));
        if (p.f.hasProperty(Prop::RevType) || p.f.hasProperty(Prop::MergeField)) {
            f.setForeground(p.f.foreground());
            f.setBackground(p.f.background());
            f.setFontStrikeOut(p.f.fontStrikeOut());
            f.setFontUnderline(p.f.fontUnderline());
        }
        QTextCursor t(e->document());
        t.setPosition(p.a);
        t.setPosition(p.b, QTextCursor::KeepAnchor);
        t.setCharFormat(f);
    }
    w.endEditBlock();
    updateStatus();
}

void MainWindow::selectMergeData() {
    DocWindow* w = activeDoc();
    if (!w) return;
    QString path = QFileDialog::getOpenFileName(this, "Select Merge Data File", QSettings().value("lastDir").toString(),
                                                "Data files (*.csv *.txt *.tsv);;All files (*)");
    if (path.isEmpty()) return;
    QString err;
    MergeData d = MergeData::loadCsv(path, &err);
    if (d.isEmpty()) { QMessageBox::warning(this, "Merge", "The data file couldn't be read.\n\n" + err); return; }
    w->meta.merge = d;
    w->setModified(true);
    message(QString("Data file has %1 records and %2 fields: %3").arg(d.rows.size()).arg(d.headers.size()).arg(d.headers.join(", ")));
}

void MainWindow::insertMergeField() {
    DocWindow* w = activeDoc();
    if (!w) return;
    if (w->meta.merge.isEmpty()) {
        selectMergeData();
        if (w->meta.merge.isEmpty()) return;
    }
    QString f = pickMergeField(w->meta.merge, this);
    if (!f.isEmpty()) w->edit()->insertMergeField(f);
    w->edit()->setFocus();
}

void MainWindow::runMerge() {
    DocWindow* src = activeDoc();
    if (!src) return;
    if (src->meta.merge.isEmpty()) { message("Select a data file first (Tools › Merge › Select Data File)"); return; }
    QStringList used = src->edit()->mergeFieldsUsed();
    if (used.isEmpty()) { QMessageBox::information(this, "Merge", "This document has no merge fields yet. Use Tools › Merge › Insert Merge Field."); return; }
    QStringList missing;
    for (auto& f : used) {
        bool found = false;
        for (auto& h : src->meta.merge.headers) if (h.compare(f, Qt::CaseInsensitive) == 0) found = true;
        if (!found) missing << f;
    }
    if (!missing.isEmpty() &&
        QMessageBox::question(this, "Merge", QString("The data file has no field named %1. Those fields will be left blank. Merge anyway?")
                                                 .arg(missing.join(", "))) != QMessageBox::Yes) return;
    MergeOptions opt;
    if (!mergeDialog(src->meta.merge, opt, this)) return;
    MergeData data = src->meta.merge;
    QString title = src->meta.title;
    DocWindow* out = newDocument();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    int n = performMerge(src->edit(), out->edit(), data, opt.from, opt.to, opt.filterField, opt.filterValue);
    QApplication::restoreOverrideCursor();
    out->meta.title = "Merged - " + title;
    out->edit()->applyPageSetup();
    out->edit()->moveCursor(QTextCursor::Start);
    out->setModified(true);
    updateStylesBox();
    message(QString("Merged %1 record%2 into a new document").arg(n).arg(n == 1 ? "" : "s"));
}

void MainWindow::userSetup() {
    QDialog d(this);
    d.setWindowTitle("User Setup");
    auto* top = new QVBoxLayout(&d);
    auto* f = new QFormLayout;
    auto* name = new QLineEdit(m_author);
    auto* mins = new QSpinBox;
    mins->setRange(0, 120);
    mins->setValue(m_autosaveMinutes);
    mins->setSuffix(" min");
    mins->setSpecialValueText("Off");
    f->addRow("Your name (revision marks):", name);
    f->addRow("Auto-timed save every:", mins);
    f->addRow("", new QLabel("Auto-timed save applies to documents already saved as .amp files."));
    top->addLayout(f);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    top->addWidget(bb);
    if (d.exec() != QDialog::Accepted) return;
    m_author = name->text().trimmed().isEmpty() ? QString("Author") : name->text().trimmed();
    m_autosaveMinutes = mins->value();
    for (auto* sw : m_mdi->subWindowList()) if (auto* w = qobject_cast<DocWindow*>(sw->widget())) w->edit()->author = m_author;
    m_autosave->stop();
    if (m_autosaveMinutes > 0) m_autosave->start(m_autosaveMinutes * 60000);
    saveSettings();
}

void MainWindow::autoSave() {
    int n = 0;
    for (auto* sw : m_mdi->subWindowList()) {
        auto* w = qobject_cast<DocWindow*>(sw->widget());
        if (!w || w->filePath.isEmpty() || !w->isModified()) continue;
        QString err;
        if (w->saveTo(w->filePath, &err)) ++n;
    }
    if (n) message(QString("Auto-saved %1 document%2").arg(n).arg(n == 1 ? "" : "s"));
}

void MainWindow::docInfo() {
    DocWindow* w = activeDoc();
    if (!w) return;
    if (docInfoDialog(w->edit(), w->meta.title, w->meta.created, w->meta.revised, this)) {
        w->setModified(true);
        emit w->titleChanged();
    }
}

// ================================================================ RetroWrite suite
// RetroWrite.exe sits one folder up (RetroWrite\AmberPro\AmberPro.exe) or next to Amber Pro, or
// where Settings say. The document goes across as a file RetroWrite reads (.docx, .rtf, .txt).
static QString findRetroWrite() {
    QStringList tries = {QSettings().value("retrowritePath").toString(),
                         QDir(QCoreApplication::applicationDirPath()).filePath("../RetroWrite.exe"),
                         QDir(QCoreApplication::applicationDirPath()).filePath("RetroWrite.exe")};
    for (const QString& t : tries)
        if (!t.isEmpty() && QFileInfo(t).isFile()) return QFileInfo(t).absoluteFilePath();
    return {};
}

void MainWindow::openInRetroWrite() {
    QString exe = findRetroWrite();
    if (exe.isEmpty()) {
        exe = QFileDialog::getOpenFileName(this, "Where is RetroWrite.exe?", QString(), "RetroWrite (RetroWrite.exe)");
        if (exe.isEmpty()) return;
        QSettings().setValue("retrowritePath", exe);
    }
    QString path;
    if (DocWindow* w = activeDoc()) {
        path = w->filePath.isEmpty() ? w->importPath : w->filePath;
        static const QStringList readable = {"docx", "rtf", "txt", "md", "text"};
        bool ok = !path.isEmpty() && readable.contains(QFileInfo(path).suffix().toLower());
        if (w->isModified() || !ok) {
            QString target = ok ? path
                             : path.isEmpty() ? QString()
                                              : QDir(QFileInfo(path).absolutePath()).filePath(QFileInfo(path).completeBaseName() + ".docx");
            QString question = ok ? QString("Save the changes to %1 so RetroWrite opens this version?").arg(QFileInfo(path).fileName())
                                  : QString("RetroWrite opens Word files. Save this document as a Word file (%1) first?")
                                        .arg(target.isEmpty() ? QString("a .docx") : QFileInfo(target).fileName());
            auto r = QMessageBox::question(this, "RetroWrite", question, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Yes);
            if (r != QMessageBox::Yes) return;
            if (target.isEmpty()) {
                QSettings s;
                target = QFileDialog::getSaveFileName(this, "Save as Word file", QDir(s.value("lastDir").toString()).filePath(w->meta.title + ".docx"),
                                                      "Word document (*.docx)");
                if (target.isEmpty()) return;
                if (QFileInfo(target).suffix().isEmpty()) target += ".docx";
            }
            QString err;
            if (!w->saveTo(target, &err)) {
                QMessageBox::warning(this, "RetroWrite", QString("The file couldn't be saved.\n\n%1").arg(err));
                return;
            }
            if (target == path) w->setModified(false);
            path = target;
        }
    }
    QStringList args;
    if (!path.isEmpty()) args << QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    if (!QProcess::startDetached(exe, args)) QMessageBox::warning(this, "RetroWrite", "RetroWrite could not be started:\n" + exe);
}
