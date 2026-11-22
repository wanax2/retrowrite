#include "PageOverview.h"
#include "DocEdit.h"
#include <QAbstractTextDocumentLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QTextDocument>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocumentFragment>
#include <QTextLayout>
#include <algorithm>

static const int kGap = 18;

PageOverview::PageOverview(DocEdit* edit, QWidget* parent) : QAbstractScrollArea(parent), m_edit(edit) {
    setFrameShape(QFrame::NoFrame);
    viewport()->setCursor(Qt::PointingHandCursor);
    setToolTip("Click a spot to go back to editing there");
    connect(edit->document(), &QTextDocument::contentsChanged, viewport(), qOverload<>(&QWidget::update));
}

void PageOverview::setFacing(bool f) {
    m_facing = f;
    m_sorter = false;
    viewport()->setCursor(Qt::PointingHandCursor);
    setToolTip("Click a spot to go back to editing there");
    relayout();
    viewport()->update();
}

void PageOverview::setSorter(bool on) {
    m_sorter = on;
    m_facing = false;
    m_selected = std::max(0, m_edit->currentPage() - 1);
    viewport()->setCursor(on ? Qt::ArrowCursor : Qt::PointingHandCursor);
    setToolTip(on ? "Double-click a page to go to it; drag a page to move it" : "Click a spot to go back to editing there");
    relayout();
    viewport()->update();
}

double PageOverview::scale() const {
    const PageSetup& pg = m_edit->page;
    if (m_sorter) return 150.0 / pg.widthPx();
    double availH = viewport()->height() - 2.0 * kGap;
    double availW = viewport()->width() - (m_facing ? 3.0 : 2.0) * kGap;
    double perW = m_facing ? availW / 2.0 : availW;
    return std::max(0.05, std::min(availH / pg.heightPx(), perW / pg.widthPx()));
}

QRectF PageOverview::pageRect(int i) const {
    const PageSetup& pg = m_edit->page;
    double s = scale(), w = pg.widthPx() * s, h = pg.heightPx() * s;
    int perRow = m_facing ? 2 : 1;
    if (m_sorter) perRow = std::max(1, int((viewport()->width() - kGap) / (w + kGap)));
    // facing pages: page 1 sits alone on the right, like a book
    int slot = m_facing ? i + 1 : i;
    int row = slot / perRow, col = slot % perRow;
    double rowW = perRow * w + (perRow - 1) * kGap;
    double x0 = std::max<double>(kGap, (viewport()->width() - rowW) / 2.0);
    return QRectF(x0 + col * (w + kGap), kGap + row * (h + kGap), w, h);
}

void PageOverview::relayout() {
    int n = m_edit->pageCount();
    QRectF last = pageRect(n - 1);
    int total = int(last.bottom() + kGap);
    verticalScrollBar()->setRange(0, std::max(0, total - viewport()->height()));
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(int(m_edit->page.heightPx() * scale() / 4));
}

void PageOverview::resizeEvent(QResizeEvent* e) {
    QAbstractScrollArea::resizeEvent(e);
    relayout();
}

void PageOverview::showPage(int page) {
    relayout();
    verticalScrollBar()->setValue(int(pageRect(page - 1).top() - kGap));
}

void PageOverview::paintEvent(QPaintEvent*) {
    QPainter p(viewport());
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.fillRect(viewport()->rect(), m_edit->desk());
    const PageSetup& pg = m_edit->page;
    const double s = scale(), ph = pg.heightPx(), pw = pg.widthPx();
    const int dy = verticalScrollBar()->value();
    const int n = m_edit->pageCount();
    QAbstractTextDocumentLayout* lay = m_edit->document()->documentLayout();
    for (int i = 0; i < n; ++i) {
        QRectF r = pageRect(i).translated(0, -dy);
        if (r.bottom() < 0 || r.top() > viewport()->height()) continue;
        p.fillRect(r.translated(3, 3), QColor(0, 0, 0, 90));
        p.fillRect(r, Qt::white);
        p.save();
        p.setClipRect(r);
        p.translate(r.topLeft());
        p.scale(s, s);
        p.translate(0, -i * ph);
        QAbstractTextDocumentLayout::PaintContext ctx;
        ctx.clip = QRectF(0, i * ph, pw, ph);
        ctx.palette.setColor(QPalette::Text, Qt::black);
        lay->draw(&p, ctx);
        p.restore();
        // header / footer
        bool show = i > 0 || pg.firstPageHeader;
        if (show && (!pg.header.isEmpty() || !pg.footer.isEmpty())) {
            p.save();
            p.translate(r.topLeft());
            p.scale(s, s);
            QFont hf("Times New Roman");
            hf.setPointSizeF(10);
            p.setFont(hf);
            p.setPen(QColor(60, 60, 60));
            auto fill = [&](QString t) { return t.replace('#', QString::number(i + 1)); };
            double tw = pw - inToPx(pg.ml + pg.mr);
            if (!pg.header.isEmpty()) p.drawText(QRectF(inToPx(pg.ml), inToPx(pg.mt) / 2 - 10, tw, 20), Qt::AlignLeft | Qt::AlignVCenter, fill(pg.header));
            if (!pg.footer.isEmpty()) p.drawText(QRectF(inToPx(pg.ml), ph - inToPx(pg.mb) / 2 - 10, tw, 20), Qt::AlignHCenter | Qt::AlignVCenter, fill(pg.footer));
            p.restore();
        }
        p.setPen(QColor(40, 40, 40));
        p.setBrush(Qt::NoBrush);
        p.drawRect(r);
        if (m_sorter && i == m_selected) {
            p.setPen(QPen(QColor(0, 0, 128), 3));
            p.drawRect(r.adjusted(-3, -3, 3, 3));
        }
        if (m_sorter && m_dragging && i == m_dropBefore) {
            p.setPen(QPen(QColor(200, 0, 0), 3));
            p.drawLine(QPointF(r.left() - kGap / 2.0, r.top()), QPointF(r.left() - kGap / 2.0, r.bottom()));
        }
        p.setPen(QColor(230, 236, 240));
        QFont f = font();
        f.setPointSizeF(8);
        p.setFont(f);
        p.drawText(QRectF(r.left(), r.bottom() + 1, r.width(), kGap - 2), Qt::AlignHCenter | Qt::AlignTop, QString::number(i + 1));
    }
}

