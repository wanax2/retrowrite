// Spelling, thesaurus, power fields, drawings and split views.
#include "MainWindow.h"
#include "Common.h"
#include "Dialogs.h"
#include "DocEdit.h"
#include "DocWindow.h"
#include "Drawing.h"
#include "Fields.h"
#include "Speller.h"
#include "Spelling.h"
#include <QAction>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>
#include <QTextDocument>
#include <QTextFrame>
#include <QToolBar>
#include <QUuid>
#include <functional>

static QAction* tact(QObject* parent, const QString& text, std::function<void()> fn) {
    auto* a = new QAction(text, parent);
    QObject::connect(a, &QAction::triggered, parent, [fn] { fn(); });
    return a;
}

void MainWindow::buildToolActions() {
    aSpell = tact(this, "&Spell Check...", [this] { spellCheck(SpellPanel::WholeDocument); });
    aSpellSel = tact(this, "Spell s&election", [this] { spellCheck(SpellPanel::Selection); });
    aSpellWord = tact(this, "Spell &word", [this] { spellWord(); });
    aThesaurus = tact(this, "&Thesaurus...", [this] { thesaurus(); });
    aUserDict = tact(this, "&User Dictionary...", [this] { userDictionary(); });
    aSpellAsYouType = tact(this, "Check Spelling as You &Type", [this] {
        bool on = aSpellAsYouType->isChecked();
        QSettings().setValue("spellAsYouType", on);
        for (QMdiSubWindow* sw : m_mdi->subWindowList())
            if (auto* w = qobject_cast<DocWindow*>(sw->widget())) w->primary()->setSpellCheck(on);
        if (on && !Speller::instance().isLoaded()) { aSpellAsYouType->setChecked(false); Spelling::ensureLoaded(this); }
    });
    aSpellAsYouType->setCheckable(true);
    aSpellAsYouType->setChecked(QSettings().value("spellAsYouType", true).toBool());
    aProperNames = tact(this, "&Proper names", [this] {
        Speller::instance().checkProperNames = aProperNames->isChecked();
        QSettings().setValue("spellProperNames", aProperNames->isChecked());
        for (QMdiSubWindow* sw : m_mdi->subWindowList())
            if (auto* w = qobject_cast<DocWindow*>(sw->widget())) w->primary()->recheckSpelling();
    });
    aProperNames->setCheckable(true);
    aProperNames->setChecked(QSettings().value("spellProperNames", true).toBool());
    Speller::instance().checkProperNames = aProperNames->isChecked();

    aFieldInsert = tact(this, "&Insert...", [this] { insertPowerField(); });
    aFieldUpdate = tact(this, "&Update", [this] {
        if (activeDoc() && !Fields::updateAtCursor(activeDoc())) message("Put the cursor in a power field to update it");
    });
    aFieldUpdateAll = tact(this, "Update &All", [this] {
        if (!activeDoc()) return;
        int n = Fields::updateAll(activeDoc());
        message(n ? QString("%1 power field%2 updated").arg(n).arg(n == 1 ? "" : "s") : QString("This document has no power fields"));
    });
    aFieldNext = tact(this, "&Next Field", [this] { if (ed() && !Fields::goTo(ed(), true)) message("This document has no power fields"); });
    aFieldPrev = tact(this, "&Prev Field", [this] { if (ed() && !Fields::goTo(ed(), false)) message("This document has no power fields"); });
    aShowFields = tact(this, "Show Power F&ields", [this] {
        bool on = aShowFields->isChecked();
        QSettings().setValue("showPowerFields", on);
        for (QMdiSubWindow* sw : m_mdi->subWindowList())
            if (auto* w = qobject_cast<DocWindow*>(sw->widget())) w->primary()->setShowFields(on);
    });
    aShowFields->setCheckable(true);
    aShowFields->setChecked(QSettings().value("showPowerFields", true).toBool());

    aDrawing = tact(this, "&Drawing...", [this] { drawing(); });
    aSpell->setProperty("iconId", "spell");
    aThesaurus->setProperty("iconId", "thesaurus");
    aDrawing->setProperty("iconId", "draw");
    aPageSorter = tact(this, "&Page Sorter", [this] {
        setOverview(aPageSorter->isChecked() ? DocWindow::PageSorter : DocWindow::NoOverview);
    });
    aPageSorter->setCheckable(true);
    aSplitLR = tact(this, "Split Left-&Right", [this] { setSplit(DocWindow::SplitLeftRight); });
    aSplitTB = tact(this, "Split Top-&Bottom", [this] { setSplit(DocWindow::SplitTopBottom); });
    aSplitClear = tact(this, "&Clear All Splits", [this] { setSplit(DocWindow::NoSplit); });
}

