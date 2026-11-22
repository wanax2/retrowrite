#include "DocEdit.h"
#include "Speller.h"
#include "Spelling.h"
#include <QToolTip>
#include <QHelpEvent>
#include <algorithm>
#include <QAbstractTextDocumentLayout>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QTextLayout>
#include <functional>
#include <QRegularExpression>

static const QColor kInsColor(25, 70, 175);
static const QColor kDelColor(185, 30, 30);

DocEdit::DocEdit(QWidget* parent) : QTextEdit(parent) {
    styles = StyleSheet::defaults();
    setAcceptRichText(true);
    setFrameShape(QFrame::NoFrame);
    setAutoFillBackground(true);
    QPalette pal = palette();
    pal.setColor(QPalette::Window, m_desk);
    pal.setColor(QPalette::Base, Qt::white);
    pal.setColor(QPalette::Text, Qt::black);
    setPalette(pal);
    setBackgroundRole(QPalette::Window);
    viewport()->setAutoFillBackground(false);

    QTextDocument* d = document();
    d->setIndentWidth(24);
    QFont f("Times New Roman");
    f.setPointSizeF(12);
    d->setDefaultFont(f);
    d->setUndoRedoEnabled(true);

    // a scroll bar that comes and goes makes QTextEdit lay the document out again without pages;
    // keeping it on stops two panes on one document from fighting over the page size
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    connect(this, &QTextEdit::cursorPositionChanged, this, &DocEdit::statusChanged);
    connectDocument();
    m_hl = new DocHighlighter(d);
    applyPageSetup();
}

void DocEdit::connectDocument() {
    QTextDocument* d = document();
    connect(d->documentLayout(), &QAbstractTextDocumentLayout::pageCountChanged, this, [this](int n) {
        emit pagesChanged(n);
        viewport()->update();
    });
    connect(d, &QTextDocument::contentsChanged, this, &DocEdit::statusChanged);
}

// ------------------------------------------------------------------ spelling, fields, split panes

void DocEdit::setSpellCheck(bool on) {
    if (on && !Speller::instance().isLoaded() && !Spelling::ensureLoaded(nullptr)) on = false;
    m_hl->setSpelling(on);
}
bool DocEdit::spellCheck() const { return m_hl->spelling(); }
void DocEdit::setShowFields(bool on) { m_hl->setShowFields(on); }
bool DocEdit::showFields() const { return m_hl->showFields(); }
void DocEdit::recheckSpelling() { if (m_hl->spelling()) m_hl->rehighlight(); }

void DocEdit::shareDocument(DocEdit* primary) {
    delete m_hl;                       // the primary's highlighter already draws on the shared document
    m_hl = primary->m_hl;
    setDocument(primary->document());
    connectDocument();
    copyStateFrom(primary);
}

void DocEdit::copyStateFrom(const DocEdit* o) {
    styles = o->styles;
    page = o->page;
    author = o->author;
    m_tracking = o->m_tracking;
    if (o->m_mode != m_mode) setViewMode(o->m_mode);
    setLook(o->m_desk, o->m_marginBox);
    viewport()->update();
}

void DocEdit::mouseDoubleClickEvent(QMouseEvent* e) {
    QTextCursor c = cursorForPosition(e->pos());
    for (int pos : {c.position(), c.position() - 1}) {
        if (pos < 0) continue;
        QTextCursor n(document());
        n.setPosition(pos);
        n.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        QTextCharFormat f = n.charFormat();
        if (f.isImageFormat() && !f.stringProperty(Prop::DrawData).isEmpty()) {
            emit drawingActivated(pos);
            return;
        }
    }
    QTextEdit::mouseDoubleClickEvent(e);
}

bool DocEdit::viewportEvent(QEvent* e) {
    if (e->type() == QEvent::ToolTip) {
        auto* he = static_cast<QHelpEvent*>(e);
        QTextCursor c = cursorForPosition(he->pos());
        QTextCursor n = c;
        n.movePosition(QTextCursor::NextCharacter);
        QString code = n.charFormat().stringProperty(Prop::FieldCode);
        if (code.isEmpty()) code = c.charFormat().stringProperty(Prop::FieldCode);
        if (!code.isEmpty()) {
            QToolTip::showText(he->globalPos(), "Power field: " + code, this);
            return true;
        }
        QToolTip::hideText();
        e->ignore();
        return true;
    }
    return QTextEdit::viewportEvent(e);
}

// ------------------------------------------------------------------ view

void DocEdit::applyPageSetup() {
    QTextFrame* root = document()->rootFrame();
    QTextFrameFormat ff = root->frameFormat();
    if (m_mode == Layout) {
        ff.setTopMargin(inToPx(page.mt));
        ff.setBottomMargin(inToPx(page.mb));
        ff.setLeftMargin(inToPx(page.ml));
        ff.setRightMargin(inToPx(page.mr));
        root->setFrameFormat(ff);
        setLineWrapMode(QTextEdit::FixedPixelWidth);
        setLineWrapColumnOrWidth(int(page.widthPx()));
    } else {
        ff.setTopMargin(24);
        ff.setBottomMargin(24);
        ff.setLeftMargin(m_mode == Outline ? 64 : 40);
        ff.setRightMargin(40);
        root->setFrameFormat(ff);
        setLineWrapMode(QTextEdit::WidgetWidth);
    }
    ensurePageSize();
    updateMargins();
    viewport()->update();
}

