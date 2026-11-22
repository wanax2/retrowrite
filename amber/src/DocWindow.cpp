#include "DocWindow.h"
#include "DocEdit.h"
#include "Ruler.h"
#include "PageOverview.h"
#include <QStackedWidget>
#include <QSplitter>
#include <QCloseEvent>
#include <QDateTime>
#include <QFileInfo>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QVBoxLayout>

DocWindow::DocWindow(QWidget* parent) : QWidget(parent) {
    m_edit = new DocEdit(this);
    m_current = m_edit;
    m_ruler = new Ruler(m_edit, this);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(m_ruler);
    m_stack = new QStackedWidget(this);
    m_overview = new PageOverview(m_edit, this);
    m_splitter = new QSplitter(this);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->addWidget(m_edit);
    m_edit->installEventFilter(this);
    m_stack->addWidget(m_splitter);
    m_stack->addWidget(m_overview);
    lay->addWidget(m_stack, 1);
    connect(m_overview, &PageOverview::positionPicked, this, [this](int pos) {
        setOverview(NoOverview);
        QTextCursor c(m_current->document());
        c.setPosition(pos);
        m_current->setTextCursor(c);
        m_current->ensureCursorVisible();
        m_current->setFocus();
    });
    meta.created = meta.revised = QDateTime::currentSecsSinceEpoch();

    // start with one styled empty paragraph
    QTextCursor c(m_edit->document());
    m_edit->applyStyleToBlock(c, m_edit->styles.bodyText(), nullptr);
    m_edit->document()->setModified(false);
    m_edit->document()->clearUndoRedoStacks();

    connect(m_edit->document(), &QTextDocument::modificationChanged, this, &DocWindow::titleChanged);
}

QString DocWindow::displayName() const {
    QString n = filePath.isEmpty() ? meta.title : QFileInfo(filePath).fileName();
    return n.isEmpty() ? QString("Untitled") : n;
}

bool DocWindow::isModified() const { return m_edit->document()->isModified(); }
void DocWindow::setModified(bool m) { m_edit->document()->setModified(m); emit titleChanged(); }
void DocWindow::setRulerVisible(bool v) {
    m_rulerWanted = v;
    m_ruler->setVisible(v && m_overviewMode == NoOverview);
}

void DocWindow::setOverview(Overview o) {
    m_overviewMode = o;
    if (o != NoOverview && m_current->viewMode() != DocEdit::Layout) m_current->setViewMode(DocEdit::Layout);
    if (o == NoOverview) {
        m_stack->setCurrentWidget(m_splitter);
        m_current->setFocus();
    } else {
        if (m_current != m_edit) m_edit->copyStateFrom(m_current);
        int page = m_current->currentPage();
        if (o == PageSorter) m_overview->setSorter(true);
        else m_overview->setFacing(o == FacingPages);
        m_stack->setCurrentWidget(m_overview);
        m_overview->showPage(page);
        m_overview->setFocus();
    }
    m_ruler->setVisible(m_rulerWanted && o == NoOverview);
    emit titleChanged();
}

bool DocWindow::load(const QString& path, QString* error) {
    bool ok = FileFormats::load(path, m_edit, meta, error);
    if (!ok) return false;
    filePath = FileFormats::isNative(path) ? path : QString();
    importPath = filePath.isEmpty() ? path : QString();
    if (filePath.isEmpty()) meta.title = QFileInfo(path).completeBaseName();
    m_edit->applyPageSetup();
    m_edit->document()->clearUndoRedoStacks();
    m_edit->document()->setModified(false);
    m_edit->moveCursor(QTextCursor::Start);
    if (m_second) m_second->copyStateFrom(m_edit);
    emit titleChanged();
    return true;
}

void DocWindow::setSplit(Split s) {
    if (s == m_split) return;
    if (m_overviewMode != NoOverview) setOverview(NoOverview);
    if (s == NoSplit) {
        if (m_current != m_edit) setCurrentPane(m_edit);
        delete m_second;
        m_second = nullptr;
        m_split = NoSplit;
        m_edit->setFocus();
        return;
    }
    m_splitter->setOrientation(s == SplitLeftRight ? Qt::Horizontal : Qt::Vertical);
    if (!m_second) {
        m_second = new DocEdit(this);
        m_second->shareDocument(m_current);
        // the main window listens to the first pane; pass the second pane's news along
        connect(m_second, &DocEdit::statusChanged, m_edit, &DocEdit::statusChanged);
        connect(m_second, &DocEdit::pagesChanged, m_edit, &DocEdit::pagesChanged);
        connect(m_second, &QTextEdit::currentCharFormatChanged, m_edit, &QTextEdit::currentCharFormatChanged);
        m_second->installEventFilter(this);
        m_splitter->addWidget(m_second);
        QTextCursor c = m_current->textCursor();
        m_second->setTextCursor(c);
        emit paneCreated(m_second);
    }
    m_split = s;
    int total = s == SplitLeftRight ? m_splitter->width() : m_splitter->height();
    m_splitter->setSizes({total / 2, total - total / 2});
    m_second->ensureCursorVisible();
}

