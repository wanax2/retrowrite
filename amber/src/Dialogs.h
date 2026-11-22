#pragma once
#include <QDialog>
#include <QTextDocument>
#include <functional>
#include "Common.h"
#include "StyleSheet.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QTextFrame;
class DocEdit;
struct MergeData;

class StyleDialog : public QDialog {
    Q_OBJECT
public:
    StyleDialog(const StyleSheet& ss, const QString& current, bool create, QWidget* parent,
                const QStringList& keyLabels = {});   // keyLabels: how F2..F10 are shown (e.g. Alt+1..Alt+9)
    ParaStyle result() const;
    QString originalName() const;
    void accept() override;
private:
    void loadStyle(const ParaStyle& s);
    void updatePreview();
    const StyleSheet& m_ss;
    bool m_create;
    QLineEdit* m_name = nullptr;
    QComboBox* m_pick = nullptr;
    QComboBox *m_font, *m_align, *m_lh, *m_bullet, *m_next, *m_key, *m_lvl, *m_parent;
    QDoubleSpinBox *m_size, *m_left, *m_first, *m_sb, *m_sa;
    QCheckBox *m_bold, *m_italic, *m_underline;
    QLabel* m_preview;
    QString m_based;
};

class PageDialog : public QDialog {
    Q_OBJECT
public:
    PageDialog(const PageSetup& p, QWidget* parent);
    PageSetup result() const;
private:
    QComboBox *m_paper, *m_orient;
    QDoubleSpinBox *m_t, *m_b, *m_l, *m_r;
    QLineEdit *m_header, *m_footer;
    QCheckBox* m_first;
};

struct FrameSettings {
    int position = 2;       // 0 inline, 1 left, 2 right
    double widthIn = 2.5;
    bool border = true;
    QColor shade;           // invalid = none
    double padPt = 5;
};

class FrameDialog : public QDialog {
    Q_OBJECT
public:
    FrameDialog(const FrameSettings& s, bool create, QWidget* parent);
    FrameSettings result() const;
private:
    QComboBox *m_pos, *m_shade;
    QDoubleSpinBox *m_width, *m_pad;
    QCheckBox* m_border;
};
FrameSettings frameSettingsOf(QTextFrame* f);
void applyFrameSettings(QTextFrame* f, const FrameSettings& s);
QTextFrame* currentFloatingFrame(DocEdit* ed);

class TableDialog : public QDialog {
    Q_OBJECT
public:
    explicit TableDialog(QWidget* parent);
    int rows() const;
    int cols() const;
    bool headerRow() const;
private:
    QSpinBox *m_rows, *m_cols;
    QCheckBox* m_header;
};

class FindDialog : public QDialog {
    Q_OBJECT
public:
    FindDialog(std::function<DocEdit*()> current, QWidget* parent);
    void setFindText(const QString& t);
    QString findText() const;
    QTextDocument::FindFlags flags() const;
private:
    bool findNext(bool wrap = true);
    void replaceOne();
    void replaceAll();
    std::function<DocEdit*()> m_current;
    QLineEdit *m_find, *m_replace;
    QCheckBox *m_case, *m_words;
    QLabel* m_msg;
};

bool docInfoDialog(DocEdit* ed, QString& title, qint64 created, qint64 revised, QWidget* parent);

struct MergeOptions { int from = 0, to = -1; QString filterField, filterValue; };
bool mergeDialog(const MergeData& data, MergeOptions& opt, QWidget* parent);
void viewMergeData(const MergeData& data, QWidget* parent);
QString pickMergeField(const MergeData& data, QWidget* parent);