void DocEdit::ensurePageSize() {
    if (m_inPageFix) return;
    m_inPageFix = true;
    // QTextDocument::clear()/setHtml() reset the root frame, so re-assert the page margins
    QTextFrame* root = document()->rootFrame();
    QTextFrameFormat ff = root->frameFormat();
    double want[4] = {m_mode == Layout ? inToPx(page.mt) : 24, m_mode == Layout ? inToPx(page.mb) : 24,
                      m_mode == Layout ? inToPx(page.ml) : (m_mode == Outline ? 64.0 : 40.0), m_mode == Layout ? inToPx(page.mr) : 40};
    if (!qFuzzyCompare(ff.topMargin(), want[0]) || !qFuzzyCompare(ff.bottomMargin(), want[1]) ||
        !qFuzzyCompare(ff.leftMargin(), want[2]) || !qFuzzyCompare(ff.rightMargin(), want[3])) {
        ff.setTopMargin(want[0]);
        ff.setBottomMargin(want[1]);
        ff.setLeftMargin(want[2]);
        ff.setRightMargin(want[3]);
        root->setFrameFormat(ff);
    }
    if (m_mode == Layout) {
        QSizeF size(page.widthPx(), page.heightPx());
        if (document()->pageSize() != size) document()->setPageSize(size);
    }
    m_inPageFix = false;
}

void DocEdit::makeFrameAnchor(QTextFrame* f) {
    QTextBlock b = document()->findBlock(f->firstPosition() - 1);
    if (!b.isValid() || b.length() > 1) return;
    QTextCursor c(b);
    QTextBlockFormat bf;
    bf.setLineHeight(1, QTextBlockFormat::FixedHeight);
    bf.setTopMargin(0);
    bf.setBottomMargin(0);
    c.mergeBlockFormat(bf);
    QTextCharFormat cf = c.blockCharFormat();
    cf.setFontPointSize(1);
    c.setBlockCharFormat(cf);
}

void DocEdit::updateMargins() {
    if (m_mode != Layout) { setViewportMargins(0, 0, 0, 0); return; }
    int sb = verticalScrollBar()->isVisible() ? verticalScrollBar()->width() : 0;
    int avail = width() - 2 * frameWidth() - sb;
    int pw = int(page.widthPx()) + 1;
    int left = std::max(0, (avail - pw) / 2);
    int right = std::max(0, avail - pw - left);
    QMargins cur = viewportMargins();
    if (cur.left() != left || cur.right() != right) setViewportMargins(left, 0, right, 0);
}

void DocEdit::resizeEvent(QResizeEvent* e) {
    QTextEdit::resizeEvent(e);
    updateMargins();
    ensurePageSize();
}

void DocEdit::showEvent(QShowEvent* e) {
    QTextEdit::showEvent(e);
    ensurePageSize();
    updateMargins();
}

void DocEdit::scrollContentsBy(int dx, int dy) {
    QTextEdit::scrollContentsBy(dx, dy);
    viewport()->update();
    emit viewChanged();
}

void DocEdit::setViewMode(ViewMode m) {
    m_mode = m;
    if (m == Layout) {
        applyPageSetup();
    } else {
        document()->setPageSize(QSizeF(viewport()->width(), -1));
        applyPageSetup();
    }
    applyVisibility();
    emit viewChanged();
    emit statusChanged();
}

void DocEdit::setCollapsed(bool c) {
    m_collapsed = c;
    applyVisibility();
}

void DocEdit::applyVisibility() {
    bool hide = (m_mode == Outline && m_collapsed);
    QTextDocument* d = document();
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) {
        QTextCursor bc(b);
        bool inTable = bc.currentTable() != nullptr;
        bool inFrame = bc.currentFrame() != d->rootFrame();   // frames would show as empty boxes
        bool vis = !hide || inTable || inFrame || b.blockFormat().headingLevel() > 0;
        if (b.isVisible() != vis) b.setVisible(vis);
    }
    d->markContentsDirty(0, d->characterCount());
    viewport()->update();
}

int DocEdit::pageCount() const {
    return m_mode == Layout ? std::max(1, document()->pageCount()) : 1;
}

int DocEdit::currentPage() const {
    if (m_mode != Layout) return 1;
    double y = cursorRect().center().y() + verticalScrollBar()->value();
    return std::clamp(int(y / page.heightPx()) + 1, 1, pageCount());
}

int DocEdit::pageOf(int pos) const {
    if (m_mode != Layout) return 1;
    QTextCursor c(document());
    c.setPosition(std::clamp(pos, 0, document()->characterCount() - 1));
    double y = cursorRect(c).center().y() + verticalScrollBar()->value();
    return std::clamp(int(y / page.heightPx()) + 1, 1, pageCount());
}

double DocEdit::pageOriginX() const {
    return viewport()->geometry().x() - horizontalScrollBar()->value();
}
double DocEdit::textWidthPx() const {
    return m_mode == Layout ? page.widthPx() : viewport()->width();
}
double DocEdit::leftMarginPx() const { return document()->rootFrame()->frameFormat().leftMargin(); }
double DocEdit::rightMarginPx() const { return document()->rootFrame()->frameFormat().rightMargin(); }

