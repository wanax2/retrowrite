#include "Drawing.h"
#include "Common.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontDialog>
#include <QGraphicsEllipseItem>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QGraphicsPolygonItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsTextItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QStyleOptionGraphicsItem>
#include <QTextCursor>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

namespace {
constexpr int KindKey = 0;

class ArrowItem : public QGraphicsLineItem {
public:
    using QGraphicsLineItem::QGraphicsLineItem;
    bool arrow = false;
    QRectF boundingRect() const override { return QGraphicsLineItem::boundingRect().adjusted(-10, -10, 10, 10); }
    void paint(QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w) override {
        QGraphicsLineItem::paint(p, o, w);
        if (!arrow || line().length() < 1) return;
        QLineF l = line();
        double a = std::atan2(-l.dy(), l.dx());
        double s = 7 + pen().widthF() * 2;
        QPointF tip = l.p2();
        QPointF b1 = tip - QPointF(std::cos(a - M_PI / 7) * s, -std::sin(a - M_PI / 7) * s);
        QPointF b2 = tip - QPointF(std::cos(a + M_PI / 7) * s, -std::sin(a + M_PI / 7) * s);
        p->setBrush(pen().color());
        p->setPen(Qt::NoPen);
        p->drawPolygon(QPolygonF{tip, b1, b2});
    }
};

class RoundRectItem : public QGraphicsRectItem {
public:
    using QGraphicsRectItem::QGraphicsRectItem;
    void paint(QPainter* p, const QStyleOptionGraphicsItem* o, QWidget*) override {
        p->setPen(pen());
        p->setBrush(brush());
        double r = std::min(rect().width(), rect().height()) * 0.18;
        p->drawRoundedRect(rect(), r, r);
        if (o->state & QStyle::State_Selected) {
            p->setPen(QPen(Qt::black, 0, Qt::DashLine));
            p->setBrush(Qt::NoBrush);
            p->drawRect(rect());
        }
    }
};
}

// ================================================================ the canvas

class DrawView : public QGraphicsView {
public:
    DrawView(QGraphicsScene* s, DrawingDialog* d) : QGraphicsView(s), m_d(d) {
        setRenderHint(QPainter::Antialiasing);
        setDragMode(QGraphicsView::RubberBandDrag);
        setBackgroundBrush(QColor(150, 150, 150));
        setMouseTracking(true);
    }

protected:
    QPointF snap(QPointF p) const {
        if (!m_d->m_snap->isChecked()) return p;
        const double g = 12;   // 1/8 inch
        return QPointF(std::round(p.x() / g) * g, std::round(p.y() / g) * g);
    }
    QRectF handle(QGraphicsItem* it) const {
        QRectF r = it->sceneBoundingRect();
        return QRectF(r.bottomRight() - QPointF(5, 5), QSizeF(10, 10));
    }
    QGraphicsItem* soleSelection() const {
        auto sel = scene()->selectedItems();
        return sel.size() == 1 ? sel.first() : nullptr;
    }

    void drawBackground(QPainter* p, const QRectF& r) override {
        QGraphicsView::drawBackground(p, r);
        QRectF page = sceneRect();
        p->fillRect(page.translated(3, 3), QColor(90, 90, 90));
        p->fillRect(page, Qt::white);
        if (m_d->m_snap->isChecked()) {
            p->setPen(QColor(200, 205, 215));
            for (double x = page.left(); x <= page.right(); x += 12)
                for (double y = page.top(); y <= page.bottom(); y += 12) p->drawPoint(QPointF(x, y));
        }
    }
    void drawForeground(QPainter* p, const QRectF&) override {
        if (QGraphicsItem* it = soleSelection()) {
            p->setPen(Qt::black);
            p->setBrush(Qt::white);
            p->drawRect(handle(it));
        }
        if (m_d->m_tool == DrawingDialog::Polygon && m_poly.size() > 0) {
            p->setPen(QPen(m_d->m_pen, m_d->m_width));
            p->drawPolyline(QPolygonF(m_poly) << m_hover);
        }
    }