// ================================================================ spelling

SpellPanel* MainWindow::spellPanel() const {
    if (m_spellBar && m_spellBar->isVisible()) return m_spellBarPanel;
    if (m_spellDlg && m_spellDlg->isVisible()) return m_spellDlg->panel();
    return nullptr;
}

void MainWindow::spellCheck(int range) {
    DocEdit* e = ed();
    if (!e || !Spelling::ensureLoaded(this)) return;
    auto r = SpellPanel::Range(range);
    if (r == SpellPanel::Selection && !e->textCursor().hasSelection()) r = SpellPanel::WholeDocument;
    if (m_profile == WordProProfile) {
        if (m_spellDlg) m_spellDlg->hide();
        if (!m_spellBar) {
            // Word Pro checks spelling in a bar under the SmartIcons, not in a dialog
            m_spellBar = new QToolBar("Spell Check", this);
            m_spellBar->setObjectName("SpellBar");
            m_spellBar->setMovable(false);
            m_spellBarPanel = new SpellPanel([this] { return ed(); }, true, m_spellBar);
            m_spellBar->addWidget(m_spellBarPanel);
            addToolBarBreak(Qt::TopToolBarArea);
            addToolBar(Qt::TopToolBarArea, m_spellBar);
            connect(m_spellBarPanel, &SpellPanel::closeRequested, m_spellBar, &QWidget::hide);
            connect(m_spellBarPanel, &SpellPanel::finished, this, [this](const QString& m) { message(m); });
        }
        m_spellBar->show();
        m_spellBarPanel->start(r);
    } else {
        if (m_spellBar) m_spellBar->hide();
        if (!m_spellDlg) {
            m_spellDlg = new SpellDialog([this] { return ed(); }, this);
            connect(m_spellDlg->panel(), &SpellPanel::finished, this, [this](const QString& m) { message(m); });
        }
        m_spellDlg->show();
        m_spellDlg->raise();
        m_spellDlg->panel()->start(r);
    }
}

void MainWindow::spellWord() {
    DocEdit* e = ed();
    if (!e || !Spelling::ensureLoaded(this)) return;
    QTextCursor w = Spelling::wordAt(e->document(), e->textCursor().position());
    if (w.isNull()) { message("Put the cursor in a word to check it"); return; }
    if (Speller::instance().check(w.selectedText())) {
        message(QString("\"%1\" is spelled correctly").arg(w.selectedText()));
        return;
    }
    e->setTextCursor(w);
    spellCheck(SpellPanel::Selection);
}

void MainWindow::thesaurus() {
    DocEdit* e = ed();
    if (!e) return;
    if (!Thesaurus::instance().load()) {
        QMessageBox::warning(this, "Thesaurus", "The thesaurus file (th_en_US.amt) was not found in the dict folder next to Amber Pro.");
        return;
    }
    Spelling::ensureLoaded(nullptr);   // lets the thesaurus find "running" under "run"
    ThesaurusDialog d(e, this);
    d.exec();
}

void MainWindow::userDictionary() {
    Spelling::ensureLoaded(this);
    UserDictionaryDialog d(this);
    connect(&d, &UserDictionaryDialog::languageChanged, this, [this] {
        for (QMdiSubWindow* sw : m_mdi->subWindowList())
            if (auto* w = qobject_cast<DocWindow*>(sw->widget())) w->primary()->recheckSpelling();
    });
    d.exec();
    for (QMdiSubWindow* sw : m_mdi->subWindowList())
        if (auto* w = qobject_cast<DocWindow*>(sw->widget())) w->primary()->recheckSpelling();
}

void MainWindow::setupPane(DocEdit* e) {
    e->installEventFilter(this);
    e->viewport()->installEventFilter(this);
    connect(e, &DocEdit::drawingActivated, this, [this](int pos) { drawing(pos); }, Qt::UniqueConnection);
}

// ================================================================ power fields