void DocEdit::paintEvent(QPaintEvent* e) {
    ensurePageSize();
    const int dx = horizontalScrollBar()->value(), dy = verticalScrollBar()->value();
    const double pw = page.widthPx(), ph = page.heightPx();
    {
        QPainter p(viewport());
        if (m_mode == Layout) {
            p.fillRect(e->rect(), m_desk);
            int n = pageCount();
            for (int i = 0; i < n; ++i) {
                QRectF r(-dx, i * ph - dy, pw, ph);
                if (r.intersects(e->rect())) p.fillRect(r, Qt::white);
            }
        } else {
            p.fillRect(e->rect(), Qt::white);
        }
    }
    QTextEdit::paintEvent(e);

    QPainter p(viewport());
    if (m_mode == Layout) {
        int n = pageCount();
        QFont hf("Times New Roman");
        hf.setPointSizeF(10);
        p.setFont(hf);
        QFont small("Consolas");
        small.setStyleHint(QFont::Monospace);
        small.setPointSizeF(7.5);
        for (int i = 0; i < n; ++i) {
            double top = i * ph - dy;
            if (top > e->rect().bottom() + 10 || top + ph < e->rect().top() - 10) continue;
            if (i > 0) {
                p.fillRect(QRectF(-dx - 1, top - 6, pw + 2, 12), m_desk);
                p.save();
                p.setFont(small);
                p.setPen(QColor(230, 236, 240));
                p.drawText(QRectF(-dx, top - 6, pw, 12), Qt::AlignRight | Qt::AlignVCenter, QString("page %1").arg(i + 1));
                p.restore();
            }
            if (m_marginBox) {
                p.save();
                p.setPen(QPen(QColor(220, 0, 0), 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(QRectF(-dx + inToPx(page.ml) - 4, top + inToPx(page.mt) - 4,
                                  pw - inToPx(page.ml + page.mr) + 8, ph - inToPx(page.mt + page.mb) + 8));
                p.restore();
            }
            bool show = i > 0 || page.firstPageHeader;
            p.setPen(QColor(70, 70, 70));
            auto fill = [&](QString s) { return s.replace('#', QString::number(i + 1)); };
            if (show && !page.header.isEmpty()) {
                QRectF r(-dx + inToPx(page.ml), top + inToPx(page.mt) / 2 - 10, pw - inToPx(page.ml + page.mr), 20);
                p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter, fill(page.header));
            }
            if (show && !page.footer.isEmpty()) {
                QRectF r(-dx + inToPx(page.ml), top + ph - inToPx(page.mb) / 2 - 10, pw - inToPx(page.ml + page.mr), 20);
                p.drawText(r, Qt::AlignHCenter | Qt::AlignVCenter, fill(page.footer));
            }
        }
        // thin shadow on the right edge
        p.fillRect(QRectF(-dx + pw, 0, 3, viewport()->height()), QColor(0, 0, 0, 0));
    } else if (m_mode == Outline) {
        QAbstractTextDocumentLayout* lay = document()->documentLayout();
        QFont mf("Consolas");
        mf.setStyleHint(QFont::Monospace);
        mf.setPointSizeF(8);
        mf.setBold(true);
        p.setFont(mf);
        for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
            if (!b.isVisible()) continue;
            int lvl = b.blockFormat().headingLevel();
            QRectF r = lay->blockBoundingRect(b).translated(-dx, -dy);
            if (r.bottom() < 0 || r.top() > viewport()->height()) continue;
            if (lvl > 0) {
                QRectF box(10 + (lvl - 1) * 12, r.top() + 4, 13, 13);
                p.fillRect(box, QColor(31, 58, 122));
                p.setPen(Qt::white);
                p.drawText(box, Qt::AlignCenter, m_collapsed ? "+" : "-");
            } else {
                p.setPen(QColor(150, 150, 150));
                p.drawText(QRectF(14, r.top() + 2, 30, 14), Qt::AlignLeft, ".");
            }
        }
    }
}

// ------------------------------------------------------------------ styles

QString DocEdit::currentStyleName() const {
    QString n = textCursor().blockFormat().stringProperty(Prop::StyleName);
    return n.isEmpty() ? styles.roleStyle("body") : n;
}

const ParaStyle* DocEdit::currentStyle() const { return styles.find(currentStyleName()); }

void DocEdit::restyleChars(const QTextBlock& b, const ParaStyle& ns, const ParaStyle* old) {
    QTextCursor c(document());
    for (auto it = b.begin(); !it.atEnd(); ++it) {
        QTextFragment fr = it.fragment();
        if (!fr.isValid()) continue;
        QTextCharFormat f = fr.charFormat();
        if (f.isImageFormat()) continue;
        QTextCharFormat m;
        QString fam = f.fontFamilies().toStringList().value(0);
        if (!old || fam.isEmpty() || fam == old->font) m.setFontFamilies(QStringList{ns.font});
        double sz = f.fontPointSize();
        if (!old || sz <= 0 || qFuzzyCompare(sz, old->size)) m.setFontPointSize(ns.size);
        bool isBold = f.fontWeight() >= QFont::DemiBold;
        if (!old || isBold == old->bold) m.setFontWeight(ns.bold ? QFont::Bold : QFont::Normal);
        if (!old || f.fontItalic() == old->italic) m.setFontItalic(ns.italic);
        int rev = f.intProperty(Prop::RevType);
        if (rev == RevNone) {
            if (!old || f.fontUnderline() == old->underline) m.setFontUnderline(ns.underline);
            QColor fg = f.foreground().style() == Qt::NoBrush ? QColor(Qt::black) : f.foreground().color();
            if (!old || fg == old->color) m.setForeground(ns.color);
        }
        c.setPosition(fr.position());
        c.setPosition(fr.position() + fr.length(), QTextCursor::KeepAnchor);
        c.mergeCharFormat(m);
    }
}