    void mousePressEvent(QMouseEvent* e) override {
        QPointF sp = mapToScene(e->pos());
        if (e->button() != Qt::LeftButton) { QGraphicsView::mousePressEvent(e); return; }
        const auto tool = m_d->m_tool;
        if (tool == DrawingDialog::Select) {
            if (QGraphicsItem* it = soleSelection(); it && handle(it).contains(sp) && !dynamic_cast<QGraphicsTextItem*>(it)) {
                m_resizing = it;
                m_resizeFrom = it->sceneBoundingRect();
                m_resizeTransform = it->transform();
                return;
            }
            QGraphicsView::mousePressEvent(e);
            viewport()->update();
            return;
        }
        QPointF p = snap(sp);
        if (tool == DrawingDialog::Text) {
            QGraphicsItem* it = m_d->makeItem(DrawingDialog::Text, {p}, "Text");
            auto* t = static_cast<QGraphicsTextItem*>(it);
            t->setTextInteractionFlags(Qt::TextEditorInteraction);
            t->setFocus();
            QTextCursor c = t->textCursor();
            c.select(QTextCursor::Document);
            t->setTextCursor(c);
            m_d->setTool(DrawingDialog::Select);
            return;
        }
        if (tool == DrawingDialog::Polygon) {
            m_poly << p;
            viewport()->update();
            return;
        }
        m_start = p;
        m_points = {p};
        m_temp = m_d->makeItem(tool, {p, p}, {});
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        QPointF sp = mapToScene(e->pos());
        if (m_resizing) {
            QPointF p = snap(sp);
            if (auto* l = dynamic_cast<QGraphicsLineItem*>(m_resizing)) l->setLine(QLineF(l->line().p1(), l->mapFromScene(p)));
            else if (auto* r = dynamic_cast<QGraphicsRectItem*>(m_resizing)) r->setRect(QRectF(r->rect().topLeft(), r->mapFromScene(p)).normalized());
            else if (auto* el = dynamic_cast<QGraphicsEllipseItem*>(m_resizing)) el->setRect(QRectF(el->rect().topLeft(), el->mapFromScene(p)).normalized());
            else {
                // polygons and freehand lines stretch
                double sx = std::max(0.05, (p.x() - m_resizeFrom.left()) / std::max(1.0, m_resizeFrom.width()));
                double sy = std::max(0.05, (p.y() - m_resizeFrom.top()) / std::max(1.0, m_resizeFrom.height()));
                QTransform t = m_resizeTransform;
                QPointF o = m_resizing->mapFromScene(m_resizeFrom.topLeft());
                t.translate(o.x(), o.y()).scale(sx, sy).translate(-o.x(), -o.y());
                m_resizing->setTransform(t);
            }
            viewport()->update();
            return;
        }
        if (m_temp) {
            QPointF p = snap(sp);
            if (e->modifiers() & Qt::ShiftModifier) {   // squares, circles, straight lines
                double d = std::max(std::abs(p.x() - m_start.x()), std::abs(p.y() - m_start.y()));
                p = m_start + QPointF(p.x() >= m_start.x() ? d : -d, p.y() >= m_start.y() ? d : -d);
            }
            if (auto* l = dynamic_cast<QGraphicsLineItem*>(m_temp)) l->setLine(QLineF(m_start, p));
            else if (auto* r = dynamic_cast<QGraphicsRectItem*>(m_temp)) r->setRect(QRectF(m_start, p).normalized());
            else if (auto* el = dynamic_cast<QGraphicsEllipseItem*>(m_temp)) el->setRect(QRectF(m_start, p).normalized());
            else if (auto* pa = dynamic_cast<QGraphicsPathItem*>(m_temp)) {
                m_points << sp;
                QPainterPath path(m_points.first());
                for (int i = 1; i < m_points.size(); ++i) path.lineTo(m_points[i]);
                pa->setPath(path);
            }
            return;
        }
        if (m_d->m_tool == DrawingDialog::Polygon && !m_poly.isEmpty()) {
            m_hover = snap(sp);
            viewport()->update();
            return;
        }
        QGraphicsView::mouseMoveEvent(e);
        viewport()->update();
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_resizing) { m_resizing = nullptr; return; }
        if (m_temp) {
            QRectF r = m_temp->boundingRect();
            if (r.width() < 3 && r.height() < 3) { delete m_temp; }
            else { m_temp->setSelected(true); }
            m_temp = nullptr;
            viewport()->update();
            return;
        }
        QGraphicsView::mouseReleaseEvent(e);
        viewport()->update();
    }

    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (m_d->m_tool == DrawingDialog::Polygon) {
            if (m_poly.size() >= 3) m_d->makeItem(DrawingDialog::Polygon, m_poly, {});
            m_poly.clear();
            viewport()->update();
            return;
        }
        QGraphicsView::mouseDoubleClickEvent(e);
    }

    void keyPressEvent(QKeyEvent* e) override {
        auto* focusText = dynamic_cast<QGraphicsTextItem*>(scene()->focusItem());
        if (!focusText && (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace)) {
            qDeleteAll(scene()->selectedItems());
            viewport()->update();
            return;
        }
        if (e->key() == Qt::Key_Escape && !m_poly.isEmpty()) { m_poly.clear(); viewport()->update(); return; }
        QGraphicsView::keyPressEvent(e);
    }

