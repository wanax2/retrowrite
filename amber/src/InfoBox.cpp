#include "InfoBox.h"
#include "Dialogs.h"
#include "DocEdit.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

namespace {
QDoubleSpinBox* spin(double lo, double hi, double step, const QString& suffix) {
    auto* s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setSingleStep(step);
    s->setDecimals(2);
    s->setSuffix(suffix);
    s->setKeyboardTracking(false);
    return s;
}
const QList<QPair<QString, QColor>> kColors = {
    {"Black", Qt::black}, {"Dark red", QColor(160, 0, 0)}, {"Red", QColor(220, 0, 0)}, {"Orange", QColor(230, 120, 0)},
    {"Dark green", QColor(0, 110, 0)}, {"Teal", QColor(0, 128, 128)}, {"Blue", QColor(0, 0, 200)}, {"Navy", QColor(0, 0, 110)},
    {"Purple", QColor(120, 0, 140)}, {"Gray", QColor(110, 110, 110)}};
const QList<QPair<QString, QColor>> kShades = {
    {"None", QColor()}, {"Parchment", QColor(241, 234, 210)}, {"Light gray", QColor(232, 232, 232)},
    {"Pale blue", QColor(222, 232, 246)}, {"Pale yellow", QColor(252, 246, 204)}, {"Pale green", QColor(224, 240, 222)}};
}

InfoBox::InfoBox(std::function<DocEdit*()> current, QWidget* parent)
    : QDialog(parent, Qt::Tool), m_current(std::move(current)) {
    setWindowTitle("Properties");
    auto* top = new QVBoxLayout(this);
    top->setContentsMargins(6, 6, 6, 6);
    auto* head = new QHBoxLayout;
    head->addWidget(new QLabel("Properties for:"));
    m_what = new QComboBox;
    m_what->addItems({"Text", "Page", "Frame", "Table cell"});
    head->addWidget(m_what, 1);
    top->addLayout(head);
    m_pages = new QStackedWidget;
    top->addWidget(m_pages);

    auto* textTabs = new QTabWidget;
    textTabs->setDocumentMode(true);
    buildText(textTabs);
    m_pages->addWidget(textTabs);
    auto* pageW = new QWidget; buildPage(pageW); m_pages->addWidget(pageW);
    auto* frameW = new QWidget; buildFrame(frameW); m_pages->addWidget(frameW);
    auto* cellW = new QWidget; buildCell(cellW); m_pages->addWidget(cellW);
    connect(m_what, &QComboBox::currentIndexChanged, this, [this](int i) { m_pages->setCurrentIndex(i); refresh(); });
    resize(330, 360);
}

void InfoBox::showFor(int what) {
    m_what->setCurrentIndex(what);
    show();
    raise();
    refresh();
}

// ------------------------------------------------------------------ text tabs