void MainWindow::insertPowerField() {
    DocWindow* w = activeDoc();
    if (!w) return;
    QDialog d(this);
    d.setWindowTitle("Insert Power Field");
    auto* g = new QGridLayout(&d);
    auto* lf = new QLabel("&Fields:");
    g->addWidget(lf, 0, 0);
    auto* list = new QListWidget;
    lf->setBuddy(list);
    list->setMinimumSize(170, 230);
    const QList<Fields::Def> cat = Fields::catalog();
    for (const Fields::Def& f : cat) list->addItem(f.name);
    g->addWidget(list, 1, 0, 3, 1);
    g->addWidget(new QLabel("Description:"), 0, 1);
    auto* help = new QLabel;
    help->setWordWrap(true);
    help->setMinimumWidth(260);
    help->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    g->addWidget(help, 1, 1);
    auto* lc = new QLabel("Field to &insert:");
    g->addWidget(lc, 2, 1, Qt::AlignBottom);
    auto* code = new QLineEdit;
    lc->setBuddy(code);
    g->addWidget(code, 3, 1, Qt::AlignTop);
    auto* result = new QLabel;
    g->addWidget(result, 4, 0, 1, 2);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    g->addWidget(bb, 5, 0, 1, 2);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(list, &QListWidget::currentRowChanged, &d, [&](int i) {
        if (i < 0) return;
        help->setText(cat[i].help);
        code->setText(cat[i].example);
    });
    connect(code, &QLineEdit::textChanged, &d, [&](const QString& c) {
        result->setText("Result now: " + Fields::evaluate(c, w, w->edit()->textCursor().position()));
    });
    connect(list, &QListWidget::itemDoubleClicked, &d, &QDialog::accept);
    list->setCurrentRow(0);
    if (d.exec() != QDialog::Accepted || code->text().trimmed().isEmpty()) return;
    Fields::insert(w, code->text());
}

void MainWindow::updateFieldsForOutput() {
    if (DocWindow* w = activeDoc()) if (!Fields::runs(w->edit()->document()).isEmpty()) Fields::updateAll(w);
}

// ================================================================ drawing

void MainWindow::drawing(int editPos) {
    DocEdit* e = ed();
    if (!e) return;
    QTextDocument* doc = e->document();
    auto drawingAt = [doc](int pos, QTextImageFormat* out) {
        if (pos < 0 || pos >= doc->characterCount() - 1) return false;
        QTextCursor n(doc);
        n.setPosition(pos);
        n.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        QTextCharFormat f = n.charFormat();
        if (!f.isImageFormat() || f.stringProperty(Prop::DrawData).isEmpty()) return false;
        *out = f.toImageFormat();
        return true;
    };
    QTextImageFormat old;
    int pos = -1;
    if (editPos >= 0 && drawingAt(editPos, &old)) pos = editPos;
    else {
        QTextCursor c = e->textCursor();
        for (int p : {c.selectionStart(), c.position() - 1, c.position()})
            if (drawingAt(p, &old)) { pos = p; break; }
        if (pos < 0) {
            // anywhere in a frame that holds a drawing
            if (QTextFrame* f = currentFloatingFrame(e))
                for (int p = f->firstPosition(); p < f->lastPosition(); ++p)
                    if (drawingAt(p, &old)) { pos = p; break; }
        }
    }
    DrawingDialog d(pos >= 0 ? old.stringProperty(Prop::DrawData) : QString(), this);
    if (d.exec() != QDialog::Accepted) return;
    if (d.shapeCount() == 0 && pos < 0) return;

    QImage img = d.image(2.0);
    QString name = "drawing-" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    doc->addResource(QTextDocument::ImageResource, QUrl(name), img);
    QSizeF in = d.canvasInches();
    QTextImageFormat imf;
    imf.setName(name);
    imf.setWidth(inToPx(in.width()));
    imf.setHeight(inToPx(in.height()));
    imf.setProperty(Prop::DrawData, d.json());

    QTextCursor c(doc);
    c.beginEditBlock();
    if (pos >= 0) {
        c.setPosition(pos);
        c.setPosition(pos + 1, QTextCursor::KeepAnchor);
        c.setCharFormat(imf);
        // let the frame grow or shrink with the drawing
        QTextFrame* f = c.currentFrame();
        if (f && f != doc->rootFrame() && !c.currentTable()) {
            FrameSettings fs = frameSettingsOf(f);
            fs.widthIn = in.width() + pxToIn(2 * ptToPx(fs.padPt)) + 0.05;
            applyFrameSettings(f, fs);
        }
    } else {
        c = e->textCursor();
        c.clearSelection();
        if (!c.currentTable()) c.movePosition(QTextCursor::StartOfBlock);
        FrameSettings fs;
        fs.border = false;
        fs.padPt = 2;
        fs.widthIn = in.width() + pxToIn(2 * ptToPx(fs.padPt)) + 0.05;
        QTextFrame* frame = c.insertFrame(QTextFrameFormat());
        applyFrameSettings(frame, fs);
        e->makeFrameAnchor(frame);
        c = frame->firstCursorPosition();
        e->applyStyleToBlock(c, *e->styles.find(e->styles.roleStyle("single")), nullptr);
        c.insertImage(imf);
    }
    c.endEditBlock();
    e->viewport()->update();
}

// ================================================================ split views

void MainWindow::setSplit(int s) {
    DocWindow* w = activeDoc();
    if (!w) return;
    w->setSplit(DocWindow::Split(s));
    updateStatus();
}