private:
    DrawingDialog* m_d;
    QGraphicsItem* m_temp = nullptr;
    QGraphicsItem* m_resizing = nullptr;
    QRectF m_resizeFrom;
    QTransform m_resizeTransform;
    QPointF m_start, m_hover;
    QList<QPointF> m_points;
    QList<QPointF> m_poly;
};

// ================================================================ dialog

static QIcon toolIcon(DrawingDialog::Tool t) {
    QPixmap pm(22, 22);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(Qt::black, 1.4));
    p.setBrush(QColor(255, 236, 140));
    switch (t) {
    case DrawingDialog::Select: {
        QPolygonF a{{6, 3}, {6, 17}, {9.5, 13.5}, {12, 19}, {14, 18}, {11.5, 12.5}, {16, 12.5}};
        p.setBrush(Qt::white);
        p.drawPolygon(a);
        break;
    }
    case DrawingDialog::Line: p.drawLine(4, 18, 18, 4); break;
    case DrawingDialog::Arrow:
        p.drawLine(4, 18, 16, 6);
        p.setBrush(Qt::black);
        p.drawPolygon(QPolygonF{{18, 4}, {11, 7}, {15, 11}});
        break;
    case DrawingDialog::Rect: p.drawRect(4, 6, 14, 10); break;
    case DrawingDialog::RoundRect: p.drawRoundedRect(QRectF(4, 6, 14, 10), 3.5, 3.5); break;
    case DrawingDialog::Ellipse: p.drawEllipse(QRectF(3, 5, 16, 12)); break;
    case DrawingDialog::Polygon: p.drawPolygon(QPolygonF{{4, 17}, {7, 5}, {15, 8}, {18, 16}, {11, 14}}); break;
    case DrawingDialog::Freehand: {
        QPainterPath path(QPointF(3, 15));
        path.cubicTo(7, 3, 11, 21, 19, 6);
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        break;
    }
    case DrawingDialog::Text: {
        QFont f("Times New Roman");
        f.setPixelSize(17);
        f.setBold(true);
        p.setFont(f);
        p.drawText(QRect(0, 0, 22, 22), Qt::AlignCenter, "A");
        break;
    }
    }
    return QIcon(pm);
}

static QIcon swatch(const QColor& c, bool none = false) {
    QPixmap pm(28, 14);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setPen(Qt::black);
    p.setBrush(none ? QBrush(Qt::white) : QBrush(c));
    p.drawRect(0, 0, 27, 13);
    if (none) { p.setPen(Qt::red); p.drawLine(0, 13, 27, 0); }
    return QIcon(pm);
}