void InfoBox::buildText(QTabWidget* tabs) {
    // Font, attribute and color
    auto* f = new QWidget;
    auto* g = new QGridLayout(f);
    m_fontList = new QListWidget;
    QStringList fams = {"Times New Roman", "Arial", "Courier New", "Georgia", "Verdana", "Garamond", "Book Antiqua", "Tahoma"};
    for (auto& fam : QFontDatabase::families()) if (!fams.contains(fam)) fams << fam;
    m_fontList->addItems(fams);
    m_sizeList = new QListWidget;
    for (int s : {8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 48, 72}) m_sizeList->addItem(QString::number(s));
    m_sizeList->setMaximumWidth(56);
    g->addWidget(new QLabel("Font name"), 0, 0);
    g->addWidget(new QLabel("Size"), 0, 1);
    g->addWidget(m_fontList, 1, 0);
    g->addWidget(m_sizeList, 1, 1);
    auto* attrs = new QGridLayout;
    m_bold = new QCheckBox("Bold"); m_italic = new QCheckBox("Italic"); m_underline = new QCheckBox("Underline");
    m_strike = new QCheckBox("Strikethrough"); m_super = new QCheckBox("Superscript"); m_sub = new QCheckBox("Subscript");
    m_smallCaps = new QCheckBox("Small caps"); m_allCaps = new QCheckBox("Upper case");
    QList<QCheckBox*> boxes = {m_bold, m_italic, m_underline, m_strike, m_super, m_sub, m_smallCaps, m_allCaps};
    for (int i = 0; i < boxes.size(); ++i) attrs->addWidget(boxes[i], i / 2, i % 2);
    g->addLayout(attrs, 2, 0, 1, 2);
    m_color = new QComboBox;
    for (auto& c : kColors) {
        QPixmap pm(12, 12);
        pm.fill(c.second);
        m_color->addItem(QIcon(pm), c.first);
    }
    auto* cl = new QHBoxLayout;
    cl->addWidget(new QLabel("Text color"));
    cl->addWidget(m_color, 1);
    g->addLayout(cl, 3, 0, 1, 2);
    tabs->addTab(f, "Font");

    connect(m_fontList, &QListWidget::currentTextChanged, this, [this](const QString& fam) {
        if (!m_loading && !fam.isEmpty()) applyChar([&](QTextCharFormat& c) { c.setFontFamilies(QStringList{fam}); });
    });
    connect(m_sizeList, &QListWidget::currentTextChanged, this, [this](const QString& s) {
        if (!m_loading && !s.isEmpty()) applyChar([&](QTextCharFormat& c) { c.setFontPointSize(s.toDouble()); });
    });
    auto hook = [this](QCheckBox* b, std::function<void(QTextCharFormat&, bool)> set) {
        connect(b, &QCheckBox::toggled, this, [this, set](bool on) { if (!m_loading) applyChar([&](QTextCharFormat& c) { set(c, on); }); });
    };
    hook(m_bold, [](QTextCharFormat& c, bool on) { c.setFontWeight(on ? QFont::Bold : QFont::Normal); });
    hook(m_italic, [](QTextCharFormat& c, bool on) { c.setFontItalic(on); });
    hook(m_underline, [](QTextCharFormat& c, bool on) { c.setFontUnderline(on); });
    hook(m_strike, [](QTextCharFormat& c, bool on) { c.setFontStrikeOut(on); });
    hook(m_super, [this](QTextCharFormat& c, bool on) { c.setVerticalAlignment(on ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignNormal); m_loading = true; m_sub->setChecked(false); m_loading = false; });
    hook(m_sub, [this](QTextCharFormat& c, bool on) { c.setVerticalAlignment(on ? QTextCharFormat::AlignSubScript : QTextCharFormat::AlignNormal); m_loading = true; m_super->setChecked(false); m_loading = false; });
    hook(m_smallCaps, [this](QTextCharFormat& c, bool on) { c.setFontCapitalization(on ? QFont::SmallCaps : QFont::MixedCase); m_loading = true; m_allCaps->setChecked(false); m_loading = false; });
    hook(m_allCaps, [this](QTextCharFormat& c, bool on) { c.setFontCapitalization(on ? QFont::AllUppercase : QFont::MixedCase); m_loading = true; m_smallCaps->setChecked(false); m_loading = false; });
    connect(m_color, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (!m_loading && i >= 0) applyChar([&](QTextCharFormat& c) { c.setForeground(kColors[i].second); });
    });

    // Alignment, indent, spacing
    auto* a = new QWidget;
    auto* af = new QFormLayout(a);
    auto* ab = new QHBoxLayout;
    const char* names[] = {"Left", "Center", "Right", "Full"};
    auto* grp = new QButtonGroup(this);
    for (int i = 0; i < 4; ++i) {
        m_alignBtn[i] = new QToolButton;
        m_alignBtn[i]->setText(names[i]);
        m_alignBtn[i]->setCheckable(true);
        grp->addButton(m_alignBtn[i], i);
        ab->addWidget(m_alignBtn[i]);
    }
    af->addRow("Alignment:", ab);
    connect(grp, &QButtonGroup::idClicked, this, [this](int i) {
        static const Qt::Alignment al[] = {Qt::AlignLeft, Qt::AlignHCenter, Qt::AlignRight, Qt::AlignJustify};
        applyBlock([&](QTextBlockFormat& b) { b.setAlignment(al[i]); });
    });
    m_indAll = spin(0, 6, 0.05, " in");
    m_indFirst = spin(-3, 3, 0.05, " in");
    m_indRight = spin(0, 6, 0.05, " in");
    af->addRow("Indent all:", m_indAll);
    af->addRow("First line:", m_indFirst);
    af->addRow("From right:", m_indRight);
    m_lineSp = new QComboBox;
    m_lineSp->addItem("Single", 100.0);
    m_lineSp->addItem("1.15", 115.0);
    m_lineSp->addItem("1½", 150.0);
    m_lineSp->addItem("Double", 200.0);
    af->addRow("Line spacing:", m_lineSp);
    m_spAbove = spin(0, 72, 1, " pt");
    m_spBelow = spin(0, 72, 1, " pt");
    af->addRow("Above paragraph:", m_spAbove);
    af->addRow("Below paragraph:", m_spBelow);
    tabs->addTab(a, "Alignment");
    connect(m_indAll, &QDoubleSpinBox::valueChanged, this, [this] {
        if (m_loading) return;
        if (DocEdit* e = m_current()) e->setBlockIndents(inToPx(m_indAll->value()), inToPx(m_indFirst->value()));
    });
    connect(m_indFirst, &QDoubleSpinBox::valueChanged, this, [this] {
        if (m_loading) return;
        if (DocEdit* e = m_current()) e->setBlockIndents(inToPx(m_indAll->value()), inToPx(m_indFirst->value()));
    });
    connect(m_indRight, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (!m_loading) applyBlock([&](QTextBlockFormat& b) { b.setRightMargin(inToPx(v)); });
    });
    connect(m_lineSp, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_loading) applyBlock([&](QTextBlockFormat& b) { b.setLineHeight(m_lineSp->currentData().toDouble(), QTextBlockFormat::ProportionalHeight); });
    });
    connect(m_spAbove, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (!m_loading) applyBlock([&](QTextBlockFormat& b) { b.setTopMargin(ptToPx(v)); });
    });
    connect(m_spBelow, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (!m_loading) applyBlock([&](QTextBlockFormat& b) { b.setBottomMargin(ptToPx(v)); });
    });

    // Bullets & numbers
    auto* bl = new QWidget;
    auto* bv = new QVBoxLayout(bl);
    m_bullets = new QListWidget;
    const QList<QPair<QString, int>> kinds = {{"None", 0}, {"•  Bullet", int(QTextListFormat::ListDisc)},
        {"◦  Circle", int(QTextListFormat::ListCircle)}, {"▪  Square", int(QTextListFormat::ListSquare)},
        {"1.  Numbers", int(QTextListFormat::ListDecimal)}, {"a.  Letters", int(QTextListFormat::ListLowerAlpha)},
        {"A.  Capitals", int(QTextListFormat::ListUpperAlpha)}, {"i.  Roman", int(QTextListFormat::ListLowerRoman)}};
    for (auto& k : kinds) {
        auto* it = new QListWidgetItem(k.first);
        it->setData(Qt::UserRole, k.second);
        m_bullets->addItem(it);
    }
    bv->addWidget(new QLabel("Bullets and numbers for the selected paragraphs:"));
    bv->addWidget(m_bullets);
    tabs->addTab(bl, "Bullets");
    connect(m_bullets, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
        DocEdit* e = m_current();
        if (!e) return;
        int st = it->data(Qt::UserRole).toInt();
        QTextCursor c = e->textCursor();
        c.beginEditBlock();
        if (st == 0) {
            for (QTextBlock b = e->document()->findBlock(c.selectionStart()); b.isValid(); b = b.next()) {
                if (QTextList* l = b.textList()) l->remove(b);
                QTextBlockFormat f; f.setIndent(0);
                QTextCursor(b).mergeBlockFormat(f);
                if (b.position() + b.length() > c.selectionEnd()) break;
            }
        } else {
            QTextListFormat lf;
            lf.setStyle(QTextListFormat::Style(st));
            lf.setIndent(c.currentList() ? c.currentList()->format().indent() : 1);
            if (c.currentList()) c.currentList()->setFormat(lf);
            else c.createList(lf);
        }
        c.endEditBlock();
    });

    // Named styles
    auto* sw = new QWidget;
    auto* sv = new QVBoxLayout(sw);
    m_styles = new QListWidget;
    sv->addWidget(new QLabel("Click a style to apply it:"));
    sv->addWidget(m_styles);
    auto* sb = new QHBoxLayout;
    auto* create = new QPushButton("Create...");
    auto* redefine = new QPushButton("Redefine");
    auto* manage = new QPushButton("Manage...");
    sb->addWidget(create);
    sb->addWidget(redefine);
    sb->addWidget(manage);
    sv->addLayout(sb);
    tabs->addTab(sw, "Styles");
    connect(m_styles, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
        if (DocEdit* e = m_current()) { e->applyStyle(it->text()); refresh(); }
    });
    connect(create, &QPushButton::clicked, this, &InfoBox::createStyleRequested);
    connect(manage, &QPushButton::clicked, this, &InfoBox::manageStylesRequested);
    connect(redefine, &QPushButton::clicked, this, [this] {
        DocEdit* e = m_current();
        if (!e || !e->currentStyle()) return;
        // the paragraph's current look becomes the style's definition
        ParaStyle before = *e->currentStyle(), after = before;
        QTextCharFormat cf = e->textCursor().charFormat();
        QTextBlockFormat bf = e->textCursor().blockFormat();
        QString fam = cf.fontFamilies().toStringList().value(0);
        if (!fam.isEmpty()) after.font = fam;
        if (cf.fontPointSize() > 0) after.size = cf.fontPointSize();
        after.bold = cf.fontWeight() >= QFont::DemiBold;
        after.italic = cf.fontItalic();
        after.underline = cf.fontUnderline();
        after.align = bf.alignment() & Qt::AlignHorizontal_Mask;
        if (!after.isList()) { after.left = pxToIn(bf.leftMargin()); after.first = pxToIn(bf.textIndent()); }
        after.sb = pxToPt(bf.topMargin());
        after.sa = pxToPt(bf.bottomMargin());
        if (bf.lineHeightType() == QTextBlockFormat::ProportionalHeight) after.lh = bf.lineHeight() / 100.0;
        for (const auto& pr : e->styles.modify(before, after)) e->restyleAll(pr.first, pr.second);
        refresh();
    });
}

