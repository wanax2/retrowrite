#pragma once
#include <QDialog>
#include <functional>

class DocEdit;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QListWidget;
class QStackedWidget;
class QTabWidget;
class QToolButton;

// Word Pro's InfoBox: a floating, tabbed properties box that changes the selection as you click.
class InfoBox : public QDialog {
    Q_OBJECT
public:
    InfoBox(std::function<DocEdit*()> current, QWidget* parent);
    void refresh();                      // reload from the cursor
    void showFor(int what);              // 0 text, 1 page, 2 frame, 3 table cell

signals:
    void createStyleRequested();
    void manageStylesRequested();
    void pageChanged();

private:
    void buildText(QTabWidget* t);
    void buildPage(QWidget* w);
    void buildFrame(QWidget* w);
    void buildCell(QWidget* w);
    void applyChar(const std::function<void(class QTextCharFormat&)>& f);
    void applyBlock(const std::function<void(class QTextBlockFormat&)>& f);
    void applyPage();
    void applyFrame();

    std::function<DocEdit*()> m_current;
    bool m_loading = false;
    QComboBox* m_what;
    QStackedWidget* m_pages;
    // text
    QListWidget* m_fontList;
    QListWidget* m_sizeList;
    QCheckBox *m_bold, *m_italic, *m_underline, *m_strike, *m_super, *m_sub, *m_smallCaps, *m_allCaps;
    QComboBox* m_color;
    QToolButton* m_alignBtn[4];
    QDoubleSpinBox *m_indAll, *m_indFirst, *m_indRight, *m_spAbove, *m_spBelow;
    QComboBox* m_lineSp;
    QListWidget* m_bullets;
    QListWidget* m_styles;
    // page
    QComboBox *m_paper, *m_orient;
    QDoubleSpinBox *m_mt, *m_mb, *m_ml, *m_mr;
    QLineEdit *m_header, *m_footer;
    // frame
    QComboBox *m_framePos, *m_frameShade;
    QDoubleSpinBox* m_frameWidth;
    QCheckBox* m_frameBorder;
    // cell
    QComboBox* m_cellShade;
};