void DocEdit::applyStyleToBlock(QTextCursor bc, const ParaStyle& ns, const ParaStyle* old) {
    QTextBlock b = bc.block();
    QTextBlockFormat cur = b.blockFormat();
    QTextBlockFormat bf = ns.blockFormat();
    bf.setPageBreakPolicy(cur.pageBreakPolicy());
    bc.setBlockFormat(bf);
    b = bc.block();
    if (b.textList()) b.textList()->remove(b);
    if (ns.isList()) {
        QTextBlock prev = b.previous(), nxt = b.next();
        QTextList* pl = prev.isValid() ? prev.textList() : nullptr;
        QTextList* nl = nxt.isValid() ? nxt.textList() : nullptr;
        if (pl && pl->format().stringProperty(Prop::StyleName) == ns.name) pl->add(b);
        else if (nl && nl->format().stringProperty(Prop::StyleName) == ns.name) nl->add(b);
        else bc.createList(ns.listFormat());
    }
    restyleChars(bc.block(), ns, old);
    QTextCharFormat bcf = ns.charFormat();
    bc.setBlockCharFormat(bcf);
}

void DocEdit::applyStyle(const QString& name) {
    const ParaStyle* ns = styles.find(name);
    if (!ns) return;
    ParaStyle target = *ns;
    QTextCursor c = textCursor();
    int s = c.selectionStart(), e = c.selectionEnd();
    QTextCursor w(document());
    w.beginEditBlock();
    QTextBlock b = document()->findBlock(s);
    while (b.isValid()) {
        const ParaStyle* old = styles.find(b.blockFormat().stringProperty(Prop::StyleName));
        ParaStyle oldCopy;
        if (old) oldCopy = *old;
        applyStyleToBlock(QTextCursor(b), target, old ? &oldCopy : nullptr);
        if (b.position() + b.length() > e) break;
        b = b.next();
    }
    w.endEditBlock();
    applyVisibility();
    emit statusChanged();
}

void DocEdit::restyleAll(const ParaStyle& before, const ParaStyle& after) {
    QTextCursor w(document());
    w.beginEditBlock();
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
        if (b.blockFormat().stringProperty(Prop::StyleName) != before.name) continue;
        QTextCursor bc(b);
        QTextBlockFormat cur = b.blockFormat();
        // keep local alignment overrides
        ParaStyle ns = after;
        QTextBlockFormat bf = ns.blockFormat();
        bf.setPageBreakPolicy(cur.pageBreakPolicy());
        if (cur.alignment() != before.align) bf.setAlignment(cur.alignment());
        QTextList* list = b.textList();
        bc.setBlockFormat(bf);
        QTextBlock nb = bc.block();
        if (nb.textList()) nb.textList()->remove(nb);
        if (ns.isList()) {
            if (list && list->format().stringProperty(Prop::StyleName) == before.name) {
                list->setFormat(ns.listFormat());
                list->add(nb);
            } else {
                QTextBlock prev = nb.previous();
                QTextList* pl = prev.isValid() ? prev.textList() : nullptr;
                if (pl && pl->format().stringProperty(Prop::StyleName) == ns.name) pl->add(nb);
                else bc.createList(ns.listFormat());
            }
        }
        restyleChars(bc.block(), ns, &before);
        bc.setBlockCharFormat(ns.charFormat());
    }
    w.endEditBlock();
    applyVisibility();
}

void DocEdit::assignMissingStyles() {
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
        if (b.blockFormat().hasProperty(Prop::StyleName)) continue;
        QTextBlockFormat f;
        int h = b.blockFormat().headingLevel();
        QString n = styles.roleStyle(h == 1 ? "title" : h >= 2 ? "subhead" : "body");
        if (b.textList()) {
            auto st = b.textList()->format().style();
            n = (st == QTextListFormat::ListDecimal || st == QTextListFormat::ListLowerAlpha ||
                 st == QTextListFormat::ListUpperAlpha || st == QTextListFormat::ListLowerRoman ||
                 st == QTextListFormat::ListUpperRoman) ? styles.roleStyle("number")
                : styles.roleStyle(b.textList()->format().indent() > 1 ? "bullet2" : "bullet");
        }
        f.setProperty(Prop::StyleName, n);
        QTextCursor(b).mergeBlockFormat(f);
    }
}

void DocEdit::restyleUnstyled() {
    QTextCursor w(document());
    w.beginEditBlock();
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
        QString n = b.blockFormat().stringProperty(Prop::StyleName);
        if (!n.isEmpty() && styles.find(n)) {
            // already styled; still make sure list/heading attributes match
        }
        if (n.isEmpty() || !styles.find(n)) {
            int h = b.blockFormat().headingLevel();
            n = styles.roleStyle(h == 1 ? "title" : h >= 2 ? "subhead" : "body");
            if (b.textList()) {
                auto st = b.textList()->format().style();
                n = (st == QTextListFormat::ListDecimal || st == QTextListFormat::ListLowerAlpha ||
                     st == QTextListFormat::ListLowerRoman) ? styles.roleStyle("number")
                    : styles.roleStyle(b.textList()->format().indent() > 1 ? "bullet2" : "bullet");
            }
        }
        if (QTextCursor(b).currentTable() && n == styles.roleStyle("body")) n = styles.roleStyle("single");
        const ParaStyle* s = styles.find(n);
        ParaStyle plain;   // what unformatted imported text looks like; keeps explicit bold/italic
        if (s) applyStyleToBlock(QTextCursor(b), *s, &plain);
    }
    w.endEditBlock();
}

