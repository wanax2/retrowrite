#include "Dialogs.h"
#include "DocEdit.h"
#include "MailMerge.h"
#include <algorithm>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextTable>
#include <QVBoxLayout>

static QDoubleSpinBox* dspin(double lo, double hi, double step, int dec, const QString& suffix) {
    auto* s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setSingleStep(step);
    s->setDecimals(dec);
    s->setSuffix(suffix);
    return s;
}

static QStringList fontChoices() {
    QStringList base = {"Times New Roman", "Arial", "Courier New", "Georgia", "Verdana", "Garamond", "Book Antiqua",
                        "Century Schoolbook", "Tahoma", "Calibri", "Cambria"};
    QStringList fams = QFontDatabase::families();
    QStringList out;
    for (auto& f : base) out << f;
    for (auto& f : fams) if (!out.contains(f)) out << f;
    return out;
}

// ================================================================ StyleDialog

StyleDialog::StyleDialog(const StyleSheet& ss, const QString& current, bool create, QWidget* parent,
                         const QStringList& keyLabels)
    : QDialog(parent), m_ss(ss), m_create(create), m_based(current) {
    setWindowTitle(create ? "Create Style" : "Modify Style");
    auto* top = new QVBoxLayout(this);
    auto* head = new QFormLayout;
    if (create) {
        m_name = new QLineEdit;
        m_name->setPlaceholderText("e.g. Quote");
        head->addRow("New style name:", m_name);
        head->addRow("", new QLabel(QString("Starts from “%1”.").arg(current)));
    } else {
        m_pick = new QComboBox;
        m_pick->addItems(ss.namesByKey());
        m_pick->setCurrentText(current);
        head->addRow("Style:", m_pick);
    }
    top->addLayout(head);

    auto* row = new QHBoxLayout;
    auto* fontBox = new QGroupBox("Font");
    auto* ff = new QFormLayout(fontBox);
    m_font = new QComboBox;
    m_font->setEditable(true);
    m_font->addItems(fontChoices());
    m_size = dspin(6, 96, 0.5, 1, " pt");
    m_bold = new QCheckBox("Bold");
    m_italic = new QCheckBox("Italic");
    m_underline = new QCheckBox("Underline");
    auto* attrs = new QHBoxLayout;
    attrs->addWidget(m_bold); attrs->addWidget(m_italic); attrs->addWidget(m_underline);
    ff->addRow("Face:", m_font);
    ff->addRow("Size:", m_size);
    ff->addRow("", attrs);

    auto* spBox = new QGroupBox("Alignment and spacing");
    auto* sf = new QFormLayout(spBox);
    m_align = new QComboBox;
    m_align->addItems({"Left", "Center", "Right", "Justify"});
    m_left = dspin(0, 6, 0.05, 2, " in");
    m_first = dspin(-3, 3, 0.05, 2, " in");
    m_sb = dspin(0, 72, 1, 1, " pt");
    m_sa = dspin(0, 72, 1, 1, " pt");
    m_lh = new QComboBox;
    m_lh->addItem("Single", 1.0);
    m_lh->addItem("1.15", 1.15);
    m_lh->addItem("1½", 1.5);
    m_lh->addItem("Double", 2.0);
    sf->addRow("Alignment:", m_align);
    sf->addRow("Left indent:", m_left);
    sf->addRow("First line:", m_first);
    sf->addRow("Space above:", m_sb);
    sf->addRow("Space below:", m_sa);
    sf->addRow("Line spacing:", m_lh);
    row->addWidget(fontBox);
    row->addWidget(spBox);
    top->addLayout(row);

    auto* behBox = new QGroupBox("Behavior");
    auto* bf = new QFormLayout(behBox);
    m_bullet = new QComboBox;
    m_bullet->addItem("None", "none");
    m_bullet->addItem("• Bullet", "disc");
    m_bullet->addItem("◦ Circle", "circle");
    m_bullet->addItem("▪ Square", "square");
    m_bullet->addItem("1. Numbered", "decimal");
    m_bullet->addItem("a. Lettered", "alpha");
    m_bullet->addItem("i. Roman", "roman");
    m_next = new QComboBox;
    m_next->addItem("(same style)", "");
    for (auto& n : ss.namesByKey()) m_next->addItem(n, n);
    m_key = new QComboBox;
    m_key->addItem("None", "");
    const QStringList fk = StyleSheet::functionKeys();
    for (int i = 0; i < fk.size(); ++i) m_key->addItem(keyLabels.value(i, fk[i]), fk[i]);
    m_parent = new QComboBox;
    m_parent->addItem("(none, top of the tree)", "");
    for (auto& n : ss.namesByKey()) m_parent->addItem(ss.path(n), n);
    m_lvl = new QComboBox;
    m_lvl->addItem("Body (none)", 0);
    for (int i = 1; i <= 3; ++i) m_lvl->addItem(QString("Level %1").arg(i), i);
    bf->addRow("Based on:", m_parent);
    bf->addRow("Bullet:", m_bullet);
    bf->addRow("Next style:", m_next);
    bf->addRow("Function key:", m_key);
    bf->addRow("Outline level:", m_lvl);
    top->addWidget(behBox);

    m_preview = new QLabel;
    m_preview->setMinimumHeight(64);
    m_preview->setFrameShape(QFrame::StyledPanel);
    m_preview->setAutoFillBackground(true);
    QPalette pal = m_preview->palette();
    pal.setColor(QPalette::Window, Qt::white);
    pal.setColor(QPalette::WindowText, Qt::black);
    m_preview->setPalette(pal);
    m_preview->setWordWrap(true);
    m_preview->setContentsMargins(10, 8, 10, 8);
    top->addWidget(m_preview);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(create ? "Create" : "OK");
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    top->addWidget(bb);

    const ParaStyle* s = ss.find(current);
    ParaStyle start = s ? *s : ss.bodyText();
    if (create) { start.key = ss.freeKey(); start.next.clear(); start.parent = s ? s->name : QString(); }
    loadStyle(start);
    if (m_pick) connect(m_pick, &QComboBox::currentTextChanged, this, [this](const QString& n) {
        if (auto* s = m_ss.find(n)) loadStyle(*s);
    });
    for (auto* w : findChildren<QWidget*>()) {
        if (auto* c = qobject_cast<QComboBox*>(w)) connect(c, &QComboBox::currentTextChanged, this, &StyleDialog::updatePreview);
        if (auto* d = qobject_cast<QDoubleSpinBox*>(w)) connect(d, &QDoubleSpinBox::valueChanged, this, &StyleDialog::updatePreview);
        if (auto* k = qobject_cast<QCheckBox*>(w)) connect(k, &QCheckBox::toggled, this, &StyleDialog::updatePreview);
    }
    updatePreview();
}