int PageOverview::pageAt(QPointF pt, bool between) const {
    int n = m_edit->pageCount();
    for (int i = 0; i < n; ++i) {
        QRectF r = pageRect(i);
        QRectF hit = between ? r.adjusted(-kGap, -kGap / 2.0, 0, kGap / 2.0) : r;
        if (hit.contains(pt)) {
            if (between && pt.x() > r.center().x()) return i + 1;
            return i;
        }
    }
    if (between) {
        QRectF last = pageRect(n - 1);
        if (pt.y() > last.top()) return n;
    }
    return -1;
}

int PageOverview::pageStart(int page) const {
    if (page <= 0) return 0;
    QTextDocument* doc = m_edit->document();
    if (page >= m_edit->pageCount()) return doc->characterCount() - 1;
    const PageSetup& pg = m_edit->page;
    QPointF top(inToPx(pg.ml) + 2, page * pg.heightPx() + inToPx(pg.mt) + 2);
    int pos = doc->documentLayout()->hitTest(top, Qt::FuzzyHit);
    if (pos < 0) return doc->characterCount() - 1;
    // back up to the start of the line the hit landed on
    QTextBlock b = doc->findBlock(pos);
    if (QTextLayout* tl = b.layout()) {
        QTextLine line = tl->lineForTextPosition(pos - b.position());
        if (line.isValid()) pos = b.position() + line.textStart();
    }
    return pos;
}

bool PageOverview::movePage(int from, int to) {
    int n = m_edit->pageCount();
    if (from < 0 || from >= n || to < 0 || to > n || to == from || to == from + 1) return false;
    QTextDocument* doc = m_edit->document();
    int a = pageStart(from), b = from + 1 >= n ? doc->characterCount() - 1 : pageStart(from + 1);
    int target = to >= n ? doc->characterCount() - 1 : pageStart(to);
    if (b <= a) return false;
    QTextCursor sel(doc);
    sel.setPosition(a);
    sel.setPosition(b, QTextCursor::KeepAnchor);
    QTextDocumentFragment frag = sel.selection();
    QTextCursor edit(doc);
    edit.beginEditBlock();
    if (target >= b) {
        QTextCursor ins(doc);
        ins.setPosition(target);
        if (to >= n) ins.insertBlock();     // the last page has no break after it
        ins.insertFragment(frag);
        sel.removeSelectedText();
    } else {
        sel.removeSelectedText();
        QTextCursor ins(doc);
        ins.setPosition(target);
        ins.insertFragment(frag);
    }
    edit.endEditBlock();
    m_selected = to > from ? to - 1 : to;
    relayout();
    viewport()->update();
    return true;
}

void PageOverview::mouseMoveEvent(QMouseEvent* e) {
    if (!m_sorter || m_pressed < 0) return;
    QPointF pt = e->position() + QPointF(0, verticalScrollBar()->value());
    if (!m_dragging && (e->position() - m_pressAt).manhattanLength() > 6) m_dragging = true;
    if (m_dragging) {
        m_dropBefore = pageAt(pt, true);
        viewport()->setCursor(Qt::DragMoveCursor);
        viewport()->update();
    }
}

void PageOverview::mouseReleaseEvent(QMouseEvent*) {
    if (m_sorter && m_dragging && m_pressed >= 0 && m_dropBefore >= 0) movePage(m_pressed, m_dropBefore);
    m_dragging = false;
    m_pressed = -1;
    m_dropBefore = -1;
    if (m_sorter) viewport()->setCursor(Qt::ArrowCursor);
    viewport()->update();
}

void PageOverview::mouseDoubleClickEvent(QMouseEvent* e) {
    if (!m_sorter) { QAbstractScrollArea::mouseDoubleClickEvent(e); return; }
    QPointF pt = e->position() + QPointF(0, verticalScrollBar()->value());
    int i = pageAt(pt);
    if (i >= 0) emit positionPicked(pageStart(i));
}

void PageOverview::mousePressEvent(QMouseEvent* e) {
    const PageSetup& pg = m_edit->page;
    if (m_sorter) {
        QPointF pt = e->position() + QPointF(0, verticalScrollBar()->value());
        m_pressed = pageAt(pt);
        m_pressAt = e->position();
        if (m_pressed >= 0) m_selected = m_pressed;
        viewport()->update();
        return;
    }
    const double s = scale();
    QPointF pt = e->position() + QPointF(0, verticalScrollBar()->value());
    for (int i = 0; i < m_edit->pageCount(); ++i) {
        QRectF r = pageRect(i);
        if (!r.contains(pt)) continue;
        QPointF docPt((pt.x() - r.left()) / s, i * pg.heightPx() + (pt.y() - r.top()) / s);
        int pos = m_edit->document()->documentLayout()->hitTest(docPt, Qt::FuzzyHit);
        if (pos >= 0) emit positionPicked(pos);
        return;
    }
}

void PageOverview::wheelEvent(QWheelEvent* e) {
    QAbstractScrollArea::wheelEvent(e);
    viewport()->update();
}