void DocWindow::setCurrentPane(DocEdit* e) {
    if (!e || e == m_current) return;
    e->copyStateFrom(m_current);
    m_current = e;
    m_ruler->setEdit(e);
    emit currentPaneChanged();
}

bool DocWindow::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::FocusIn && (o == m_edit || (m_second && o == m_second)))
        setCurrentPane(static_cast<DocEdit*>(o));
    return QWidget::eventFilter(o, e);
}

bool DocWindow::saveTo(const QString& path, QString* error) {
    if (m_current != m_edit) m_edit->copyStateFrom(m_current);
    if (FileFormats::isNative(path)) meta.title = QFileInfo(path).completeBaseName();
    bool ok = FileFormats::save(path, m_edit, meta, error);
    if (ok && FileFormats::isNative(path)) {
        filePath = path;
        m_edit->document()->setModified(false);
    }
    emit titleChanged();
    return ok;
}

void DocWindow::closeEvent(QCloseEvent* e) {
    if (canClose && !canClose(this)) e->ignore();
    else e->accept();
}

void DocWindow::loadWelcome(int look) {
    DocEdit* ed = m_edit;
    if (look == 1) { loadClassicWelcome(); return; }
    const bool wp = look == 2;
    QTextDocument* d = ed->document();
    d->clear();
    QTextCursor c(d);
    auto para = [&](const QString& style, const QString& html, bool first = false) {
        if (!first) c.insertBlock();
        const ParaStyle* s = ed->styles.find(style);
        if (!s) s = &ed->styles.bodyText();
        ed->applyStyleToBlock(c, *s, nullptr);
        if (!html.isEmpty()) {
            // simple **bold** markup
            QStringList parts = html.split("**");
            for (int i = 0; i < parts.size(); ++i) {
                QTextCharFormat f = s->charFormat();
                if (i % 2) f.setFontWeight(QFont::Bold);
                c.insertText(parts[i], f);
            }
        }
    };
    c.beginEditBlock();
    para("Title", "Amber Pro", true);
    para("Body Single", "");
    {
        QTextCharFormat f = ed->styles.find("Body Single")->charFormat();
        f.setFontItalic(true);
        c.insertText(wp ? "A paragraph-style word processor dressed as Lotus Word Pro for OS/2."
                        : "A paragraph-style word processor in the spirit of Ami Pro for OS/2.", f);
    }
    if (wp) {
        para("Subhead", "The InfoBox does the formatting");
        para("Body Text", "Press **Alt+Enter** (or click the InfoBox SmartIcon) to open the InfoBox. It stays open while "
                          "you work and changes whatever you select: text, the page, a frame or a table cell.");
        para("Bullet", "The **Text** menu and the second row of SmartIcons change with what you are in: "
                       "click into a table or a frame and they follow you.");
        para("Bullet", "**Ctrl+Y** applies a named style; **F4** and **Shift+F4** enlarge and reduce text; "
                       "**F7** and **Shift+F7** indent and outdent.");
        para("Bullet 1", "**Ctrl+T** is Fast Format: pick up a look, then drag over other text to paint it. Esc stops.");
    } else {
        para("Subhead", "Styles do the formatting");
        para("Body Text", "Every paragraph carries a named style. Press a function key to apply one, or click the style "
                          "button at the left of the status bar. The Styles box lists each style with its key, the way the "
                          "old style sheets did.");
        para("Bullet", "**F2** Body Text, **F3** Body Single, **F4** Bullet, **F5** Bullet 1, **F6** Number List");
        para("Bullet", "**F7** Subhead, **F8** Title, **F9** Header, **F11** Footer \u2014 the same keys as Ami Pro 3.0");
        para("Bullet 1", "New styles you create take F10 and F12. Ctrl+Y picks a style from a list; Ctrl+A modifies it.");
    }
    para("Subhead", "What is new in the desktop edition");
    para("Number List", "**Printing** with print preview, headers, footers and page numbers, plus PDF export.");
    para("Number List", wp ? "**Markup edits.** Edit › Markup Edits tracks insertions and deletions; "
                             "accept or reject them one at a time or all at once. Word sees them as tracked changes."
                           : "**Revision marking.** Tools › Revision Marking tracks insertions and deletions; "
                             "accept or reject them one at a time or all at once. Word sees them as tracked changes.");
    para("Number List", "**Mail merge.** Pick a CSV data file, insert merge fields, and merge to a new document.");
    para("Number List", "**Frames** float beside the text, which wraps around them. Put pictures in them.");
    para("Number List", "**Tables** with rows, columns, merged cells and shading.");
    para("Subhead", "Saving your work");
    para("Body Text", "Amber Pro documents (.amp) keep everything. You can also open and save Word (.docx), "
                      "Markdown, HTML and plain text, export OpenDocument and PDF, and open files saved by the "
                      "browser edition of Amber Pro.");
    if (wp)
        para("Body Text", "View › Interface switches to the Ami Pro or DeScribe look; your documents open the same in all three. "
                          "Delete this text and start writing whenever you like.");
    else
        para("Body Text", "Try Style › Modify Style (Ctrl+A) to change how every Subhead looks at once. View › "
                          "Interface switches to the DeScribe or Word Pro look. Delete this text and start writing whenever you like.");

    // a frame the text flows around
    c.movePosition(QTextCursor::Start);
    c.movePosition(QTextCursor::NextBlock, QTextCursor::MoveAnchor, 3);
    QTextFrameFormat ff;
    ff.setPosition(QTextFrameFormat::FloatRight);
    ff.setWidth(QTextLength(QTextLength::FixedLength, 210));
    ff.setBorder(1);
    ff.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    ff.setBorderBrush(QColor(40, 40, 40));
    ff.setPadding(6);
    ff.setMargin(8);
    ff.setBackground(QColor(241, 234, 210));
    QTextFrame* fr = c.insertFrame(ff);
    QTextCursor fc = fr->firstCursorPosition();
    const ParaStyle* single = ed->styles.find("Body Single");
    ed->applyStyleToBlock(fc, *single, nullptr);
    QTextCharFormat bf = single->charFormat();
    bf.setFontWeight(QFont::Bold);
    fc.insertText("This is a frame.", bf);
    fc.insertBlock();
    fc.insertText(wp ? "Text wraps around it. Click into it and the Frame menu and InfoBox page appear."
                     : "Text wraps around it. Use Frame › Modify Frame Layout to move it left or right, "
                       "resize it, or change its border.", single->charFormat());
    ed->makeFrameAnchor(fr);
    c.endEditBlock();
    ed->applyPageSetup();

    meta.title = "Welcome";
    d->clearUndoRedoStacks();
    d->setModified(false);
    ed->moveCursor(QTextCursor::Start);
    emit titleChanged();
}