// ------------------------------------------------------------------ page, frame, cell

void InfoBox::buildPage(QWidget* w) {
    auto* f = new QFormLayout(w);
    m_paper = new QComboBox; m_paper->addItems({"Letter", "Legal", "A4", "A5"});
    m_orient = new QComboBox; m_orient->addItems({"Portrait", "Landscape"});
    m_mt = spin(0.25, 4, 0.05, " in"); m_mb = spin(0.25, 4, 0.05, " in");
    m_ml = spin(0.25, 4, 0.05, " in"); m_mr = spin(0.25, 4, 0.05, " in");
    m_header = new QLineEdit; m_footer = new QLineEdit;
    f->addRow("Paper:", m_paper);
    f->addRow("Orientation:", m_orient);
    f->addRow("Top margin:", m_mt);
    f->addRow("Bottom margin:", m_mb);
    f->addRow("Left margin:", m_ml);
    f->addRow("Right margin:", m_mr);
    f->addRow("Header:", m_header);
    f->addRow("Footer:", m_footer);
    f->addRow("", new QLabel("Type # for the page number."));
    for (QComboBox* c : {m_paper, m_orient}) connect(c, &QComboBox::currentIndexChanged, this, &InfoBox::applyPage);
    for (QDoubleSpinBox* s : {m_mt, m_mb, m_ml, m_mr}) connect(s, &QDoubleSpinBox::valueChanged, this, &InfoBox::applyPage);
    for (QLineEdit* l : {m_header, m_footer}) connect(l, &QLineEdit::editingFinished, this, &InfoBox::applyPage);
}