void DocEdit::blockIndents(double& leftPx, double& firstPx) const {
    QTextBlock b = textCursor().block();
    QTextBlockFormat f = b.blockFormat();
    double listOff = b.textList() ? b.textList()->format().indent() * document()->indentWidth() : 0;
    leftPx = f.leftMargin() + listOff;
    firstPx = f.textIndent();
}

void DocEdit::setBlockIndents(double leftPx, double firstPx) {
    QTextCursor c = textCursor();
    int s = c.selectionStart(), e = c.selectionEnd();
    QTextCursor w(document());
    w.beginEditBlock();
    for (QTextBlock b = document()->findBlock(s); b.isValid(); b = b.next()) {
        double listOff = b.textList() ? b.textList()->format().indent() * document()->indentWidth() : 0;
        QTextBlockFormat f;
        f.setLeftMargin(std::max(0.0, leftPx - listOff));
        f.setTextIndent(firstPx);
        QTextCursor(b).mergeBlockFormat(f);
        if (b.position() + b.length() > e) break;
    }
    w.endEditBlock();
    emit statusChanged();
}

void DocEdit::setAlignment(Qt::Alignment a) {
    QTextEdit::setAlignment(a);
    emit statusChanged();
}

// ------------------------------------------------------------------ revisions

QTextCharFormat DocEdit::cleanFormat(QTextCharFormat f) {
    int t = f.intProperty(Prop::RevType);
    if (t == RevDelete) {
        f.setFontStrikeOut(false);
        if (f.hasProperty(Prop::RevOrigFg)) f.setForeground(QColor(f.stringProperty(Prop::RevOrigFg)));
        else f.clearForeground();
    } else if (t == RevInsert) {
        f.clearForeground();
        f.setFontUnderline(false);
        f.setUnderlineStyle(QTextCharFormat::NoUnderline);
    }
    f.clearProperty(Prop::RevType);
    f.clearProperty(Prop::RevAuthor);
    f.clearProperty(Prop::RevTime);
    f.clearProperty(Prop::RevOrigFg);
    if (f.hasProperty(Prop::MergeField)) {
        f.clearProperty(Prop::MergeField);
        f.clearBackground();
    }
    return f;
}

QTextCharFormat DocEdit::insFormat(const QTextCharFormat& base) const {
    QTextCharFormat f = cleanFormat(base);
    f.setProperty(Prop::RevType, int(RevInsert));
    f.setProperty(Prop::RevAuthor, author);
    f.setProperty(Prop::RevTime, QDateTime::currentSecsSinceEpoch());
    f.setForeground(kInsColor);
    f.setFontUnderline(true);
    f.setUnderlineStyle(QTextCharFormat::DashUnderline);
    return f;
}

QList<DocEdit::Piece> DocEdit::pieces(int start, int end) const {
    QList<Piece> out;
    for (QTextBlock b = document()->findBlock(start); b.isValid() && b.position() < end; b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            QTextFragment fr = it.fragment();
            int a = std::max(start, fr.position()), z = std::min(end, fr.position() + fr.length());
            if (a < z) out.append({a, z, fr.charFormat()});
        }
    }
    return out;
}

void DocEdit::markDelete(int start, int end) {
    if (end <= start) return;
    QList<Piece> ps = pieces(start, end);
    QTextCursor c(document());
    for (int i = ps.size() - 1; i >= 0; --i) {
        const Piece& p = ps[i];
        int t = p.f.intProperty(Prop::RevType);
        c.setPosition(p.a);
        c.setPosition(p.b, QTextCursor::KeepAnchor);
        if (t == RevInsert) {
            c.removeSelectedText();
        } else if (t == RevNone) {
            QTextCharFormat m = p.f;
            if (p.f.foreground().style() != Qt::NoBrush) m.setProperty(Prop::RevOrigFg, p.f.foreground().color().name());
            m.setProperty(Prop::RevType, int(RevDelete));
            m.setProperty(Prop::RevAuthor, author);
            m.setProperty(Prop::RevTime, QDateTime::currentSecsSinceEpoch());
            m.setFontStrikeOut(true);
            m.setForeground(kDelColor);
            c.setCharFormat(m);
        }
    }
}

void DocEdit::setTracking(bool on) {
    m_tracking = on;
    emit statusChanged();
}

int DocEdit::revisionCount() const {
    int n = 0, last = 0;
    for (const Piece& p : pieces(0, document()->characterCount())) {
        int t = p.f.intProperty(Prop::RevType);
        if (t != RevNone && t != last) ++n;
        last = t;
    }
    return n;
}