void StyleDialog::loadStyle(const ParaStyle& s) {
    m_font->setCurrentText(s.font);
    m_size->setValue(s.size);
    m_bold->setChecked(s.bold);
    m_italic->setChecked(s.italic);
    m_underline->setChecked(s.underline);
    m_align->setCurrentIndex(s.align & Qt::AlignHCenter ? 1 : s.align & Qt::AlignRight ? 2 : s.align & Qt::AlignJustify ? 3 : 0);
    m_left->setValue(s.left);
    m_first->setValue(s.first);
    m_sb->setValue(s.sb);
    m_sa->setValue(s.sa);
    int li = m_lh->findData(s.lh);
    m_lh->setCurrentIndex(li < 0 ? 1 : li);
    m_bullet->setCurrentIndex(std::max(0, m_bullet->findData(s.bullet)));
    m_next->setCurrentIndex(std::max(0, m_next->findData(s.next)));
    m_key->setCurrentIndex(std::max(0, m_key->findData(s.key)));
    m_lvl->setCurrentIndex(std::max(0, m_lvl->findData(s.lvl)));
    m_parent->setCurrentIndex(std::max(0, m_parent->findData(s.parent)));
    updatePreview();
}

ParaStyle StyleDialog::result() const {
    ParaStyle s;
    if (m_create) {
        if (auto* b = m_ss.find(m_based)) s = *b;
        s.name = m_name->text().trimmed();
    } else {
        s = *m_ss.find(m_pick->currentText());
    }
    s.font = m_font->currentText();
    s.size = m_size->value();
    s.bold = m_bold->isChecked();
    s.italic = m_italic->isChecked();
    s.underline = m_underline->isChecked();
    static const Qt::Alignment al[] = {Qt::AlignLeft, Qt::AlignHCenter, Qt::AlignRight, Qt::AlignJustify};
    s.align = al[m_align->currentIndex()];
    s.left = m_left->value();
    s.first = m_first->value();
    s.sb = m_sb->value();
    s.sa = m_sa->value();
    s.lh = m_lh->currentData().toDouble();
    s.bullet = m_bullet->currentData().toString();
    s.next = m_next->currentData().toString();
    s.key = m_key->currentData().toString();
    s.lvl = m_lvl->currentData().toInt();
    QString par = m_parent->currentData().toString();
    // a style cannot be based on itself or on one of its own descendants
    if (par != s.name && !m_ss.isAncestor(s.name, par)) s.parent = par;
    return s;
}