void InfoBox::applyPage() {
    DocEdit* e = m_current();
    if (m_loading || !e) return;
    PageSetup& p = e->page;
    p.paper = m_paper->currentText();
    p.landscape = m_orient->currentIndex() == 1;
    p.mt = m_mt->value(); p.mb = m_mb->value(); p.ml = m_ml->value(); p.mr = m_mr->value();
    p.header = m_header->text();
    p.footer = m_footer->text();
    e->applyPageSetup();
    e->document()->setModified(true);
    emit pageChanged();
}

void InfoBox::buildFrame(QWidget* w) {
    auto* f = new QFormLayout(w);
    m_framePos = new QComboBox;
    m_framePos->addItems({"In line with text", "Left, text wraps on the right", "Right, text wraps on the left"});
    m_frameWidth = spin(0.5, 7.5, 0.1, " in");
    m_frameBorder = new QCheckBox("Lines around frame");
    m_frameShade = new QComboBox;
    for (auto& s : kShades) m_frameShade->addItem(s.first);
    f->addRow("Placement:", m_framePos);
    f->addRow("Width:", m_frameWidth);
    f->addRow("", m_frameBorder);
    f->addRow("Background:", m_frameShade);
    connect(m_framePos, &QComboBox::currentIndexChanged, this, &InfoBox::applyFrame);
    connect(m_frameShade, &QComboBox::currentIndexChanged, this, &InfoBox::applyFrame);
    connect(m_frameWidth, &QDoubleSpinBox::valueChanged, this, &InfoBox::applyFrame);
    connect(m_frameBorder, &QCheckBox::toggled, this, &InfoBox::applyFrame);
}

