#include "Icons.h"
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QFontMetricsF>

namespace {
const QColor kInk(34, 34, 34), kBlue(45, 79, 158), kNavy(31, 58, 122), kGold(184, 134, 11), kRed(176, 32, 32), kGreen(42, 138, 58);

void lines(QPainter& p, std::initializer_list<QLineF> ls, const QColor& c, double w = 1.6) {
    p.setPen(QPen(c, w, Qt::SolidLine, Qt::FlatCap));
    for (auto& l : ls) p.drawLine(l);
}
void text(QPainter& p, const QRectF& r, const QString& t, const QString& fam, double pt, bool bold, bool italic, const QColor& c) {
    QFont f(fam);
    f.setPixelSize(int(pt));
    f.setBold(bold);
    f.setItalic(italic);
    p.setFont(f);
    p.setPen(c);
    p.drawText(r, Qt::AlignCenter, t);
}

void draw(QPainter& p, const QString& id) {
    p.setRenderHint(QPainter::Antialiasing);
    if (id == "new") {
        QPainterPath path; path.moveTo(4, 1.5); path.lineTo(11, 1.5); path.lineTo(14, 4.5); path.lineTo(14, 16.5); path.lineTo(4, 16.5); path.closeSubpath();
        p.setPen(QPen(QColor(51, 51, 51), 1)); p.setBrush(Qt::white); p.drawPath(path);
        p.drawPolyline(QPolygonF({QPointF(11, 1.5), QPointF(11, 4.5), QPointF(14, 4.5)}));
    } else if (id == "open") {
        p.setPen(QPen(QColor(107, 78, 16), 1));
        p.setBrush(QColor(230, 184, 74));
        p.drawPolygon(QPolygonF({QPointF(1.5, 5), QPointF(6.5, 5), QPointF(7.5, 6.5), QPointF(15.5, 6.5), QPointF(15.5, 15), QPointF(1.5, 15)}));
        p.setBrush(QColor(245, 210, 122));
        p.drawPolygon(QPolygonF({QPointF(1.5, 15), QPointF(4, 9), QPointF(17, 9), QPointF(14.5, 15)}));
    } else if (id == "save") {
        p.setPen(QPen(QColor(26, 44, 90), 1)); p.setBrush(kBlue); p.drawRect(QRectF(2, 2, 14, 14));
        p.setPen(Qt::NoPen); p.setBrush(QColor(233, 238, 248)); p.drawRect(QRectF(5, 2.5, 8, 5));
        p.setBrush(QColor(201, 199, 194)); p.drawRect(QRectF(4.5, 10, 9, 6));
        p.setBrush(kBlue); p.drawRect(QRectF(10, 3.3, 2, 3.3));
    } else if (id == "print") {
        p.setPen(QPen(kInk, 1)); p.setBrush(Qt::white); p.drawRect(QRectF(5, 2, 8, 5));
        p.setBrush(QColor(160, 160, 160)); p.drawRoundedRect(QRectF(1.5, 7, 15, 6.5), 1.5, 1.5);
        p.setBrush(Qt::white); p.drawRect(QRectF(5, 11, 8, 5.5));
        lines(p, {QLineF(6.5, 13, 11.5, 13), QLineF(6.5, 15, 10, 15)}, kInk, 0.8);
        p.setPen(Qt::NoPen); p.setBrush(kGreen); p.drawEllipse(QPointF(14, 9), 0.9, 0.9);
    } else if (id == "preview") {
        p.setPen(QPen(kInk, 1)); p.setBrush(Qt::white); p.drawRect(QRectF(2, 1.5, 10, 14));
        lines(p, {QLineF(4, 4.5, 10, 4.5), QLineF(4, 7, 10, 7)}, kBlue, 1);
        p.setPen(QPen(kInk, 1.4)); p.setBrush(QColor(223, 232, 247)); p.drawEllipse(QPointF(11, 11), 3.5, 3.5);
        lines(p, {QLineF(13.5, 13.5, 17, 17)}, kInk, 2.2);
    } else if (id == "cut") {
        p.setPen(QPen(kRed, 1.5)); p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(5, 13.5), 2.4, 2.4); p.drawEllipse(QPointF(13, 13.5), 2.4, 2.4);
        lines(p, {QLineF(6.5, 11.5, 12.5, 2), QLineF(11.5, 11.5, 5.5, 2)}, QColor(51, 51, 51), 1.4);
    } else if (id == "copy") {
        p.setPen(QPen(QColor(51, 51, 51), 1)); p.setBrush(Qt::white); p.drawRect(QRectF(2.5, 2.5, 7, 10));
        p.setPen(QPen(kBlue, 1)); p.drawRect(QRectF(7.5, 5.5, 7, 10));
    } else if (id == "paste") {
        p.setPen(QPen(QColor(107, 78, 16), 1)); p.setBrush(QColor(201, 160, 90)); p.drawRoundedRect(QRectF(2.5, 3, 10, 13), 1, 1);
        p.setBrush(QColor(200, 200, 200)); p.drawRect(QRectF(5, 1.5, 5, 3));
        p.setPen(QPen(kBlue, 1)); p.setBrush(Qt::white); p.drawRect(QRectF(8, 7, 7.5, 9.5));
    } else if (id == "undo") {
        QPainterPath path; path.moveTo(5, 6.5); path.lineTo(11.5, 6.5); path.arcTo(QRectF(7.5, 6.5, 8, 8), 90, -180); path.lineTo(6, 14.5);
        p.setPen(QPen(kBlue, 2)); p.setBrush(Qt::NoBrush); p.drawPath(path);
        p.setPen(Qt::NoPen); p.setBrush(kBlue); p.drawPolygon(QPolygonF({QPointF(1.5, 6.5), QPointF(6, 2.5), QPointF(6, 10.5)}));
    } else if (id == "bold") {
        text(p, QRectF(0, 0, 18, 18), "B", "Arial", 14, true, false, QColor(17, 17, 17));
    } else if (id == "italic") {
        text(p, QRectF(0, 0, 18, 18), "I", "Times New Roman", 15, true, true, QColor(17, 17, 17));
    } else if (id == "underline") {
        text(p, QRectF(0, -1.5, 18, 18), "U", "Arial", 13, false, false, QColor(17, 17, 17));
        lines(p, {QLineF(4, 15.8, 14, 15.8)}, QColor(17, 17, 17), 1.4);
    } else if (id == "left") {
        lines(p, {QLineF(2, 3.5, 16, 3.5), QLineF(2, 7, 11, 7), QLineF(2, 10.5, 16, 10.5), QLineF(2, 14, 11, 14)}, kInk);
    } else if (id == "center") {
        lines(p, {QLineF(2, 3.5, 16, 3.5), QLineF(4.5, 7, 13.5, 7), QLineF(2, 10.5, 16, 10.5), QLineF(4.5, 14, 13.5, 14)}, kInk);
    } else if (id == "right") {
        lines(p, {QLineF(2, 3.5, 16, 3.5), QLineF(7, 7, 16, 7), QLineF(2, 10.5, 16, 10.5), QLineF(7, 14, 16, 14)}, kInk);
    } else if (id == "justify") {
        lines(p, {QLineF(2, 3.5, 16, 3.5), QLineF(2, 7, 16, 7), QLineF(2, 10.5, 16, 10.5), QLineF(2, 14, 16, 14)}, kInk);
    } else if (id == "bullet") {
        p.setPen(Qt::NoPen); p.setBrush(kGold); p.drawEllipse(QPointF(3.5, 5), 1.7, 1.7); p.drawEllipse(QPointF(3.5, 12), 1.7, 1.7);
        lines(p, {QLineF(7, 5, 16, 5), QLineF(7, 12, 16, 12)}, kInk);
    } else if (id == "number") {
        text(p, QRectF(0, 1, 6, 8), "1", "Arial", 8, true, false, kGold);
        text(p, QRectF(0, 9, 6, 8), "2", "Arial", 8, true, false, kGold);
        lines(p, {QLineF(7, 5.5, 16, 5.5), QLineF(7, 13, 16, 13)}, kInk);
    } else if (id == "frame") {
        p.setPen(QPen(QColor(153, 153, 153), 1, Qt::DashLine)); p.setBrush(Qt::white); p.drawRect(QRectF(2, 2, 14, 14));
        p.setPen(QPen(kNavy, 1.3)); p.setBrush(QColor(241, 234, 210)); p.drawRect(QRectF(8, 5, 7, 8));
        lines(p, {QLineF(3.5, 5, 6.5, 5), QLineF(3.5, 8, 6.5, 8), QLineF(3.5, 11, 6.5, 11), QLineF(3.5, 14, 14.5, 14)}, QColor(110, 110, 110), 1);
    } else if (id == "picture") {
        p.setPen(QPen(kInk, 1)); p.setBrush(QColor(214, 230, 245)); p.drawRect(QRectF(1.5, 3, 15, 12));
        p.setPen(Qt::NoPen); p.setBrush(QColor(230, 184, 74)); p.drawEllipse(QPointF(12.5, 6.5), 1.6, 1.6);
        p.setBrush(kGreen); p.drawPolygon(QPolygonF({QPointF(2, 14.5), QPointF(7, 8), QPointF(11, 14.5)}));
        p.setBrush(QColor(30, 110, 50)); p.drawPolygon(QPolygonF({QPointF(8, 14.5), QPointF(11.5, 10), QPointF(16, 14.5)}));
    } else if (id == "table") {
        p.setPen(QPen(QColor(51, 51, 51), 1)); p.setBrush(Qt::white); p.drawRect(QRectF(2, 3, 14, 12));
        p.setPen(Qt::NoPen); p.setBrush(QColor(45, 79, 158, 90)); p.drawRect(QRectF(2, 3, 14, 4));
        lines(p, {QLineF(2, 7, 16, 7), QLineF(2, 11, 16, 11), QLineF(6.7, 3, 6.7, 15), QLineF(11.3, 3, 11.3, 15)}, QColor(51, 51, 51), 1);
    } else if (id == "date") {
        p.setPen(QPen(kInk, 1)); p.setBrush(Qt::white); p.drawRect(QRectF(2, 3.5, 14, 12));
        p.setPen(Qt::NoPen); p.setBrush(kRed); p.drawRect(QRectF(2, 3.5, 14, 3.5));
        text(p, QRectF(2, 7, 14, 8.5), "31", "Arial", 7, true, false, QColor(17, 17, 17));
    } else if (id == "find") {
        p.setPen(QPen(QColor(51, 51, 51), 1.5)); p.setBrush(QColor(223, 232, 247)); p.drawEllipse(QPointF(7.5, 7.5), 4.5, 4.5);
        lines(p, {QLineF(11, 11, 16, 16)}, QColor(51, 51, 51), 2.2);
    } else if (id == "styles") {
        p.setPen(QPen(kInk, 1)); p.setBrush(Qt::white); p.drawRect(QRectF(2, 2, 14, 14));
        p.setPen(Qt::NoPen); p.setBrush(kNavy); p.drawRect(QRectF(2, 2, 14, 3));
        lines(p, {QLineF(4, 8, 14, 8), QLineF(4, 11, 11, 11), QLineF(4, 14, 13, 14)}, QColor(85, 85, 85), 1.3);
    } else if (id == "mode") {
        p.setPen(QPen(kInk, 1)); p.setBrush(Qt::white); p.drawRect(QRectF(4, 1.5, 10, 15));
        lines(p, {QLineF(6, 5, 12, 5), QLineF(6, 8, 12, 8), QLineF(6, 11, 10, 11)}, kBlue, 1.2);
    } else if (id == "revision") {
        text(p, QRectF(0, -2, 18, 12), "ab", "Arial", 9, true, false, kBlue);
        lines(p, {QLineF(2.5, 9.5, 15.5, 9.5)}, kBlue, 1);
        text(p, QRectF(0, 7, 18, 11), "cd", "Arial", 9, true, false, kRed);
        lines(p, {QLineF(3, 12.8, 15, 12.8)}, kRed, 1.2);
    } else if (id == "merge") {
        p.setPen(QPen(kInk, 1)); p.setBrush(Qt::white); p.drawRect(QRectF(1.5, 4, 11, 8));
        lines(p, {QLineF(1.5, 4, 7, 8.5), QLineF(7, 8.5, 12.5, 4)}, kInk, 1);
        p.setPen(QPen(kBlue, 1)); p.setBrush(QColor(222, 226, 232)); p.drawRect(QRectF(8, 10, 8.5, 6));
        text(p, QRectF(8, 10, 8.5, 6), "«»", "Arial", 6, true, false, kNavy);
    } else if (id == "infobox") {
        p.setPen(QPen(kInk, 1)); p.setBrush(QColor(236, 236, 236)); p.drawRect(QRectF(1.5, 2.5, 15, 13));
        p.setPen(Qt::NoPen); p.setBrush(kNavy); p.drawRect(QRectF(1.5, 2.5, 15, 3));
        p.setBrush(QColor(255, 255, 255)); p.drawRect(QRectF(3, 7, 4, 2.5)); p.drawRect(QRectF(7.5, 7, 4, 2.5));
        p.setBrush(kGold); p.drawRect(QRectF(12, 7, 3.5, 2.5));
        lines(p, {QLineF(3.5, 12, 14.5, 12), QLineF(3.5, 14, 11, 14)}, QColor(90, 90, 90), 1);
    } else if (id == "fullpage") {
        p.setPen(QPen(kInk, 1)); p.setBrush(Qt::white); p.drawRect(QRectF(4, 1.5, 10, 15));
        lines(p, {QLineF(6, 4, 12, 4), QLineF(6, 6, 12, 6), QLineF(6, 8, 12, 8), QLineF(6, 10, 10, 10), QLineF(6, 12, 12, 12)}, kBlue, 0.8);
        p.setPen(QPen(kRed, 1.2)); p.setBrush(Qt::NoBrush); p.drawRect(QRectF(2.5, 0.5, 13, 17));
    } else if (id == "fastformat") {
        p.setPen(QPen(kInk, 1)); p.setBrush(kGold); p.drawRoundedRect(QRectF(2, 2, 12, 5), 1, 1);
        p.setBrush(QColor(140, 90, 40)); p.drawRect(QRectF(7, 7, 2, 4)); p.drawRect(QRectF(6.5, 11, 3, 6));
        p.setPen(Qt::NoPen); p.setBrush(kBlue); p.drawRect(QRectF(14, 3, 2.5, 3));
    } else if (id == "rowins" || id == "colins" || id == "rowdel" || id == "coldel") {
        p.setPen(QPen(QColor(51, 51, 51), 1)); p.setBrush(Qt::white); p.drawRect(QRectF(1.5, 3, 12, 12));
        lines(p, {QLineF(1.5, 7, 13.5, 7), QLineF(1.5, 11, 13.5, 11), QLineF(5.5, 3, 5.5, 15), QLineF(9.5, 3, 9.5, 15)}, QColor(51, 51, 51), 1);
        p.setPen(Qt::NoPen); p.setBrush(QColor(45, 79, 158, 110));
        if (id.startsWith("row")) p.drawRect(QRectF(1.5, 7, 12, 4)); else p.drawRect(QRectF(5.5, 3, 4, 12));
        bool del = id.endsWith("del");
        p.setPen(QPen(del ? kRed : kGreen, 2.2));
        p.drawLine(QPointF(13, 14.5), QPointF(17.5, 14.5));
        if (!del) p.drawLine(QPointF(15.25, 12.25), QPointF(15.25, 16.75));
    } else if (id == "connect") {
        p.setPen(QPen(QColor(51, 51, 51), 1)); p.setBrush(Qt::white); p.drawRect(QRectF(1.5, 4, 15, 10));
        lines(p, {QLineF(6.5, 4, 6.5, 14), QLineF(11.5, 4, 11.5, 14)}, QColor(160, 160, 160), 1);
        p.setPen(QPen(kBlue, 1.6)); p.drawLine(QPointF(4, 9), QPointF(14, 9));
        p.drawLine(QPointF(4, 9), QPointF(6, 7)); p.drawLine(QPointF(4, 9), QPointF(6, 11));
        p.drawLine(QPointF(14, 9), QPointF(12, 7)); p.drawLine(QPointF(14, 9), QPointF(12, 11));
    } else if (id == "sum") {
        text(p, QRectF(0, 0, 18, 18), QString::fromUtf8("\u03A3"), "Times New Roman", 16, true, false, kNavy);
    } else if (id == "spell") {
        text(p, QRectF(0, 0, 18, 11), "abc", "Arial", 8, true, false, kInk);
        p.setPen(QPen(kGreen, 2)); p.setBrush(Qt::NoBrush);
        p.drawPolyline(QPolygonF({QPointF(3, 13), QPointF(6, 16), QPointF(15, 10)}));
    } else if (id == "thesaurus") {
        // an open book
        p.setPen(QPen(kInk, 1)); p.setBrush(QColor(250, 246, 230));
        p.drawPolygon(QPolygonF({QPointF(1.5, 4), QPointF(8.5, 5.5), QPointF(8.5, 16), QPointF(1.5, 14.5)}));
        p.drawPolygon(QPolygonF({QPointF(16.5, 4), QPointF(9.5, 5.5), QPointF(9.5, 16), QPointF(16.5, 14.5)}));
        p.setPen(QPen(kNavy, 1));
        for (double y : {8.0, 10.5, 13.0}) { p.drawLine(QPointF(3, y), QPointF(7, y + 0.7)); p.drawLine(QPointF(11, y + 0.7), QPointF(15, y)); }
    } else if (id == "draw") {
        p.setPen(QPen(kInk, 1)); p.setBrush(QColor(255, 220, 90));
        p.drawRect(QRectF(1.5, 7.5, 8, 8));
        p.setBrush(QColor(120, 170, 230));
        p.drawEllipse(QRectF(7.5, 2.5, 9, 9));
        p.setPen(QPen(QColor(200, 40, 40), 1.6));
        p.drawLine(QPointF(10, 16.5), QPointF(16.5, 13));
    }
}
} // namespace

