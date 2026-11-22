#pragma once
#include <QMainWindow>
#include <QPointer>
#include <QHash>
#include <QKeySequence>
#include <QTextBlockFormat>
#include <QTextCharFormat>

class QAction;
class QActionGroup;
class QComboBox;
class QDockWidget;
class QFontComboBox;
class QLabel;
class QMdiArea;
class QMdiSubWindow;
class QMenu;
class QTimer;
class QToolBar;
class QToolButton;
class QTreeWidget;
class DocEdit;
class DocWindow;
class FindDialog;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    void openPath(const QString& path);
    DocWindow* newDocument(bool welcome = false);

    enum Profile { AmberProfile = 0, ClassicProfile = 1, WordProProfile = 2 };
    void applyProfile(Profile p);
    void openInRetroWrite();             // View > Interface > RetroWrite DOS looks (RetroWrite suite)
    Profile profile() const { return m_profile; }
    class SpellPanel* spellPanel() const;   // the spell check box now showing, if any

protected:
    void closeEvent(QCloseEvent* e) override;

private:
    // setup
    void buildActions();
    void buildMenus();
    void buildMenusAmber();
    void buildMenusClassic();
    void buildMenusWordPro();
    void buildLotusActions();
    void updateContextMenus();
    void rebuildContextIcons();
    void fastFormat();
    void selectStyle();
    void redefineStyle();
    void wordUnderline();
    void resizeText(bool larger);
    void indentStep(bool more);
    void wordCount();
    void generateToc();
    void outlineMove(int op);
    void setOverview(int mode);
    void cleanScreen(bool on);
    void revertToSaved();
    void pasteSpecial();
    void goTo();
    void lineSpacing();
    void showInfoBox();
    void selectUnit(int unit);
    bool eventFilter(QObject* o, QEvent* e) override;
    void buildToolbar();
    void buildClassicActions();
    void applyShortcuts();
    void newFromLayout(const QString& layout);
    void importFile();
    void exportFile();
    void searchAgain(bool backward);
    void goToLine();
    void goToPage();
    void appendToClipboard(bool cut);
    void insertCharacter();
    void readability();
    void quickFormat();
    void styleStatus();
    void styleManager();
    void indentsDialog();
    void setCaps(int mode);
    void tableMath(bool row, bool average);
    void glossaryDefine();
    void glossaryLookup();
    void previousRevision();
    void printCurrentPage();
    void applyLookTo(DocWindow* w);
    QString classicKeyName(const QString& fkey) const;
    void buildStatusBar();
    void buildStylesBox();
    void loadSettings();
    void saveSettings();

    // helpers
    DocWindow* activeDoc() const;
    DocEdit* ed() const;
    bool maybeSave(DocWindow* w);
    bool saveDoc(DocWindow* w, bool saveAs);
    void addRecent(const QString& path);
    void rebuildRecent();
    void message(const QString& t);

    // updates
    void updateStatus();
    void updateStylesBox();
    void updateWindowTitle();
    void updateActions();
    void rebuildWindowMenu();

    // commands
    void applyStyleKey(const QString& key);
    void styleDialog(bool create);
    void saveStyleSheet();
    void useStyleSheet();
    void pageLayout();
    void createFrame();
    void modifyFrame();
    void deleteFrame();
    void insertPicture();
    void createTable();
    void tableOp(int op);
    void changeCase(int mode);
    void sortParagraphs();
    void insertDate();
    void textColor();
    void clearFormatting();
    void setViewMode(int m);
    void selectMergeData();
    void insertMergeField();
    void runMerge();
    void userSetup();
    void autoSave();
    void docInfo();

    QMdiArea* m_mdi;
    QToolBar* m_icons;
    QDockWidget* m_stylesDock;
    QTreeWidget* m_styleList;
    FindDialog* m_find = nullptr;
    QTimer* m_autosave;
    QTimer* m_clockTimer;
    bool m_updating = false;
    QString m_author;
    int m_autosaveMinutes = 10;
    QStringList m_recent;
    bool m_showRuler = true;

    // status bar
    QToolButton* m_sbStyle;
    QFontComboBox* m_sbFont;
    QComboBox* m_sbSize;
    QToolButton* m_sbMode;
    QLabel* m_sbPage;
    QToolButton* m_sbRev;
    QToolButton* m_sbIns;
    QLabel* m_sbClock;

    // menus needing rebuilds
    QMenu* m_recentMenu;
    QMenu* m_windowMenu;

    // actions
    QAction *aNew, *aOpen, *aSave, *aSaveAs, *aPdf, *aPrint, *aPreview, *aDocInfo, *aClose, *aExit;
    QAction *aUndo, *aRedo, *aCut, *aCopy, *aPaste, *aSelectAll, *aFind, *aDate, *aPageBreak;
    QAction *aLayout, *aDraft, *aOutline, *aCollapse, *aShowIcons, *aShowRuler, *aShowStyles, *aShowClock;
    QAction *aBold, *aItalic, *aUnderline, *aStrike, *aSuper, *aSub, *aNormal, *aColor;
    QAction *aLeft, *aCenter, *aRight, *aJustify, *aUpper, *aLower, *aInitial;
    QAction *aStyleCreate, *aStyleModify, *aStyleSave, *aStyleUse, *aStyleReset;
    QAction *aPageLayout;
    QAction *aFrameCreate, *aFrameModify, *aFrameDelete, *aPicture;
    QAction *aTable, *aRowAbove, *aRowBelow, *aColLeft, *aColRight, *aDelRow, *aDelCol, *aMergeCells, *aSplitCells, *aShadeCells, *aDelTable;
    QAction *aTrack, *aRevNext, *aRevAccept, *aRevReject, *aRevAcceptAll, *aRevRejectAll;
    QAction *aMergeData, *aMergeField, *aMergeView, *aMergeRun;
    QAction *aSort, *aTypeover, *aUserSetup, *aBullet, *aNumber;
    QActionGroup* m_modeGroup;

    // interface profiles
    Profile m_profile = AmberProfile;
    bool m_modernKeys = false;
    QHash<QAction*, QKeySequence> m_amberKeys;
    QList<QAction*> m_styleKeyActions;
    QLabel* m_sbClassicText = nullptr;
    QLabel* m_sbClassicPage = nullptr;
    QToolButton* m_sbPrevPage = nullptr;
    QToolButton* m_sbNextPage = nullptr;
    QList<QWidget*> m_amberStatusWidgets;
    QTextBlockFormat m_rulerClip;
    bool m_hasRulerClip = false;
    QString m_lastSearch;
    QAction *aSearchFwd, *aSearchBack, *aGoLine, *aGoPage, *aAppendCut, *aAppendCopy, *aClearClip, *aCopyRuler, *aPasteRuler;
    QAction *aInsertChar, *aReadability, *aQuickFormat, *aStyleStatus, *aStyleManager, *aIndents;
    QAction *aCapsNone, *aSmallCaps, *aAllCaps, *aRowSum, *aRowAvg, *aColSum, *aColAvg, *aGlossDefine, *aGlossLookup;
    QAction *aRevPrev, *aImport, *aExport, *aPrintPage, *aNextFrame, *aShowMarks, *aNextDoc, *aDelete, *aModernKeys;
    QAction *aProfileAmber, *aProfileClassic, *aProfileWordPro;
    QAction* aRetroWrite = nullptr;
    // Lotus (Ami Pro / Word Pro) commands
    QAction *aRevert, *aPasteSpecial, *aGoTo, *aFullPage, *aFacing, *aStandardView, *aCleanScreen, *aWordUnderline;
    QAction *aFastFormat, *aRedefineStyle, *aSelectStyle, *aEnlarge, *aReduce, *aIndentMore, *aIndentLess, *aWordCount;
    QAction *aToc, *aPromote, *aDemote, *aMoveUp, *aMoveDown, *aExpand, *aContract, *aInfoBox, *aSpacing;
    QAction *aSelWord, *aSelSentence, *aSelPara, *aSelRow, *aSelCol, *aSelTable, *aCloseAll, *aTileTB;
    // spelling, thesaurus, power fields, drawing, split views (MainWindowTools.cpp)
    void buildToolActions();
    void spellCheck(int range);
    void spellWord();
    void thesaurus();
    void userDictionary();
    void insertPowerField();
    void drawing(int editPos = -1);
    void setSplit(int s);
    void setupPane(class DocEdit* e);
    void updateFieldsForOutput();
    QAction *aSpell, *aSpellSel, *aSpellWord, *aThesaurus, *aSpellAsYouType, *aProperNames, *aUserDict;
    QAction *aFieldInsert, *aFieldUpdate, *aFieldUpdateAll, *aFieldNext, *aFieldPrev, *aShowFields;
    QAction *aDrawing, *aPageSorter, *aSplitLR, *aSplitTB, *aSplitClear;
    class SpellDialog* m_spellDlg = nullptr;
    QToolBar* m_spellBar = nullptr;
    class SpellPanel* m_spellBarPanel = nullptr;
    bool m_profileApplied = false;
    QMenu *m_ctxText = nullptr, *m_ctxFrame = nullptr, *m_ctxTable = nullptr, *m_ctxOutline = nullptr;
    QToolBar* m_ctxIcons = nullptr;
    QString m_ctxIconsKey;
    class InfoBox* m_infoBox = nullptr;
    bool m_ffArmed = false;
    QTextCharFormat m_ffFormat;
    bool m_cleanScreen = false;
    QByteArray m_cleanState;
};
