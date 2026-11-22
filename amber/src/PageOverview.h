#pragma once
#include <QAbstractScrollArea>

class DocEdit;

// Ami Pro's Full Page and Facing Pages views: whole pages scaled to fit the window.
// Clicking a spot returns to the editor with the cursor there.
// Word Pro's Page Sorter: small pages in rows; double-click one to go there, drag one to move it.
class PageOverview : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit PageOverview(DocEdit* edit, QWidget* parent = nullptr);
    void setFacing(bool facing);
    bool facing() const { return m_facing; }
    void setSorter(bool on);
    bool sorter() const { return m_sorter; }
    int pageStart(int page) const;        // document position where a page (0-based) begins
    bool movePage(int from, int to);      // 0-based; to = the page it should end up before (or pageCount)
    int selectedPage() const { return m_selected; }
    void showPage(int page);   // scroll so this page (1-based) is in view

signals:
    void positionPicked(int docPosition);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    void relayout();
    double scale() const;
    QRectF pageRect(int i) const;   // in content coordinates
    int pageAt(QPointF contentPt, bool between = false) const;
    DocEdit* m_edit;
    bool m_facing = false;
    bool m_sorter = false;
    int m_selected = -1;
    int m_pressed = -1;
    int m_dropBefore = -1;
    QPointF m_pressAt;
    bool m_dragging = false;
};