QString StyleDialog::originalName() const { return m_create ? QString() : m_pick->currentText(); }

void StyleDialog::accept() {
    if (m_create) {
        QString n = m_name->text().trimmed();
        if (n.isEmpty()) { QMessageBox::information(this, windowTitle(), "Type a name for the new style."); return; }
        if (m_ss.find(n)) { QMessageBox::information(this, windowTitle(), "A style with that name already exists."); return; }
    }
    QDialog::accept();
}

void StyleDialog::updatePreview() {
    if (!m_preview) return;
    QString al[] = {"left", "center", "right", "justify"};
    QString bullet = m_bullet->currentData().toString();
    QString pre = bullet == "none" ? "" : bullet == "decimal" ? "1.&nbsp;&nbsp;" : bullet == "alpha" ? "a.&nbsp;&nbsp;"
                : bullet == "roman" ? "i.&nbsp;&nbsp;" : bullet == "circle" ? "◦&nbsp;&nbsp;" : bullet == "square" ? "▪&nbsp;&nbsp;" : "•&nbsp;&nbsp;";
    m_preview->setText(QString("<div style=\"font-family:'%1'; font-size:%2pt; font-weight:%3; font-style:%4; text-decoration:%5; text-align:%6\">"
                               "%7The quick brown fox jumps over the lazy dog.</div>")
                           .arg(m_font->currentText()).arg(std::min(m_size->value(), 24.0))
                           .arg(m_bold->isChecked() ? 700 : 400).arg(m_italic->isChecked() ? "italic" : "normal")
                           .arg(m_underline->isChecked() ? "underline" : "none").arg(al[m_align->currentIndex()]).arg(pre));
}

// ================================================================ PageDialog