DrawingDialog::DrawingDialog(const QString& json, QWidget* parent) : QDialog(parent) {
    setWindowTitle("Drawing");
    m_font = QFont("Arial");
    m_font.setPointSize(12);
    m_scene = new QGraphicsScene(this);
    m_scene->setSceneRect(0, 0, inToPx(3), inToPx(2));

    auto* top = new QHBoxLayout;
    auto* toolsBox = new QVBoxLayout;
    auto* group = new QButtonGroup(this);
    const QList<QPair<Tool, QString>> tools = {
        {Select, "Select, move and size (drag the square handle)"}, {Line, "Line (Shift for straight)"},
        {Arrow, "Arrow"}, {Rect, "Rectangle (Shift for square)"}, {RoundRect, "Rounded rectangle"},
        {Ellipse, "Ellipse (Shift for circle)"}, {Polygon, "Polygon: click the corners, double-click to finish"},
        {Freehand, "Freehand"}, {Text, "Text: click where it goes, then type"}};
    for (const auto& [t, tip] : tools) {
        auto* b = new QToolButton;
        b->setIcon(toolIcon(t));
        b->setIconSize(QSize(22, 22));
        b->setCheckable(true);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        group->addButton(b, t);
        toolsBox->addWidget(b);
        m_toolBtns << b;
    }
    toolsBox->addStretch();
    m_toolBtns[0]->setChecked(true);
    connect(group, &QButtonGroup::idClicked, this, [this](int id) { setTool(Tool(id)); });
    top->addLayout(toolsBox);

    m_snap = new QCheckBox("Snap to &grid");
    m_snap->setChecked(true);
    m_view = new DrawView(m_scene, this);
    m_view->setMinimumSize(520, 380);
    top->addWidget(m_view, 1);

    auto* props = new QHBoxLayout;
    props->addWidget(new QLabel("Line:"));
    m_penBtn = new QToolButton;
    m_penBtn->setIcon(swatch(m_pen));
    props->addWidget(m_penBtn);
    m_widthBox = new QComboBox;
    for (const char* w : {"0.5", "1", "1.5", "2", "3", "4", "6"}) m_widthBox->addItem(QString(w) + " pt");
    m_widthBox->setCurrentIndex(2);
    props->addWidget(m_widthBox);
    props->addSpacing(10);
    props->addWidget(new QLabel("Fill:"));
    m_fillBtn = new QToolButton;
    m_fillBtn->setIcon(swatch(m_fill));
    props->addWidget(m_fillBtn);
    m_noFillBox = new QCheckBox("&None");
    props->addWidget(m_noFillBox);
    props->addSpacing(10);
    auto* fontBtn = new QPushButton("&Font...");
    fontBtn->setAutoDefault(false);
    props->addWidget(fontBtn);
    props->addStretch();
    auto* front = new QPushButton("Bring to &Front");
    auto* back = new QPushButton("Send to &Back");
    auto* del = new QPushButton("&Delete");
    for (auto* b : {front, back, del}) { b->setAutoDefault(false); props->addWidget(b); }

    auto* size = new QHBoxLayout;
    size->addWidget(new QLabel("Drawing size:"));
    m_w = new QDoubleSpinBox;
    m_h = new QDoubleSpinBox;
    for (auto* s : {m_w, m_h}) { s->setRange(0.5, 7.5); s->setSingleStep(0.25); s->setSuffix("\""); }
    m_w->setValue(3);
    m_h->setValue(2);
    size->addWidget(m_w);
    size->addWidget(new QLabel("by"));
    size->addWidget(m_h);
    size->addSpacing(12);
    size->addWidget(m_snap);
    size->addStretch();
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    size->addWidget(bb);

    auto* v = new QVBoxLayout(this);
    v->addLayout(top, 1);
    v->addLayout(props);
    v->addLayout(size);

    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_w, &QDoubleSpinBox::valueChanged, this, &DrawingDialog::resizeCanvas);
    connect(m_h, &QDoubleSpinBox::valueChanged, this, &DrawingDialog::resizeCanvas);
    connect(m_snap, &QCheckBox::toggled, m_view->viewport(), qOverload<>(&QWidget::update));
    connect(m_penBtn, &QToolButton::clicked, this, [this] {
        QColor c = QColorDialog::getColor(m_pen, this, "Line Color");
        if (!c.isValid()) return;
        m_pen = c;
        m_penBtn->setIcon(swatch(c));
        applyStyleToSelection();
    });
    connect(m_fillBtn, &QToolButton::clicked, this, [this] {
        QColor c = QColorDialog::getColor(m_fill, this, "Fill Color");
        if (!c.isValid()) return;
        m_fill = c;
        m_noFill = false;
        m_noFillBox->setChecked(false);
        m_fillBtn->setIcon(swatch(c));
        applyStyleToSelection();
    });
    connect(m_noFillBox, &QCheckBox::toggled, this, [this](bool on) {
        m_noFill = on;
        m_fillBtn->setIcon(swatch(m_fill, on));
        applyStyleToSelection();
    });
    connect(m_widthBox, &QComboBox::currentIndexChanged, this, [this] {
        m_width = m_widthBox->currentText().section(' ', 0, 0).toDouble();
        applyStyleToSelection();
    });
    connect(fontBtn, &QPushButton::clicked, this, [this] {
        bool ok = false;
        QFont f = QFontDialog::getFont(&ok, m_font, this, "Text Font");
        if (!ok) return;
        m_font = f;
        applyStyleToSelection();
    });
    connect(front, &QPushButton::clicked, this, [this] {
        double z = 0;
        for (QGraphicsItem* it : m_scene->items()) z = std::max(z, it->zValue());
        for (QGraphicsItem* it : m_scene->selectedItems()) it->setZValue(++z);
    });
    connect(back, &QPushButton::clicked, this, [this] {
        double z = 0;
        for (QGraphicsItem* it : m_scene->items()) z = std::min(z, it->zValue());
        for (QGraphicsItem* it : m_scene->selectedItems()) it->setZValue(--z);
    });
    connect(del, &QPushButton::clicked, this, [this] { qDeleteAll(m_scene->selectedItems()); m_view->viewport()->update(); });

    load(json);
}