bool DocEdit::selectNextRevision() {
    int from = textCursor().selectionEnd();
    auto find = [&](int startAt) -> bool {
        QList<Piece> ps = pieces(startAt, document()->characterCount());
        for (int i = 0; i < ps.size(); ++i) {
            int t = ps[i].f.intProperty(Prop::RevType);
            if (t == RevNone) continue;
            int a = ps[i].a, z = ps[i].b;
            for (int j = i + 1; j < ps.size() && ps[j].a == z && ps[j].f.intProperty(Prop::RevType) == t; ++j) z = ps[j].b;
            QTextCursor c(document());
            c.setPosition(a);
            c.setPosition(z, QTextCursor::KeepAnchor);
            setTextCursor(c);
            ensureCursorVisible();
            return true;
        }
        return false;
    };
    return find(from) || find(0);
}

void DocEdit::resolveSelection(bool accept) {
    QTextCursor sel = textCursor();
    if (!sel.hasSelection()) {
        if (!selectNextRevision()) return;
        sel = textCursor();
    }
    QList<Piece> ps = pieces(sel.selectionStart(), sel.selectionEnd());
    QTextCursor c(document());
    c.beginEditBlock();
    for (int i = ps.size() - 1; i >= 0; --i) {
        int t = ps[i].f.intProperty(Prop::RevType);
        if (t == RevNone) continue;
        c.setPosition(ps[i].a);
        c.setPosition(ps[i].b, QTextCursor::KeepAnchor);
        bool remove = (t == RevInsert && !accept) || (t == RevDelete && accept);
        if (remove) c.removeSelectedText();
        else {
            QTextCharFormat f = ps[i].f;
            f.clearProperty(Prop::MergeField);   // keep merge info only via cleanFormat path
            QTextCharFormat cf = cleanFormat(ps[i].f);
            if (ps[i].f.hasProperty(Prop::MergeField)) {
                cf.setProperty(Prop::MergeField, ps[i].f.property(Prop::MergeField));
                cf.setBackground(ps[i].f.background());
            }
            c.setCharFormat(cf);
        }
    }
    c.endEditBlock();
    emit statusChanged();
}

void DocEdit::resolveAll(bool accept) {
    QTextCursor c(document());
    c.select(QTextCursor::Document);
    setTextCursor(c);
    resolveSelection(accept);
    QTextCursor e(document());
    setTextCursor(e);
}

// ------------------------------------------------------------------ editing

void DocEdit::keyPressEvent(QKeyEvent* e) {
    const bool printable = !e->text().isEmpty() && e->text().at(0).isPrint() &&
                           !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));

    // Do not let new typing inherit revision or merge-field formatting.
    if (printable) {
        QTextCharFormat cf = currentCharFormat();
        if (cf.hasProperty(Prop::MergeField) || (!m_tracking && cf.hasProperty(Prop::RevType)))
            setCurrentCharFormat(cleanFormat(cf));
    }

    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        if (e->modifiers() & Qt::ShiftModifier) { QTextEdit::keyPressEvent(e); return; }
        QTextBlock before = textCursor().block();
        QString oldName = before.blockFormat().stringProperty(Prop::StyleName);
        QTextEdit::keyPressEvent(e);
        QTextBlock now = textCursor().block();
        if (now != before && (now.blockFormat().pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore)) {
            QTextBlockFormat f;
            f.setPageBreakPolicy(QTextFormat::PageBreak_Auto);
            QTextCursor cur = textCursor();
            cur.joinPreviousEditBlock();
            cur.mergeBlockFormat(f);
            cur.endEditBlock();
        }
        if (now != before && now.text().isEmpty()) {
            const ParaStyle* s = styles.find(oldName);
            if (s && !s->next.isEmpty() && styles.find(s->next)) {
                ParaStyle ns = *styles.find(s->next), old = *s;
                QTextCursor cur = textCursor();
                cur.joinPreviousEditBlock();   // one Undo removes the new paragraph and its style
                applyStyleToBlock(cur, ns, &old);
                cur.endEditBlock();
            }
        }
        return;
    }

    if (!m_tracking || isReadOnly()) { QTextEdit::keyPressEvent(e); return; }

    QTextCursor c = textCursor();
    if (e->matches(QKeySequence::Cut)) {
        copy();
        if (c.hasSelection()) {
            c.beginEditBlock();
            int s = c.selectionStart();
            markDelete(s, c.selectionEnd());
            c.endEditBlock();
            c.setPosition(s);
            setTextCursor(c);
        }
        return;
    }
    if (e->key() == Qt::Key_Backspace || e->matches(QKeySequence::DeleteStartOfWord)) {
        int s, z;
        if (c.hasSelection()) { s = c.selectionStart(); z = c.selectionEnd(); }
        else {
            z = c.position();
            if (c.atBlockStart()) { QTextEdit::keyPressEvent(e); return; }
            QTextCursor t = c;
            t.movePosition(e->key() == Qt::Key_Backspace && !(e->modifiers() & Qt::ControlModifier)
                               ? QTextCursor::PreviousCharacter : QTextCursor::PreviousWord, QTextCursor::KeepAnchor);
            s = std::max(t.position(), c.block().position());
        }
        c.beginEditBlock();
        markDelete(s, z);
        c.endEditBlock();
        c.setPosition(s);
        setTextCursor(c);
        return;
    }
    if (e->key() == Qt::Key_Delete || e->matches(QKeySequence::DeleteEndOfWord)) {
        int s, z;
        if (c.hasSelection()) { s = c.selectionStart(); z = c.selectionEnd(); }
        else {
            s = c.position();
            if (c.atBlockEnd()) { QTextEdit::keyPressEvent(e); return; }
            QTextCursor t = c;
            t.movePosition((e->modifiers() & Qt::ControlModifier) ? QTextCursor::NextWord : QTextCursor::NextCharacter,
                           QTextCursor::KeepAnchor);
            z = std::min(t.position(), c.block().position() + c.block().length() - 1);
        }
        c.beginEditBlock();
        int before = document()->characterCount();
        markDelete(s, z);
        int removed = before - document()->characterCount();
        c.endEditBlock();
        c.setPosition(z - removed);
        setTextCursor(c);
        return;
    }
    if (printable) {
        c.beginEditBlock();
        if (c.hasSelection()) {
            int s = c.selectionStart(), z = c.selectionEnd();
            int before = document()->characterCount();
            markDelete(s, z);
            int removed = before - document()->characterCount();
            c.setPosition(z - removed);
        }
        QTextCharFormat base = c.charFormat();
        c.insertText(e->text(), insFormat(base));
        c.endEditBlock();
        setTextCursor(c);
        return;
    }
    QTextEdit::keyPressEvent(e);
}