PageDialog::PageDialog(const PageSetup& p, QWidget* parent) : QDialog(parent) {
    setWindowTitle("Modify Page Layout");
    auto* top = new QVBoxLayout(this);
    auto* paperBox = new QGroupBox("Page");
    auto* pf = new QFormLayout(paperBox);
    m_paper = new QComboBox;
    m_paper->addItems({"Letter", "Legal", "A4", "A5"});
    m_paper->setCurrentText(p.paper);
    m_orient = new QComboBox;
    m_orient->addItems({"Portrait", "Landscape"});
    m_orient->setCurrentIndex(p.landscape ? 1 : 0);
    pf->addRow("Paper:", m_paper);
    pf->addRow("Orientation:", m_orient);
    top->addWidget(paperBox);

    auto* mBox = new QGroupBox("Margins");
    auto* mf = new QFormLayout(mBox);
    m_t = dspin(0.25, 4, 0.05, 2, " in"); m_t->setValue(p.mt);
    m_b = dspin(0.25, 4, 0.05, 2, " in"); m_b->setValue(p.mb);
    m_l = dspin(0.25, 4, 0.05, 2, " in"); m_l->setValue(p.ml);
    m_r = dspin(0.25, 4, 0.05, 2, " in"); m_r->setValue(p.mr);
    mf->addRow("Top:", m_t);
    mf->addRow("Bottom:", m_b);
    mf->addRow("Left:", m_l);
    mf->addRow("Right:", m_r);
    top->addWidget(mBox);

    auto* hBox = new QGroupBox("Header and footer");
    auto* hf = new QFormLayout(hBox);
    m_header = new QLineEdit(p.header);
    m_footer = new QLineEdit(p.footer);
    m_first = new QCheckBox("Print header and footer on the first page");
    m_first->setChecked(p.firstPageHeader);
    hf->addRow("Header:", m_header);
    hf->addRow("Footer:", m_footer);
    hf->addRow("", m_first);
    hf->addRow("", new QLabel("Type # where the page number should go."));
    top->addWidget(hBox);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    top->addWidget(bb);
}

PageSetup PageDialog::result() const {
    PageSetup p;
    p.paper = m_paper->currentText();
    p.landscape = m_orient->currentIndex() == 1;
    p.mt = m_t->value(); p.mb = m_b->value(); p.ml = m_l->value(); p.mr = m_r->value();
    p.header = m_header->text();
    p.footer = m_footer->text();
    p.firstPageHeader = m_first->isChecked();
    return p;
}

// ================================================================ Frames

static const QList<QPair<QString, QColor>>& shades() {
    static QList<QPair<QString, QColor>> s = {
        {"None", QColor()}, {"Parchment", QColor(241, 234, 210)}, {"Light gray", QColor(232, 232, 232)},
        {"Pale blue", QColor(222, 232, 246)}, {"Pale yellow", QColor(252, 246, 204)}, {"Pale green", QColor(224, 240, 222)}};
    return s;
}

FrameSettings frameSettingsOf(QTextFrame* f) {
    FrameSettings s;
    QTextFrameFormat ff = f->frameFormat();
    s.position = ff.position() == QTextFrameFormat::FloatLeft ? 1 : ff.position() == QTextFrameFormat::FloatRight ? 2 : 0;
    if (ff.width().type() == QTextLength::FixedLength) s.widthIn = pxToIn(ff.width().rawValue());
    s.border = ff.border() > 0;
    if (ff.background().style() != Qt::NoBrush) s.shade = ff.background().color();
    s.padPt = pxToPt(ff.padding());
    return s;
}

void applyFrameSettings(QTextFrame* f, const FrameSettings& s) {
    QTextFrameFormat ff = f->frameFormat();
    ff.setPosition(s.position == 1 ? QTextFrameFormat::FloatLeft : s.position == 2 ? QTextFrameFormat::FloatRight : QTextFrameFormat::InFlow);
    ff.setWidth(QTextLength(QTextLength::FixedLength, inToPx(s.widthIn)));
    ff.setBorder(s.border ? 1 : 0);
    ff.setBorderStyle(s.border ? QTextFrameFormat::BorderStyle_Solid : QTextFrameFormat::BorderStyle_None);
    ff.setBorderBrush(QColor(40, 40, 40));
    if (s.shade.isValid()) ff.setBackground(s.shade); else ff.clearBackground();
    ff.setPadding(ptToPx(s.padPt));
    ff.setMargin(8);
    f->setFrameFormat(ff);
}

QTextFrame* currentFloatingFrame(DocEdit* ed) {
    QTextFrame* f = ed->textCursor().currentFrame();
    while (f && f != ed->document()->rootFrame()) {
        if (!qobject_cast<QTextTable*>(f)) return f;
        f = f->parentFrame();
    }
    return nullptr;
}