void DocWindow::loadClassicWelcome() {
    DocEdit* ed = m_edit;
    ed->styles = StyleSheet::scribeDefaults();
    QTextDocument* d = ed->document();
    d->clear();
    QTextCursor c(d);
    auto para = [&](const QString& style, const QString& text, bool first = false) {
        if (!first) c.insertBlock();
        const ParaStyle* s = ed->styles.find(style);
        ed->applyStyleToBlock(c, *s, nullptr);
        QStringList parts = text.split("**");
        for (int i = 0; i < parts.size(); ++i) {
            QTextCharFormat f = s->charFormat();
            if (i % 2) f.setFontWeight(QFont::Bold);
            if (!parts[i].isEmpty()) c.insertText(parts[i], f);
        }
    };
    c.beginEditBlock();
    para("Heading 1", "The classic interface", true);
    para("Document", "This is Amber Pro dressed the way the great OS/2 word processors looked: a button bar across the top, "
                     "a tree of styles in the style palette, a two-row ruler with tab stops, and a status line that tells you "
                     "the text line, font and style path.");
    para("Heading 2", "Styles form a tree");
    para("Document", "Every style is based on another. Change **Document** and every style under it follows, except where "
                     "a child sets its own value. Look at the path in the status line: \\Document\\Hanging indent.");
    para("Bulleted List", "Alt+1 through Alt+9 apply the styles that have keys; the palette shows them all.");
    para("Bulleted List", "Style \u203a Style manager creates, changes and deletes styles in the tree.");
    para("1/2 inch over", "Hanging\tA hanging indent half an inch over, for terms and their definitions.");
    para("Heading 2", "The keyboard");
    para("Document", "The classic keys are in place: Ctrl+S defines a search, Ctrl+F and Ctrl+B search forward and back, "
                     "Ctrl+Shift+B, I and U set bold, italic and underline, Alt+Backspace undoes and F3 exits. If you would "
                     "rather keep today's keys, turn on Options \u203a Modern keyboard.");
    para("Indented", "View \u203a Interface switches back to the Amber Pro look at any time. Your documents open the same in both.");
    c.endEditBlock();
    ed->applyPageSetup();
    meta.title = "Welcome";
    d->clearUndoRedoStacks();
    d->setModified(false);
    ed->moveCursor(QTextCursor::Start);
    emit titleChanged();
}