QIcon smartIcon(const QString& id) {
    QIcon icon;
    for (int scale : {1, 2}) {
        QPixmap pm(18 * scale, 18 * scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.scale(scale, scale);
        draw(p, id);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

QIcon appIcon() {
    QIcon icon;
    for (int s : {16, 32, 48, 64, 256}) {
        QPixmap pm(s, s);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(s / 16.0, s / 16.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(217, 165, 32));
        p.drawRoundedRect(QRectF(0.5, 0.5, 15, 15), 1.5, 1.5);
        p.setPen(QPen(QColor(31, 58, 122), 1.8, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.drawPolyline(QPolygonF({QPointF(4, 12.5), QPointF(8, 3), QPointF(12, 12.5)}));
        p.drawLine(QPointF(5.6, 9), QPointF(10.4, 9));
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

// ============================================================================
// Classic button-bar icons: 24x24, heavy outlines and saturated flat colors,
// in the spirit of early-'90s OS/2 word processors. All drawn here, no bitmaps.
// ============================================================================
namespace {
const QColor cBlk(0, 0, 0), cTeal(0, 128, 128), cMag(208, 0, 160), cYel(255, 230, 0), cRed(220, 0, 0),
    cBlu(0, 0, 200), cCyn(0, 190, 200), cWht(255, 255, 255), cGry(160, 160, 160);

void page(QPainter& p, const QRectF& r, const QColor& fill = Qt::white) {
    QPainterPath path;
    path.moveTo(r.left(), r.top());
    path.lineTo(r.right() - 4, r.top());
    path.lineTo(r.right(), r.top() + 4);
    path.lineTo(r.right(), r.bottom());
    path.lineTo(r.left(), r.bottom());
    path.closeSubpath();
    p.setPen(QPen(cBlk, 1.2));
    p.setBrush(fill);
    p.drawPath(path);
}
void textLines(QPainter& p, double x, double y, double w, int n, const QColor& c, double step = 2.6, bool ragged = true) {
    p.setPen(QPen(c, 1.3, Qt::SolidLine, Qt::FlatCap));
    for (int i = 0; i < n; ++i) p.drawLine(QPointF(x, y + i * step), QPointF(x + ((ragged && i % 3 == 2) ? w * 0.6 : w), y + i * step));
}
void folder(QPainter& p, double x, double y) {
    p.setPen(QPen(cBlk, 1.2));
    p.setBrush(cYel);
    p.drawPolygon(QPolygonF({QPointF(x, y + 3), QPointF(x + 5, y + 3), QPointF(x + 6.5, y + 5), QPointF(x + 13, y + 5),
                             QPointF(x + 13, y + 13), QPointF(x, y + 13)}));
}
void arrow(QPainter& p, QPointF a, QPointF b, const QColor& c) {
    p.setPen(QPen(c, 2.2, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(a, b);
    QLineF l(b, a);
    QLineF h1 = l; h1.setLength(4.5); h1.setAngle(l.angle() + 35);
    QLineF h2 = l; h2.setLength(4.5); h2.setAngle(l.angle() - 35);
    p.drawLine(h1); p.drawLine(h2);
}
void bigLetter(QPainter& p, const QString& t, const QString& fam, const QColor& fill, bool italic = false, const QRectF& r = QRectF(0, 0, 24, 24), int px = 20) {
    QFont f(fam);
    f.setPixelSize(px);
    f.setBold(true);
    f.setItalic(italic);
    QPainterPath path;
    QFontMetricsF fm(f);
    double w = fm.horizontalAdvance(t);
    path.addText(r.center().x() - w / 2, r.center().y() + fm.ascent() / 2 - 2, f, t);
    p.setPen(QPen(cBlk, 1.0));
    p.setBrush(fill);
    p.drawPath(path);
}
void scroll(QPainter& p) {
    p.setPen(QPen(cBlk, 1.2));
    p.setBrush(cWht);
    p.drawRoundedRect(QRectF(4, 2, 16, 20), 3, 3);
    p.drawArc(QRectF(2, 18, 5, 5), 0, 360 * 16);
}
void alignBars(QPainter& p, int mode, const QColor& bg) {
    p.setPen(QPen(cBlk, 1.2));
    p.setBrush(bg);
    p.drawRect(QRectF(4, 2, 16, 20));
    p.setPen(QPen(cWht, 1.6, Qt::SolidLine, Qt::FlatCap));
    double rows[] = {6, 9.5, 13, 16.5};
    double lens[] = {12, 8, 12, 7};
    for (int i = 0; i < 4; ++i) {
        double len = mode == 3 ? 12 : lens[i];
        double x = mode == 0 ? 6 : mode == 1 ? 18 - len : mode == 2 ? 12 - len / 2 : 6;
        p.drawLine(QPointF(x, rows[i]), QPointF(x + len, rows[i]));
    }
}

void drawClassic(QPainter& p, const QString& id) {
    p.setRenderHint(QPainter::Antialiasing);
    if (id == "palette") {
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cGry); p.drawRect(QRectF(2, 2, 20, 20));
        p.setBrush(cWht); p.drawRect(QRectF(4, 6, 16, 14));
        p.setPen(QPen(cBlk, 1)); p.drawLine(QPointF(6, 9), QPointF(6, 18)); p.drawLine(QPointF(6, 12), QPointF(10, 12)); p.drawLine(QPointF(6, 16), QPointF(10, 16));
        p.setBrush(cMag); p.drawRect(QRectF(11, 10, 7, 4)); p.setBrush(cCyn); p.drawRect(QRectF(11, 14.5, 7, 4));
    } else if (id == "textframe") {
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cWht); p.drawRect(QRectF(2, 2, 20, 20));
        bigLetter(p, "T", "Times New Roman", cBlu);
    } else if (id == "picframe") {
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cWht); p.drawRect(QRectF(2, 2, 20, 20));
        p.setPen(QPen(cBlu, 1.4)); p.drawLine(QPointF(3, 3), QPointF(21, 21)); p.drawLine(QPointF(21, 3), QPointF(3, 21));
    } else if (id == "closewin") {
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cWht); p.drawRect(QRectF(2, 3, 20, 18));
        p.setBrush(cMag); p.drawRect(QRectF(2, 3, 20, 4));
        p.setPen(QPen(cRed, 1.8)); p.setBrush(cWht); p.drawRect(QRectF(11, 11, 8, 8)); p.drawLine(QPointF(11, 11), QPointF(19, 19)); p.drawLine(QPointF(19, 11), QPointF(11, 19));
    } else if (id == "new") {
        page(p, QRectF(5, 2, 14, 20)); textLines(p, 7.5, 7, 9, 5, cTeal);
    } else if (id == "open") {
        page(p, QRectF(11, 1, 9, 12)); textLines(p, 13, 4.5, 5, 3, cTeal, 2.4, false);
        folder(p, 2, 8); arrow(p, QPointF(8, 9), QPointF(13, 3), cRed);
    } else if (id == "save") {
        page(p, QRectF(11, 1, 9, 12)); textLines(p, 13, 4.5, 5, 3, cTeal, 2.4, false);
        folder(p, 2, 8); arrow(p, QPointF(14, 7), QPointF(7, 10.5), cRed);
    } else if (id == "saveas") {
        p.setPen(QPen(cBlk, 1, Qt::DotLine)); p.setBrush(cWht); p.drawRect(QRectF(11, 1, 9, 12));
        folder(p, 2, 8); arrow(p, QPointF(14, 7), QPointF(7, 10.5), cRed);
    } else if (id == "print" || id == "printpage") {
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cWht); p.drawRect(QRectF(7, 2, 10, 8));
        p.setBrush(QColor(0, 150, 150)); p.drawRoundedRect(QRectF(2, 9, 20, 10), 2, 2);
        p.setBrush(QColor(0, 110, 110)); p.drawRect(QRectF(4, 17, 16, 4));
        p.setBrush(cWht); p.drawRect(QRectF(6, 13, 12, 3));
        if (id == "printpage") { p.setPen(QPen(cYel, 2.2)); p.drawLine(QPointF(14, 3), QPointF(21, 9)); p.setPen(QPen(cBlk, 1)); p.drawLine(QPointF(13, 2), QPointF(20, 8)); }
    } else if (id == "draft") {
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cWht); p.drawRect(QRectF(3, 2, 18, 20));
        textLines(p, 5, 5, 6, 6, cBlk, 2.8, false); textLines(p, 13, 5, 6, 6, cBlk, 2.8, false);
    } else if (id == "table") {
        p.setPen(QPen(cBlk, 1)); p.setBrush(cWht); p.drawRect(QRectF(2, 2, 20, 20));
        for (int i = 1; i < 5; ++i) { p.drawLine(QPointF(2 + i * 4, 2), QPointF(2 + i * 4, 22)); p.drawLine(QPointF(2, 2 + i * 4), QPointF(22, 2 + i * 4)); }
        p.setPen(QPen(cRed, 1.2)); p.setBrush(Qt::NoBrush); p.drawRect(QRectF(2, 2, 20, 20));
    } else if (id == "search") {
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cCyn);
        p.drawEllipse(QPointF(7, 14), 5, 5); p.drawEllipse(QPointF(17, 14), 5, 5);
        p.setBrush(cBlk); p.drawRect(QRectF(9, 7, 6, 5));
        p.setBrush(cWht); p.drawEllipse(QPointF(6, 13), 1.5, 1.5); p.drawEllipse(QPointF(16, 13), 1.5, 1.5);
    } else if (id == "preview") {
        p.setPen(QPen(cBlk, 2)); p.setBrush(cWht); p.drawEllipse(QPointF(10, 10), 7, 7);
        p.setPen(QPen(cBlu, 1.2)); p.drawArc(QRectF(5.5, 5.5, 9, 9), 100 * 16, 80 * 16);
        p.setPen(QPen(cBlk, 3.5, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPointF(15.5, 15.5), QPointF(21, 21));
    } else if (id == "searchnext") {
        arrow(p, QPointF(3, 8), QPointF(21, 8), cRed); arrow(p, QPointF(21, 16), QPointF(3, 16), cBlu);
    } else if (id == "cut") {
        p.setPen(QPen(cBlu, 1.6)); p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(5, 7), 3, 2.5); p.drawEllipse(QPointF(5, 17), 3, 2.5);
        p.drawLine(QPointF(7.5, 8.5), QPointF(21, 15)); p.drawLine(QPointF(7.5, 15.5), QPointF(21, 9));
        p.setPen(QPen(cBlu, 1, Qt::DashLine)); p.drawLine(QPointF(10, 21), QPointF(23, 21));
    } else if (id == "copy") {
        page(p, QRectF(3, 2, 11, 14)); textLines(p, 5, 6, 6, 3, cBlk, 2.6, false);
        page(p, QRectF(9, 8, 11, 14)); textLines(p, 11, 12, 6, 3, cBlk, 2.6, false);
    } else if (id == "paste") {
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cYel); p.drawRect(QRectF(2, 10, 20, 11));
        bigLetter(p, "P", "Arial", cBlk, false, QRectF(2, 10, 20, 11), 9);
        p.setPen(QPen(cBlu, 2)); p.drawLine(QPointF(12, 1), QPointF(12, 9)); p.drawLine(QPointF(8, 5), QPointF(16, 5));
        arrow(p, QPointF(6, 2), QPointF(6, 8), cRed);
    } else if (id == "marks") {
        bigLetter(p, QString::fromUtf8("¶"), "Times New Roman", cBlu, false, QRectF(0, 0, 24, 24), 22);
    } else if (id == "left") { alignBars(p, 0, cTeal);
    } else if (id == "right") { alignBars(p, 1, cTeal);
    } else if (id == "center") { alignBars(p, 2, cTeal);
    } else if (id == "justify") { alignBars(p, 3, cTeal);
    } else if (id == "bold") { scroll(p); bigLetter(p, "B", "Arial", cBlu, false, QRectF(3, 1, 18, 20), 15);
    } else if (id == "italic") { scroll(p); bigLetter(p, "I", "Times New Roman", cBlu, true, QRectF(3, 1, 18, 20), 16);
    } else if (id == "underline") {
        scroll(p); bigLetter(p, "U", "Arial", cBlu, false, QRectF(3, 0, 18, 18), 13);
        p.setPen(QPen(cBlk, 1.4)); p.drawLine(QPointF(8, 17), QPointF(16, 17));
    } else if (id == "font") {
        bigLetter(p, "F", "Arial", cMag, false, QRectF(0, 0, 24, 24), 23);
    } else if (id == "pagedef") {
        bigLetter(p, "P", "Times New Roman", cMag, false, QRectF(0, 0, 15, 24), 20);
        p.setPen(Qt::NoPen); p.setBrush(cBlk);
        p.drawPolygon(QPolygonF({QPointF(19, 3), QPointF(23, 9), QPointF(15, 9)}));
        p.drawPolygon(QPolygonF({QPointF(19, 21), QPointF(23, 15), QPointF(15, 15)}));
        p.drawRect(QRectF(18, 8, 2, 8));
    } else if (id == "outline" || id == "wysiwyg" || id == "layout") {
        QColor fill = id == "outline" ? cWht : id == "wysiwyg" ? cWht : cMag;
        p.setPen(QPen(cMag, 1.6)); p.setBrush(fill); p.drawRect(QRectF(4, 2, 16, 20));
        QColor lc = id == "layout" ? cWht : cMag;
        if (id == "outline") { textLines(p, 7, 6, 10, 2, lc, 3, false); textLines(p, 10, 12, 7, 3, lc, 3, false); }
        else textLines(p, 7, 6, 10, 5, lc, 3, false);
    } else if (id == "ruler") {
        p.setPen(QPen(cBlk, 1)); p.setBrush(cYel); p.drawRect(QRectF(1, 3, 22, 9));
        for (int i = 0; i < 5; ++i) p.drawLine(QPointF(3 + i * 4.5, 3), QPointF(3 + i * 4.5, i % 2 ? 6 : 8));
        p.setPen(cBlk); QFont f("Arial"); f.setPixelSize(7); f.setBold(true); p.setFont(f);
        p.drawText(QRectF(4, 3, 8, 9), Qt::AlignCenter, "1"); p.drawText(QRectF(13, 3, 8, 9), Qt::AlignCenter, "2");
        p.setBrush(cBlu); p.drawRect(QRectF(15, 15, 6, 7)); p.setBrush(cWht); p.drawRect(QRectF(16.5, 16.5, 3, 2));
    } else if (id == "bullets") {
        p.setPen(Qt::NoPen);
        p.setBrush(cBlu); p.drawEllipse(QPointF(5, 6), 2.6, 2.6);
        p.setBrush(cMag); p.drawEllipse(QPointF(11, 6), 2.6, 2.6);
        p.setBrush(cTeal); p.drawEllipse(QPointF(17, 6), 2.2, 2.2);
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cBlu); p.drawRect(QRectF(13, 13, 8, 9));
        p.setBrush(cWht); p.drawRect(QRectF(15, 15, 4, 2.5));
    } else if (id == "revision") {
        page(p, QRectF(4, 2, 16, 20));
        p.setPen(QPen(cBlu, 1.6)); p.drawLine(QPointF(7, 8), QPointF(17, 8));
        p.setPen(QPen(cRed, 1.6)); p.drawLine(QPointF(7, 13), QPointF(17, 13)); p.drawLine(QPointF(6, 11), QPointF(18, 15));
        p.setPen(QPen(cBlk, 1.3)); p.drawLine(QPointF(7, 18), QPointF(14, 18));
    } else if (id == "merge") {
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cWht); p.drawRect(QRectF(1, 5, 15, 11));
        p.drawLine(QPointF(1, 5), QPointF(8.5, 11)); p.drawLine(QPointF(8.5, 11), QPointF(16, 5));
        p.setBrush(cYel); p.drawRect(QRectF(10, 13, 13, 9));
        p.setPen(cBlk); QFont f("Arial"); f.setPixelSize(8); f.setBold(true); p.setFont(f);
        p.drawText(QRectF(10, 13, 13, 9), Qt::AlignCenter, QString::fromUtf8("«»"));
    } else if (id == "glossary") {
        p.setPen(QPen(cBlk, 1.2)); p.setBrush(cTeal); p.drawRect(QRectF(4, 2, 16, 20));
        p.setBrush(cYel); p.drawRect(QRectF(7, 5, 10, 5));
        p.setPen(QPen(cWht, 1.3)); p.drawLine(QPointF(7, 14), QPointF(17, 14)); p.drawLine(QPointF(7, 17), QPointF(14, 17));
    } else if (id == "undo") {
        QPainterPath path; path.moveTo(7, 8); path.lineTo(15, 8); path.arcTo(QRectF(11, 8, 9, 10), 90, -180); path.lineTo(8, 18);
        p.setPen(QPen(cBlu, 2.6)); p.setBrush(Qt::NoBrush); p.drawPath(path);
        p.setPen(Qt::NoPen); p.setBrush(cBlu); p.drawPolygon(QPolygonF({QPointF(2, 8), QPointF(8, 3), QPointF(8, 13)}));
    }
}
} // namespace

QIcon classicIcon(const QString& id) {
    QIcon icon;
    for (int scale : {1, 2}) {
        QPixmap pm(24 * scale, 24 * scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.scale(scale, scale);
        drawClassic(p, id);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}