void InfoBox::applyFrame() {
    DocEdit* e = m_current();
    if (m_loading || !e) return;
    QTextFrame* fr = currentFloatingFrame(e);
    if (!fr) return;
    FrameSettings s = frameSettingsOf(fr);
    s.position = m_framePos->currentIndex();
    s.widthIn = m_frameWidth->value();
    s.border = m_frameBorder->isChecked();
    s.shade = kShades[m_frameShade->currentIndex()].second;
    applyFrameSettings(fr, s);
    e->document()->setModified(true);
}

void InfoBox::buildCell(QWidget* w) {
    auto* f = new QFormLayout(w);
    m_cellShade = new QComboBox;
    for (auto& s : kShades) m_cellShade->addItem(s.first);
    f->addRow("Cell background:", m_cellShade);
    f->addRow("", new QLabel("Applies to the selected cells."));
    connect(m_cellShade, &QComboBox::currentIndexChanged, this, [this](int i) {
        DocEdit* e = m_current();
        if (m_loading || !e) return;
        QTextCursor c = e->textCursor();
        QTextTable* t = c.currentTable();
        if (!t) return;
        int r0, nr = 1, c0, nc = 1;
        QTextTableCell cell = t->cellAt(c);
        r0 = cell.row(); c0 = cell.column();
        if (c.hasComplexSelection()) c.selectedTableCells(&r0, &nr, &c0, &nc);
        for (int r = r0; r < r0 + nr; ++r)
            for (int k = c0; k < c0 + nc; ++k) {
                QTextTableCell tc = t->cellAt(r, k);
                QTextTableCellFormat cf = tc.format().toTableCellFormat();
                if (kShades[i].second.isValid()) cf.setBackground(kShades[i].second); else cf.clearBackground();
                tc.setFormat(cf);
            }
    });
}

// ------------------------------------------------------------------ apply & refresh

void InfoBox::applyChar(const std::function<void(QTextCharFormat&)>& f) {
    DocEdit* e = m_current();
    if (!e) return;
    QTextCharFormat c;
    f(c);
    e->mergeCurrentCharFormat(c);
}

void InfoBox::applyBlock(const std::function<void(QTextBlockFormat&)>& f) {
    DocEdit* e = m_current();
    if (!e) return;
    QTextBlockFormat b;
    f(b);
    QTextCursor c = e->textCursor();
    c.mergeBlockFormat(b);
}