void DocEdit::insertFromMimeData(const QMimeData* source) {
    if (m_tracking) {
        QTextCursor c = textCursor();
        c.beginEditBlock();
        if (c.hasSelection()) {
            int s = c.selectionStart(), z = c.selectionEnd();
            int before = document()->characterCount();
            markDelete(s, z);
            c.setPosition(z - (before - document()->characterCount()));
        }
        QString t = source->text();
        QStringList lines = t.split('\n');
        for (int i = 0; i < lines.size(); ++i) {
            if (i) c.insertBlock();
            c.insertText(lines[i], insFormat(c.charFormat()));
        }
        c.endEditBlock();
        setTextCursor(c);
        return;
    }
    QTextEdit::insertFromMimeData(source);
    assignMissingStyles();
}

void DocEdit::contextMenuEvent(QContextMenuEvent* e) {
    QMenu* m = createStandardContextMenu(e->pos());
    QTextCursor at = cursorForPosition(e->pos());
    // a misspelled word: offer the suggestions first, as word processors do
    if (spellCheck()) {
        QTextCursor w = Spelling::wordAt(document(), at.position());
        QTextCursor fc = w;
        if (!w.isNull()) { fc.setPosition(w.selectionStart() + 1); }
        if (!w.isNull() && !Spelling::skipFormat(fc.charFormat()) && !Speller::instance().check(w.selectedText())) {
            const QString word = w.selectedText();
            QList<QAction*> before = m->actions();
            QAction* first = before.value(0);
            QStringList sugg = Speller::instance().suggest(word, 6);
            QFont bold = m->font();
            bold.setBold(true);
            if (sugg.isEmpty()) {
                QAction* none = new QAction("(no suggestions)", m);
                none->setEnabled(false);
                m->insertAction(first, none);
            }
            for (const QString& s : sugg) {
                QAction* a = new QAction(s, m);
                a->setFont(bold);
                connect(a, &QAction::triggered, this, [this, w, s] {
                    QTextCursor c = w;
                    c.insertText(s);
                    setTextCursor(c);
                });
                m->insertAction(first, a);
            }
            QAction* ign = new QAction("Ignore All", m);
            connect(ign, &QAction::triggered, this, [this, word] { Speller::instance().ignore(word); recheckSpelling(); });
            QAction* add = new QAction("Add to Dictionary", m);
            connect(add, &QAction::triggered, this, [this, word] { Speller::instance().addUserWord(word); recheckSpelling(); });
            m->insertAction(first, ign);
            m->insertAction(first, add);
            m->insertSeparator(first);
        }
    }
    int t = at.charFormat().intProperty(Prop::RevType);
    if (t == RevNone) {
        QTextCursor n = at;
        n.movePosition(QTextCursor::NextCharacter);
        t = n.charFormat().intProperty(Prop::RevType);
    }
    if (t != RevNone) {
        m->addSeparator();
        QString who = at.charFormat().stringProperty(Prop::RevAuthor);
        QAction* info = m->addAction(QString("%1 by %2").arg(t == RevInsert ? "Insertion" : "Deletion", who.isEmpty() ? "?" : who));
        info->setEnabled(false);
        m->addAction("Accept Revision", this, [this, at] {
            setTextCursor(at);
            QTextCursor c = textCursor(); c.clearSelection(); setTextCursor(c);
            if (selectNextRevision()) resolveSelection(true);
        });
        m->addAction("Reject Revision", this, [this, at] {
            setTextCursor(at);
            QTextCursor c = textCursor(); c.clearSelection(); setTextCursor(c);
            if (selectNextRevision()) resolveSelection(false);
        });
    }
    m->exec(e->globalPos());
    delete m;
}

// ------------------------------------------------------------------ merge fields

void DocEdit::insertMergeField(const QString& name) {
    QTextCursor c = textCursor();
    QTextCharFormat base = cleanFormat(c.charFormat());
    QTextCharFormat f = base;
    f.setProperty(Prop::MergeField, name);
    f.setBackground(QColor(222, 226, 232));
    c.insertText(QString::fromUtf8("«%1»").arg(name), f);
    c.setCharFormat(base);
    setTextCursor(c);
    setCurrentCharFormat(base);
}

QStringList DocEdit::mergeFieldsUsed() const {
    QStringList out;
    for (const Piece& p : pieces(0, document()->characterCount())) {
        QString n = p.f.stringProperty(Prop::MergeField);
        if (!n.isEmpty() && !out.contains(n)) out << n;
    }
    return out;
}

