#pragma once
#include <QTextEdit>
#include <QTextBlock>
#include <QTextFrame>
#include "Common.h"
#include "StyleSheet.h"

// The editing surface: paginated page view, paragraph styles, revision marking, merge fields.
class DocHighlighter;

class DocEdit : public QTextEdit {
    Q_OBJECT
public:
    enum ViewMode { Layout, Draft, Outline };

    explicit DocEdit(QWidget* parent = nullptr);

    StyleSheet styles;
    PageSetup page;

    // ---- view ----
    void setViewMode(ViewMode m);
    ViewMode viewMode() const { return m_mode; }
    void setCollapsed(bool c);
    bool collapsed() const { return m_collapsed; }
    void applyPageSetup();
    int pageCount() const;
    int currentPage() const;
    int pageOf(int pos) const;      // page a document position falls on (Layout mode)
    double pageOriginX() const;     // x of the page's left edge, in this widget's coordinates
    double textWidthPx() const;     // width of the page (layout) or viewport (draft)
    double leftMarginPx() const;
    double rightMarginPx() const;

    // ---- styles ----
    QString currentStyleName() const;
    const ParaStyle* currentStyle() const;
    void applyStyle(const QString& name);
    void applyStyleToBlock(QTextCursor bc, const ParaStyle& ns, const ParaStyle* old);
    void restyleAll(const ParaStyle& before, const ParaStyle& after);
    void assignMissingStyles();     // tag unstyled blocks as Body Text (keeps their look)
    void restyleUnstyled();         // apply Body Text to unstyled blocks (after plain imports)
    void setBlockIndents(double leftPx, double firstPx);
    void blockIndents(double& leftPx, double& firstPx) const;
    void setAlignment(Qt::Alignment a);

    // ---- revision marking ----
    bool tracking() const { return m_tracking; }
    void setTracking(bool on);
    QString author = "Author";
    int revisionCount() const;
    bool selectNextRevision();
    void resolveSelection(bool accept);
    void resolveAll(bool accept);

    // ---- merge fields ----
    void insertMergeField(const QString& name);
    QStringList mergeFieldsUsed() const;

    // ---- spelling and fields ----
    void setSpellCheck(bool on);          // red squiggles under unknown words
    bool spellCheck() const;
    void setShowFields(bool on);          // shade power fields
    bool showFields() const;
    void recheckSpelling();               // after the dictionary changed

    // ---- split views: a second pane on the same document ----
    void shareDocument(DocEdit* primary);
    void copyStateFrom(const DocEdit* other);   // styles, page, revision marking, look

    // ---- misc ----
    int wordCount() const;
    void insertPageBreak();
    void makeFrameAnchor(QTextFrame* f);   // shrink the empty paragraph Qt keeps before a frame

    // ---- look & navigation (used by the interface profiles) ----
    void setLook(const QColor& desk, bool marginBox);
    QColor desk() const { return m_desk; }
    void setShowMarks(bool on);
    bool showMarks() const;
    int lineNumber() const;            // 1-based line of the cursor, counting wrapped lines
    bool goToLine(int line);
    bool goToPage(int page);
    bool nextFrame();
    QTextBlockFormat rulerStyle() const;               // indents, spacing, alignment, tabs of this paragraph
    void applyRulerStyle(const QTextBlockFormat& f);   // to every selected paragraph

    struct Piece { int a, b; QTextCharFormat f; };
    QList<Piece> pieces(int start, int end) const;
    static QTextCharFormat cleanFormat(QTextCharFormat f);

signals:
    void statusChanged();
    void pagesChanged(int pages);
    void viewChanged();
    void drawingActivated(int pos);     // double-click on a drawing

protected:
    void keyPressEvent(QKeyEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void scrollContentsBy(int dx, int dy) override;
    void insertFromMimeData(const QMimeData* source) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    bool viewportEvent(QEvent* e) override;

private:
    void ensurePageSize();
    void updateMargins();
    void markDelete(int start, int end);
    void restyleChars(const QTextBlock& b, const ParaStyle& ns, const ParaStyle* old);
    QTextCharFormat insFormat(const QTextCharFormat& base) const;
    void applyVisibility();

    ViewMode m_mode = Layout;
    bool m_collapsed = false;
    bool m_tracking = false;
    bool m_inPageFix = false;
    QColor m_desk = QColor(111, 127, 140);
    bool m_marginBox = false;
    DocHighlighter* m_hl = nullptr;
    void connectDocument();
};
