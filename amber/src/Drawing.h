#pragma once
#include <QDialog>
#include <QImage>
#include <QSizeF>

class QGraphicsScene;
class QGraphicsItem;
class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QToolButton;
class DrawView;

// Ami Pro's drawing tool: lines, arrows, boxes, circles, polygons, freehand and text in a frame.
// The shapes are kept as JSON in the picture's format, so the drawing can be opened and changed later.
class DrawingDialog : public QDialog {
    Q_OBJECT
public:
    enum Tool { Select, Line, Arrow, Rect, RoundRect, Ellipse, Polygon, Freehand, Text };
    explicit DrawingDialog(const QString& json = {}, QWidget* parent = nullptr);

    QString json() const;
    QImage image(double scale = 2.0) const;           // the drawing, transparent background
    QSizeF canvasInches() const;
    void setTool(Tool t);
    Tool tool() const { return m_tool; }
    int shapeCount() const;
    // used by the self-test and by tools: add a shape directly
    void addShape(Tool kind, const QList<QPointF>& points, const QString& text = {});

    static QImage render(const QString& json, double scale = 2.0);
    static QSizeF inches(const QString& json);

private:
    friend class DrawView;
    void load(const QString& json);
    QGraphicsItem* makeItem(Tool kind, const QList<QPointF>& pts, const QString& text);
    void styleItem(QGraphicsItem* it);
    void applyStyleToSelection();
    void resizeCanvas();

    Tool m_tool = Select;
    QGraphicsScene* m_scene;
    DrawView* m_view;
    QColor m_pen = Qt::black;
    QColor m_fill = QColor(255, 255, 160);
    bool m_noFill = false;
    double m_width = 1.5;
    QFont m_font;
    QDoubleSpinBox *m_w, *m_h;
    QCheckBox* m_snap;
    QCheckBox* m_noFillBox;
    QToolButton *m_penBtn, *m_fillBtn;
    QComboBox* m_widthBox;
    QList<QToolButton*> m_toolBtns;
};