// ------------------------------------------------------------------ misc

int DocEdit::wordCount() const {
    static const QRegularExpression ws("\\s+");
    QString t = document()->toPlainText().trimmed();
    return t.isEmpty() ? 0 : int(t.split(ws, Qt::SkipEmptyParts).size());
}

void DocEdit::insertPageBreak() {
    QTextCursor c = textCursor();
    c.beginEditBlock();
    c.insertBlock();
    QTextBlockFormat f;
    f.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
    c.mergeBlockFormat(f);
    c.endEditBlock();
    setTextCursor(c);
}

// ------------------------------------------------------------------ look & navigation

void DocEdit::setLook(const QColor& desk, bool marginBox) {
    m_desk = desk;
    m_marginBox = marginBox;
    QPalette pal = palette();
    pal.setColor(QPalette::Window, m_desk);
    setPalette(pal);
    viewport()->update();
    update();
}

void DocEdit::setShowMarks(bool on) {
    QTextOption o = document()->defaultTextOption();
    QTextOption::Flags f = o.flags();
    if (on) f |= QTextOption::ShowTabsAndSpaces | QTextOption::ShowLineAndParagraphSeparators;
    else f &= ~(QTextOption::ShowTabsAndSpaces | QTextOption::ShowLineAndParagraphSeparators);
    o.setFlags(f);
    document()->setDefaultTextOption(o);
    document()->markContentsDirty(0, document()->characterCount());
}

bool DocEdit::showMarks() const {
    return document()->defaultTextOption().flags() & QTextOption::ShowLineAndParagraphSeparators;
}

int DocEdit::lineNumber() const {
    QTextCursor c = textCursor();
    QTextBlock cur = c.block();
    int n = 0;
    for (QTextBlock b = document()->begin(); b.isValid() && b != cur; b = b.next())
        if (b.isVisible()) n += b.layout() && b.layout()->lineCount() > 0 ? b.layout()->lineCount() : 1;
    if (cur.layout() && cur.layout()->lineCount() > 0) {
        QTextLine l = cur.layout()->lineForTextPosition(c.positionInBlock());
        if (l.isValid()) n += l.lineNumber();
    }
    return n + 1;
}

bool DocEdit::goToLine(int line) {
    int n = 1;
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
        if (!b.isVisible()) continue;
        int lines = b.layout() && b.layout()->lineCount() > 0 ? b.layout()->lineCount() : 1;
        if (line < n + lines) {
            QTextCursor c(b);
            if (b.layout() && b.layout()->lineCount() > 0) c.setPosition(b.position() + b.layout()->lineAt(line - n).textStart());
            setTextCursor(c);
            ensureCursorVisible();
            return true;
        }
        n += lines;
    }
    return false;
}

bool DocEdit::goToPage(int pageNo) {
    if (m_mode != Layout || pageNo < 1 || pageNo > pageCount()) return false;
    double y = (pageNo - 1) * page.heightPx() + inToPx(page.mt) + 2;
    int pos = document()->documentLayout()->hitTest(QPointF(inToPx(page.ml) + 2, y), Qt::FuzzyHit);
    if (pos < 0) return false;
    QTextCursor c(document());
    c.setPosition(pos);
    setTextCursor(c);
    verticalScrollBar()->setValue(int((pageNo - 1) * page.heightPx()));
    return true;
}

bool DocEdit::nextFrame() {
    int here = textCursor().position();
    QList<QTextFrame*> frames;
    std::function<void(QTextFrame*)> walk = [&](QTextFrame* f) {
        for (QTextFrame* c : f->childFrames()) {
            if (!qobject_cast<QTextTable*>(c)) frames << c;
            walk(c);
        }
    };
    walk(document()->rootFrame());
    if (frames.isEmpty()) return false;
    std::sort(frames.begin(), frames.end(), [](QTextFrame* a, QTextFrame* b) { return a->firstPosition() < b->firstPosition(); });
    QTextFrame* target = frames.first();
    for (QTextFrame* f : frames) if (f->firstPosition() > here) { target = f; break; }
    setTextCursor(target->firstCursorPosition());
    ensureCursorVisible();
    return true;
}

QTextBlockFormat DocEdit::rulerStyle() const {
    QTextBlockFormat f = textCursor().blockFormat();
    QTextBlockFormat r;
    r.setLeftMargin(f.leftMargin());
    r.setRightMargin(f.rightMargin());
    r.setTextIndent(f.textIndent());
    r.setAlignment(f.alignment());
    r.setTopMargin(f.topMargin());
    r.setBottomMargin(f.bottomMargin());
    r.setLineHeight(f.lineHeight(), f.lineHeightType());
    if (f.hasProperty(QTextFormat::TabPositions)) r.setTabPositions(f.tabPositions());
    return r;
}

void DocEdit::applyRulerStyle(const QTextBlockFormat& r) {
    QTextCursor c = textCursor();
    int s = c.selectionStart(), e = c.selectionEnd();
    QTextCursor w(document());
    w.beginEditBlock();
    for (QTextBlock b = document()->findBlock(s); b.isValid(); b = b.next()) {
        QTextCursor(b).mergeBlockFormat(r);
        if (b.position() + b.length() > e) break;
    }
    w.endEditBlock();
    emit statusChanged();
}