void DrawingDialog::setTool(Tool t) {
    m_tool = t;
    if (t < m_toolBtns.size()) m_toolBtns[t]->setChecked(true);
    m_view->setDragMode(t == Select ? QGraphicsView::RubberBandDrag : QGraphicsView::NoDrag);
    m_view->setCursor(t == Select ? Qt::ArrowCursor : t == Text ? Qt::IBeamCursor : Qt::CrossCursor);
    for (QGraphicsItem* it : m_scene->items()) it->setFlag(QGraphicsItem::ItemIsMovable, t == Select);
}

void DrawingDialog::resizeCanvas() {
    m_scene->setSceneRect(0, 0, inToPx(m_w->value()), inToPx(m_h->value()));
    m_view->viewport()->update();
}

QSizeF DrawingDialog::canvasInches() const { return {m_w->value(), m_h->value()}; }

int DrawingDialog::shapeCount() const {
    int n = 0;
    for (QGraphicsItem* it : m_scene->items()) if (it->data(KindKey).isValid()) ++n;
    return n;
}

void DrawingDialog::styleItem(QGraphicsItem* it) {
    QPen pen(m_pen, ptToPx(m_width));
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    QBrush brush = m_noFill ? QBrush(Qt::NoBrush) : QBrush(m_fill);
    if (auto* s = dynamic_cast<QAbstractGraphicsShapeItem*>(it)) {
        s->setPen(pen);
        bool open = it->data(KindKey).toInt() == Freehand;
        s->setBrush(open ? QBrush(Qt::NoBrush) : brush);
    } else if (auto* l = dynamic_cast<QGraphicsLineItem*>(it)) {
        l->setPen(pen);
    } else if (auto* t = dynamic_cast<QGraphicsTextItem*>(it)) {
        t->setDefaultTextColor(m_pen);
        t->setFont(m_font);
    }
}

void DrawingDialog::applyStyleToSelection() {
    for (QGraphicsItem* it : m_scene->selectedItems()) styleItem(it);
}

QGraphicsItem* DrawingDialog::makeItem(Tool kind, const QList<QPointF>& pts, const QString& text) {
    QGraphicsItem* it = nullptr;
    QPointF a = pts.value(0), b = pts.value(1, a);
    switch (kind) {
    case Line:
    case Arrow: {
        auto* l = new ArrowItem(QLineF(a, b));
        l->arrow = kind == Arrow;
        it = l;
        break;
    }
    case Rect: it = new QGraphicsRectItem(QRectF(a, b).normalized()); break;
    case RoundRect: it = new RoundRectItem(QRectF(a, b).normalized()); break;
    case Ellipse: it = new QGraphicsEllipseItem(QRectF(a, b).normalized()); break;
    case Polygon: it = new QGraphicsPolygonItem(QPolygonF(pts)); break;
    case Freehand: {
        QPainterPath path(a);
        for (int i = 1; i < pts.size(); ++i) path.lineTo(pts[i]);
        it = new QGraphicsPathItem(path);
        break;
    }
    case Text: {
        auto* t = new QGraphicsTextItem(text);
        t->setPos(a);
        it = t;
        break;
    }
    case Select: return nullptr;
    }
    it->setData(KindKey, int(kind));
    it->setFlag(QGraphicsItem::ItemIsSelectable);
    it->setFlag(QGraphicsItem::ItemIsMovable, m_tool == Select);
    double z = 0;
    for (QGraphicsItem* o : m_scene->items()) z = std::max(z, o->zValue());
    it->setZValue(z + 1);
    m_scene->addItem(it);
    styleItem(it);
    return it;
}

void DrawingDialog::addShape(Tool kind, const QList<QPointF>& points, const QString& text) {
    makeItem(kind, points, text);
}

// ---------------------------------------------------------------- saving and loading

static QJsonArray pt(QPointF p) { return QJsonArray{std::round(p.x() * 10) / 10, std::round(p.y() * 10) / 10}; }