FrameDialog::FrameDialog(const FrameSettings& s, bool create, QWidget* parent) : QDialog(parent) {
    setWindowTitle(create ? "Create Frame" : "Modify Frame Layout");
    auto* top = new QVBoxLayout(this);
    auto* f = new QFormLayout;
    m_pos = new QComboBox;
    m_pos->addItems({"In line with text", "Left, text wraps on the right", "Right, text wraps on the left"});
    m_pos->setCurrentIndex(s.position);
    m_width = dspin(0.5, 7.5, 0.1, 2, " in");
    m_width->setValue(s.widthIn);
    m_border = new QCheckBox("Border lines");
    m_border->setChecked(s.border);
    m_shade = new QComboBox;
    for (auto& sh : shades()) m_shade->addItem(sh.first);
    m_shade->setCurrentIndex(0);
    for (int i = 1; i < shades().size(); ++i) if (s.shade == shades()[i].second) m_shade->setCurrentIndex(i);
    m_pad = dspin(0, 36, 1, 0, " pt");
    m_pad->setValue(s.padPt);
    f->addRow("Placement:", m_pos);
    f->addRow("Width:", m_width);
    f->addRow("", m_border);
    f->addRow("Shading:", m_shade);
    f->addRow("Inside margin:", m_pad);
    top->addLayout(f);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    top->addWidget(bb);
}

FrameSettings FrameDialog::result() const {
    FrameSettings s;
    s.position = m_pos->currentIndex();
    s.widthIn = m_width->value();
    s.border = m_border->isChecked();
    s.shade = shades()[m_shade->currentIndex()].second;
    s.padPt = m_pad->value();
    return s;
}

// ================================================================ Tables

TableDialog::TableDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("Create Table");
    auto* top = new QVBoxLayout(this);
    auto* f = new QFormLayout;
    m_cols = new QSpinBox; m_cols->setRange(1, 20); m_cols->setValue(3);
    m_rows = new QSpinBox; m_rows->setRange(1, 200); m_rows->setValue(4);
    m_header = new QCheckBox("Bold, shaded first row");
    m_header->setChecked(true);
    f->addRow("Columns:", m_cols);
    f->addRow("Rows:", m_rows);
    f->addRow("", m_header);
    top->addLayout(f);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    top->addWidget(bb);
}
int TableDialog::rows() const { return m_rows->value(); }
int TableDialog::cols() const { return m_cols->value(); }
bool TableDialog::headerRow() const { return m_header->isChecked(); }

// ================================================================ Find & Replace

FindDialog::FindDialog(std::function<DocEdit*()> current, QWidget* parent) : QDialog(parent), m_current(std::move(current)) {
    setWindowTitle("Find & Replace");
    auto* top = new QVBoxLayout(this);
    auto* f = new QFormLayout;
    m_find = new QLineEdit;
    m_replace = new QLineEdit;
    f->addRow("Find:", m_find);
    f->addRow("Replace with:", m_replace);
    top->addLayout(f);
    auto* opts = new QHBoxLayout;
    m_case = new QCheckBox("Match case");
    m_words = new QCheckBox("Whole words");
    opts->addWidget(m_case);
    opts->addWidget(m_words);
    opts->addStretch();
    top->addLayout(opts);
    m_msg = new QLabel(" ");
    top->addWidget(m_msg);
    auto* btns = new QHBoxLayout;
    auto* bFind = new QPushButton("Find Next");
    auto* bRep = new QPushButton("Replace");
    auto* bAll = new QPushButton("Replace All");
    auto* bClose = new QPushButton("Close");
    bFind->setDefault(true);
    btns->addWidget(bFind); btns->addWidget(bRep); btns->addWidget(bAll); btns->addStretch(); btns->addWidget(bClose);
    top->addLayout(btns);
    connect(bFind, &QPushButton::clicked, this, [this] { findNext(); });
    connect(bRep, &QPushButton::clicked, this, &FindDialog::replaceOne);
    connect(bAll, &QPushButton::clicked, this, &FindDialog::replaceAll);
    connect(bClose, &QPushButton::clicked, this, &QDialog::hide);
}

