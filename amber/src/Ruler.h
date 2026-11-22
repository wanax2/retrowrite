#pragma once
#include <QWidget>

class DocEdit;

// Inch ruler with draggable indent markers for the current paragraph.
class Ruler : public QWidget {
    Q_OBJECT
public:
    explicit Ruler(DocEdit* edit, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {400, m_classic ? 34 : 24}; }
    void setClassicLook(bool on);
    void setEdit(DocEdit* e);       // follow another pane of a split window   // gray two-row ruler with tab stops, DeScribe fashion

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    double textLeftX() const;   // widget x of the text column's left edge
    void paintClassic();
    DocEdit* m_edit;
    int m_drag = 0;             // 0 none, 1 left indent, 2 first-line indent
    double m_left = 0, m_first = 0;
    bool m_classic = false;
};