QString DrawingDialog::json() const {
    QJsonArray shapes;
    QList<QGraphicsItem*> items = m_scene->items(Qt::AscendingOrder);
    for (QGraphicsItem* it : items) {
        if (!it->data(KindKey).isValid()) continue;
        Tool k = Tool(it->data(KindKey).toInt());
        QJsonObject o;
        o["k"] = int(k);
        QJsonArray pts;
        QPen pen;
        QBrush brush;
        if (auto* l = dynamic_cast<QGraphicsLineItem*>(it)) {
            pts << pt(it->mapToScene(l->line().p1())) << pt(it->mapToScene(l->line().p2()));
            pen = l->pen();
        } else if (auto* r = dynamic_cast<QGraphicsRectItem*>(it)) {
            pts << pt(it->mapToScene(r->rect().topLeft())) << pt(it->mapToScene(r->rect().bottomRight()));
            pen = r->pen(); brush = r->brush();
        } else if (auto* e = dynamic_cast<QGraphicsEllipseItem*>(it)) {
            pts << pt(it->mapToScene(e->rect().topLeft())) << pt(it->mapToScene(e->rect().bottomRight()));
            pen = e->pen(); brush = e->brush();
        } else if (auto* p = dynamic_cast<QGraphicsPolygonItem*>(it)) {
            for (QPointF q : p->polygon()) pts << pt(it->mapToScene(q));
            pen = p->pen(); brush = p->brush();
        } else if (auto* pa = dynamic_cast<QGraphicsPathItem*>(it)) {
            const QPainterPath& path = pa->path();
            for (int i = 0; i < path.elementCount(); ++i) pts << pt(it->mapToScene(QPointF(path.elementAt(i))));
            pen = pa->pen();
        } else if (auto* t = dynamic_cast<QGraphicsTextItem*>(it)) {
            pts << pt(it->mapToScene(QPointF(0, 0)));
            o["text"] = t->toPlainText();
            o["font"] = t->font().toString();
            pen = QPen(t->defaultTextColor());
        }
        o["pts"] = pts;
        o["pen"] = pen.color().name();
        o["pw"] = pxToPt(pen.widthF());
        o["fill"] = brush.style() == Qt::NoBrush ? QString() : brush.color().name();
        shapes << o;
    }
    QJsonObject root;
    root["w"] = m_w->value();
    root["h"] = m_h->value();
    root["shapes"] = shapes;
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

void DrawingDialog::load(const QString& json) {
    QJsonObject root = QJsonDocument::fromJson(json.toUtf8()).object();
    if (root.isEmpty()) return;
    m_w->setValue(root["w"].toDouble(3));
    m_h->setValue(root["h"].toDouble(2));
    resizeCanvas();
    const QColor pen0 = m_pen, fill0 = m_fill;
    const bool none0 = m_noFill;
    const double w0 = m_width;
    const QFont f0 = m_font;
    for (const QJsonValue& v : root["shapes"].toArray()) {
        QJsonObject o = v.toObject();
        QList<QPointF> pts;
        for (const QJsonValue& p : o["pts"].toArray()) pts << QPointF(p.toArray()[0].toDouble(), p.toArray()[1].toDouble());
        m_pen = QColor(o["pen"].toString("#000000"));
        m_width = o["pw"].toDouble(1.5);
        QString fill = o["fill"].toString();
        m_noFill = fill.isEmpty();
        if (!fill.isEmpty()) m_fill = QColor(fill);
        if (o.contains("font")) m_font.fromString(o["font"].toString());
        makeItem(Tool(o["k"].toInt()), pts, o["text"].toString());
    }
    m_pen = pen0; m_fill = fill0; m_noFill = none0; m_width = w0; m_font = f0;
}

QImage DrawingDialog::image(double scale) const {
    QRectF r = m_scene->sceneRect();
    QImage img((r.size() * scale).toSize(), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QList<QGraphicsItem*> sel = m_scene->selectedItems();
    for (QGraphicsItem* it : sel) it->setSelected(false);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    m_scene->render(&p, QRectF(QPointF(0, 0), img.size()), r);
    p.end();
    for (QGraphicsItem* it : sel) it->setSelected(true);
    return img;
}

QImage DrawingDialog::render(const QString& json, double scale) {
    DrawingDialog d(json);
    return d.image(scale);
}

QSizeF DrawingDialog::inches(const QString& json) {
    QJsonObject root = QJsonDocument::fromJson(json.toUtf8()).object();
    return {root["w"].toDouble(3), root["h"].toDouble(2)};
}