void FindDialog::setFindText(const QString& t) {
    if (!t.isEmpty()) m_find->setText(t);
    m_find->selectAll();
    m_find->setFocus();
    m_msg->setText(" ");
}

QString FindDialog::findText() const { return m_find->text(); }

QTextDocument::FindFlags FindDialog::flags() const {
    QTextDocument::FindFlags fl;
    if (m_case->isChecked()) fl |= QTextDocument::FindCaseSensitively;
    if (m_words->isChecked()) fl |= QTextDocument::FindWholeWords;
    return fl;
}

bool FindDialog::findNext(bool wrap) {
    DocEdit* ed = m_current();
    if (!ed || m_find->text().isEmpty()) return false;
    QTextDocument::FindFlags fl;
    if (m_case->isChecked()) fl |= QTextDocument::FindCaseSensitively;
    if (m_words->isChecked()) fl |= QTextDocument::FindWholeWords;
    QTextCursor c = ed->document()->find(m_find->text(), ed->textCursor(), fl);
    if (c.isNull() && wrap) c = ed->document()->find(m_find->text(), 0, fl);
    if (c.isNull()) { m_msg->setText("No matches."); return false; }
    ed->setTextCursor(c);
    ed->ensureCursorVisible();
    m_msg->setText("Found.");
    return true;
}

void FindDialog::replaceOne() {
    DocEdit* ed = m_current();
    if (!ed) return;
    QTextCursor c = ed->textCursor();
    Qt::CaseSensitivity cs = m_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    if (c.hasSelection() && c.selectedText().compare(m_find->text(), cs) == 0) c.insertText(m_replace->text());
    findNext();
}

void FindDialog::replaceAll() {
    DocEdit* ed = m_current();
    if (!ed || m_find->text().isEmpty()) return;
    QTextDocument::FindFlags fl;
    if (m_case->isChecked()) fl |= QTextDocument::FindCaseSensitively;
    if (m_words->isChecked()) fl |= QTextDocument::FindWholeWords;
    int n = 0;
    QTextCursor edit(ed->document());
    edit.beginEditBlock();
    QTextCursor c = ed->document()->find(m_find->text(), 0, fl);
    while (!c.isNull()) {
        c.insertText(m_replace->text());
        ++n;
        c = ed->document()->find(m_find->text(), c, fl);
    }
    edit.endEditBlock();
    m_msg->setText(QString("Replaced %1 occurrence%2.").arg(n).arg(n == 1 ? "" : "s"));
}

// ================================================================ Doc Info

bool docInfoDialog(DocEdit* ed, QString& title, qint64 created, qint64 revised, QWidget* parent) {
    QDialog d(parent);
    d.setWindowTitle("Doc Info");
    auto* top = new QVBoxLayout(&d);
    auto* f = new QFormLayout;
    auto* name = new QLineEdit(title);
    f->addRow("Description:", name);
    QString text = ed->document()->toPlainText();
    int paras = 0;
    QMap<QString, int> used;
    for (QTextBlock b = ed->document()->begin(); b.isValid(); b = b.next()) {
        if (!b.text().trimmed().isEmpty()) ++paras;
        used[b.blockFormat().stringProperty(Prop::StyleName)]++;
    }
    int chars = 0;
    for (QChar c : text) if (!c.isSpace()) ++chars;
    QLocale loc;
    f->addRow("Words:", new QLabel(loc.toString(ed->wordCount())));
    f->addRow("Characters (no spaces):", new QLabel(loc.toString(chars)));
    f->addRow("Paragraphs:", new QLabel(loc.toString(paras)));
    f->addRow("Pages:", new QLabel(loc.toString(ed->pageCount())));
    f->addRow("Revisions:", new QLabel(loc.toString(ed->revisionCount())));
    f->addRow("Created:", new QLabel(created ? loc.toString(QDateTime::fromSecsSinceEpoch(created), QLocale::ShortFormat) : "-"));
    f->addRow("Revised:", new QLabel(revised ? loc.toString(QDateTime::fromSecsSinceEpoch(revised), QLocale::ShortFormat) : "-"));
    QStringList su;
    for (auto it = used.begin(); it != used.end(); ++it) if (!it.key().isEmpty()) su << QString("%1 (%2)").arg(it.key()).arg(it.value());
    auto* sl = new QLabel(su.join(", "));
    sl->setWordWrap(true);
    f->addRow("Styles in use:", sl);
    top->addLayout(f);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    top->addWidget(bb);
    if (d.exec() != QDialog::Accepted) return false;
    QString t = name->text().trimmed();
    if (t.isEmpty() || t == title) return false;
    title = t;
    return true;
}