void InfoBox::refresh() {
    DocEdit* e = m_current();
    if (!e || !isVisible()) return;
    m_loading = true;
    const int what = m_what->currentIndex();
    QTextCursor c = e->textCursor();
    if (what == 0) {
        QTextCharFormat cf = e->currentCharFormat();
        QString fam = cf.fontFamilies().toStringList().value(0);
        if (fam.isEmpty()) fam = e->document()->defaultFont().family();
        auto items = m_fontList->findItems(fam, Qt::MatchExactly);
        if (!items.isEmpty()) { m_fontList->setCurrentItem(items.first()); m_fontList->scrollToItem(items.first()); }
        double pt = cf.fontPointSize() > 0 ? cf.fontPointSize() : e->document()->defaultFont().pointSizeF();
        auto sizes = m_sizeList->findItems(QString::number(pt), Qt::MatchExactly);
        if (!sizes.isEmpty()) m_sizeList->setCurrentItem(sizes.first()); else m_sizeList->clearSelection();
        m_bold->setChecked(cf.fontWeight() >= QFont::DemiBold);
        m_italic->setChecked(cf.fontItalic());
        m_underline->setChecked(cf.fontUnderline() && !cf.hasProperty(Prop::RevType));
        m_strike->setChecked(cf.fontStrikeOut() && !cf.hasProperty(Prop::RevType));
        m_super->setChecked(cf.verticalAlignment() == QTextCharFormat::AlignSuperScript);
        m_sub->setChecked(cf.verticalAlignment() == QTextCharFormat::AlignSubScript);
        m_smallCaps->setChecked(cf.fontCapitalization() == QFont::SmallCaps);
        m_allCaps->setChecked(cf.fontCapitalization() == QFont::AllUppercase);
        QColor fg = cf.foreground().style() == Qt::NoBrush ? QColor(Qt::black) : cf.foreground().color();
        int ci = 0;
        for (int i = 0; i < kColors.size(); ++i) if (kColors[i].second == fg) ci = i;
        m_color->setCurrentIndex(ci);
        QTextBlockFormat bf = c.blockFormat();
        Qt::Alignment al = bf.alignment() & Qt::AlignHorizontal_Mask;
        int ai = al & Qt::AlignHCenter ? 1 : al & Qt::AlignRight ? 2 : al & Qt::AlignJustify ? 3 : 0;
        for (int i = 0; i < 4; ++i) m_alignBtn[i]->setChecked(i == ai);
        double left, first;
        e->blockIndents(left, first);
        m_indAll->setValue(pxToIn(left));
        m_indFirst->setValue(pxToIn(first));
        m_indRight->setValue(pxToIn(bf.rightMargin()));
        double lh = bf.lineHeightType() == QTextBlockFormat::ProportionalHeight ? bf.lineHeight() : 100.0;
        int li = m_lineSp->findData(lh);
        m_lineSp->setCurrentIndex(li < 0 ? 0 : li);
        m_spAbove->setValue(pxToPt(bf.topMargin()));
        m_spBelow->setValue(pxToPt(bf.bottomMargin()));
        int ls = c.currentList() ? int(c.currentList()->format().style()) : 0;
        for (int i = 0; i < m_bullets->count(); ++i)
            if (m_bullets->item(i)->data(Qt::UserRole).toInt() == ls) m_bullets->setCurrentRow(i);
        m_styles->clear();
        m_styles->addItems(e->styles.namesByKey());
        auto cur = m_styles->findItems(e->currentStyleName(), Qt::MatchExactly);
        if (!cur.isEmpty()) m_styles->setCurrentItem(cur.first());
        setWindowTitle(QString("Properties for: Text — %1").arg(e->currentStyleName()));
    } else if (what == 1) {
        const PageSetup& p = e->page;
        m_paper->setCurrentText(p.paper);
        m_orient->setCurrentIndex(p.landscape ? 1 : 0);
        m_mt->setValue(p.mt); m_mb->setValue(p.mb); m_ml->setValue(p.ml); m_mr->setValue(p.mr);
        m_header->setText(p.header);
        m_footer->setText(p.footer);
        setWindowTitle("Properties for: Page");
    } else if (what == 2) {
        QTextFrame* fr = currentFloatingFrame(e);
        m_pages->widget(2)->setEnabled(fr != nullptr);
        if (fr) {
            FrameSettings s = frameSettingsOf(fr);
            m_framePos->setCurrentIndex(s.position);
            m_frameWidth->setValue(s.widthIn);
            m_frameBorder->setChecked(s.border);
            int si = 0;
            for (int i = 1; i < kShades.size(); ++i) if (kShades[i].second == s.shade) si = i;
            m_frameShade->setCurrentIndex(si);
        }
        setWindowTitle(fr ? "Properties for: Frame" : "Properties for: Frame (put the cursor in a frame)");
    } else {
        QTextTable* t = c.currentTable();
        m_pages->widget(3)->setEnabled(t != nullptr);
        if (t) {
            QBrush bg = t->cellAt(c).format().background();
            int si = 0;
            for (int i = 1; i < kShades.size(); ++i) if (bg.style() != Qt::NoBrush && kShades[i].second == bg.color()) si = i;
            m_cellShade->setCurrentIndex(si);
        }
        setWindowTitle(t ? "Properties for: Table cell" : "Properties for: Table cell (put the cursor in a table)");
    }
    m_loading = false;
}
