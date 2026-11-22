#include "Ruler.h"
#include "DocEdit.h"
#include <algorithm>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <cmath>

Ruler::Ruler(DocEdit* edit, QWidget* parent) : QWidget(parent), m_edit(edit) {
    setFixedHeight(24);
    setMouseTracking(true);
    setToolTip("Drag the lower marker to set the left indent, the upper marker for the first line");
    connect(edit, &DocEdit::statusChanged, this, qOverload<>(&QWidget::update));
    connect(edit, &DocEdit::viewChanged, this, qOverload<>(&QWidget::update));
}

void Ruler::setEdit(DocEdit* e) {
    if (e == m_edit) return;
    disconnect(m_edit, nullptr, this, nullptr);
    m_edit = e;
    connect(e, &DocEdit::statusChanged, this, qOverload<>(&QWidget::update));
    connect(e, &DocEdit::viewChanged, this, qOverload<>(&QWidget::update));
    update();
}

double Ruler::textLeftX() const {
    return m_edit->pageOriginX() + m_edit->leftMarginPx();
}

void Ruler::setClassicLook(bool on) {
    m_classic = on;
    setFixedHeight(on ? 34 : 24);
    update();
}

void Ruler::paintEvent(QPaintEvent* ev) {
    if (m_classic) { paintClassic(); return; }
    QPainter p(this);
    p.fillRect(rect(), QColor(201, 199, 194));
    const double x0 = m_edit->pageOriginX();
    const double w = m_edit->textWidthPx();
    QRectF band(x0, 2, w, height() - 3);
    p.fillRect(band, QColor(239, 233, 214));
    p.fillRect(QRectF(x0, 2, m_edit->leftMarginPx(), height() - 3), QColor(207, 200, 179));
    p.fillRect(QRectF(x0 + w - m_edit->rightMarginPx(), 2, m_edit->rightMarginPx(), height() - 3), QColor(207, 200, 179));
    p.setPen(QColor(85, 83, 78));
    QFont f("Consolas");
    f.setStyleHint(QFont::Monospace);
    f.setPointSizeF(7);
    p.setFont(f);
    // ticks are measured from the page edge in layout mode, from the text edge in draft
    const double origin = m_edit->viewMode() == DocEdit::Layout ? x0 : textLeftX();
    const double bottom = height() - 1;
    for (int i = 0; origin + i * 12 <= x0 + w + 0.5; ++i) {
        double x = origin + i * 12.0;   // eighth of an inch
        if (x < x0 - 0.5) continue;
        int len = (i % 8 == 0) ? 9 : (i % 4 == 0) ? 6 : 3;
        p.drawLine(QPointF(x, bottom), QPointF(x, bottom - len));
        if (i % 8 == 0 && i > 0) p.drawText(QRectF(x - 10, 2, 20, 10), Qt::AlignCenter, QString::number(i / 8));
    }
    p.drawLine(QPointF(x0, bottom), QPointF(x0 + w, bottom));

    double left, first;
    if (m_drag) { left = m_left; first = m_first; }
    else m_edit->blockIndents(left, first);
    const double tl = textLeftX();
    QColor mk(31, 58, 122);
    p.setPen(Qt::NoPen);
    p.setBrush(mk);
    double lx = tl + left, fx = tl + left + first;
    p.drawPolygon(QPolygonF({QPointF(lx - 5, bottom), QPointF(lx + 5, bottom), QPointF(lx, bottom - 7)}));
    p.drawPolygon(QPolygonF({QPointF(fx - 5, 2), QPointF(fx + 5, 2), QPointF(fx, 9)}));
}

void Ruler::mousePressEvent(QMouseEvent* e) {
    m_edit->blockIndents(m_left, m_first);
    const double tl = textLeftX();
    double lx = tl + m_left, fx = tl + m_left + m_first;
    double x = e->position().x(), y = e->position().y();
    if (m_classic) {
        // classic ruler: first-line marker sits above the left-indent marker
        if (std::abs(x - fx - 3) <= 6 && y < 22) m_drag = 2;
        else if (std::abs(x - lx - 3) <= 6) m_drag = 1;
        return;
    }
    if (std::abs(x - fx) <= 6 && y < height() / 2.0) m_drag = 2;
    else if (std::abs(x - lx) <= 6) m_drag = 1;
    else if (std::abs(x - fx) <= 6) m_drag = 2;
}

void Ruler::mouseMoveEvent(QMouseEvent* e) {
    if (!m_drag) return;
    const double tl = textLeftX();
    double snap = 6.0;   // sixteenth of an inch
    double x = std::round((e->position().x() - tl) / snap) * snap;
    if (m_drag == 1) {
        double firstAbs = m_left + m_first;
        m_left = std::max(0.0, x);
        m_first = firstAbs - m_left;
    } else {
        m_first = std::max(-m_left, x - m_left);
    }
    update();
}

void Ruler::mouseReleaseEvent(QMouseEvent*) {
    if (!m_drag) return;
    m_drag = 0;
    m_edit->setBlockIndents(m_left, m_first);
    update();
}

void Ruler::paintClassic() {
    QPainter p(this);
    p.fillRect(rect(), QColor(192, 192, 192));
    const double x0 = m_edit->pageOriginX();
    const double w = m_edit->textWidthPx();
    const double tl = textLeftX();
    const double tr = x0 + w - m_edit->rightMarginPx();
    const double numBase = 14;
    p.setPen(Qt::black);
    QFont f("Arial");
    f.setPixelSize(10);
    f.setBold(true);
    p.setFont(f);
    // numbers and ticks measured from the text's left edge, like the original
    p.drawLine(QPointF(tl, numBase), QPointF(tr, numBase));
    for (int i = 0; tl + i * 12 <= tr + 0.5; ++i) {
        double x = tl + i * 12.0;
        int len = (i % 8 == 0) ? 10 : (i % 4 == 0) ? 5 : 2;
        p.drawLine(QPointF(x, numBase), QPointF(x, numBase - len));
        if (i % 8 == 0) p.drawText(QPointF(x + 2, numBase - 3), QString::number(i / 8 + 1));
    }
    // default tab stops every half inch
    QFont tf("Courier New");
    tf.setPixelSize(13);
    tf.setBold(true);
    p.setFont(tf);
    for (double x = tl + 48; x < tr - 4; x += 48) p.drawText(QRectF(x - 5, numBase + 1, 10, 16), Qt::AlignCenter, "t");
    // indents: a stacked marker at the left like the original
    double left, first;
    if (m_drag) { left = m_left; first = m_first; }
    else m_edit->blockIndents(left, first);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::black);
    double fx = tl + left + first, lx = tl + left;
    p.drawPolygon(QPolygonF({QPointF(fx, numBase + 2), QPointF(fx + 6, numBase + 6), QPointF(fx, numBase + 10)}));
    p.drawPolygon(QPolygonF({QPointF(lx, numBase + 10), QPointF(lx + 6, numBase + 14), QPointF(lx, numBase + 18)}));
    p.drawPolygon(QPolygonF({QPointF(tr, numBase + 2), QPointF(tr - 6, numBase + 6), QPointF(tr, numBase + 10)}));
    p.setPen(QColor(128, 128, 128));
    p.drawLine(0, height() - 1, width(), height() - 1);
}