// ================================================================ Merge

bool mergeDialog(const MergeData& data, MergeOptions& opt, QWidget* parent) {
    QDialog d(parent);
    d.setWindowTitle("Merge");
    auto* top = new QVBoxLayout(&d);
    top->addWidget(new QLabel(QString("Data file: %1 records, %2 fields.").arg(data.rows.size()).arg(data.headers.size())));
    auto* all = new QRadioButton("All records");
    auto* range = new QRadioButton("Records");
    all->setChecked(true);
    auto* from = new QSpinBox; from->setRange(1, std::max(1, int(data.rows.size()))); from->setValue(1);
    auto* to = new QSpinBox; to->setRange(1, std::max(1, int(data.rows.size()))); to->setValue(int(data.rows.size()));
    auto* rl = new QHBoxLayout;
    rl->addWidget(range); rl->addWidget(from); rl->addWidget(new QLabel("to")); rl->addWidget(to); rl->addStretch();
    top->addWidget(all);
    top->addLayout(rl);
    auto* useFilter = new QCheckBox("Only records where");
    auto* field = new QComboBox; field->addItems(data.headers);
    auto* value = new QLineEdit; value->setPlaceholderText("value");
    auto* fl = new QHBoxLayout;
    fl->addWidget(useFilter); fl->addWidget(field); fl->addWidget(new QLabel("equals")); fl->addWidget(value);
    top->addLayout(fl);
    top->addWidget(new QLabel("The merged letters open in a new window, one per page, ready to print or save."));
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText("Merge");
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    top->addWidget(bb);
    if (d.exec() != QDialog::Accepted) return false;
    opt.from = all->isChecked() ? 0 : from->value() - 1;
    opt.to = all->isChecked() ? int(data.rows.size()) - 1 : to->value() - 1;
    if (useFilter->isChecked()) { opt.filterField = field->currentText(); opt.filterValue = value->text(); }
    return true;
}

void viewMergeData(const MergeData& data, QWidget* parent) {
    QDialog d(parent);
    d.setWindowTitle("Merge Data: " + data.path);
    d.resize(720, 420);
    auto* top = new QVBoxLayout(&d);
    auto* t = new QTableWidget(int(data.rows.size()), int(data.headers.size()));
    t->setHorizontalHeaderLabels(data.headers);
    for (int r = 0; r < data.rows.size(); ++r)
        for (int c = 0; c < data.headers.size(); ++c) t->setItem(r, c, new QTableWidgetItem(data.rows[r].value(c)));
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->horizontalHeader()->setStretchLastSection(true);
    top->addWidget(t);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Close);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    top->addWidget(bb);
    d.exec();
}

QString pickMergeField(const MergeData& data, QWidget* parent) {
    QDialog d(parent);
    d.setWindowTitle("Insert Merge Field");
    auto* top = new QVBoxLayout(&d);
    auto* list = new QListWidget;
    list->addItems(data.headers);
    if (list->count()) list->setCurrentRow(0);
    top->addWidget(list);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText("Insert");
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    QObject::connect(list, &QListWidget::itemDoubleClicked, &d, &QDialog::accept);
    top->addWidget(bb);
    if (d.exec() != QDialog::Accepted || !list->currentItem()) return {};
    return list->currentItem()->text();
}
