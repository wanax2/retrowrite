#pragma once
#include <QString>
#include <QStringList>
#include <QList>
#include <QColor>
#include <QJsonArray>
#include <QJsonObject>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextListFormat>

// A named paragraph style, Ami Pro style-sheet fashion.
struct ParaStyle {
    QString name;
    QString font = "Times New Roman";
    double size = 12;          // points
    bool bold = false, italic = false, underline = false;
    QColor color = Qt::black;
    Qt::Alignment align = Qt::AlignLeft;
    double left = 0;           // inches
    double first = 0;          // inches (negative = hanging)
    double sb = 0, sa = 6;     // points above / below
    double lh = 1.15;          // line spacing multiple
    QString bullet = "none";   // none, disc, circle, square, decimal, alpha, roman
    QString next;              // style applied after Enter on an empty new paragraph
    QString key;               // F2..F12
    int lvl = 0;               // outline level, 0 = body
    QString parent;            // style this one is based on (hierarchical style sheets)

    bool isList() const { return bullet != "none"; }
    QTextBlockFormat blockFormat() const;
    QTextCharFormat charFormat() const;
    QTextListFormat listFormat() const;
    int listIndent() const;

    QJsonObject toJson() const;
    static ParaStyle fromJson(const QJsonObject& o);
};

class StyleSheet {
public:
    QList<ParaStyle> styles;

    static StyleSheet defaults();         // Ami Pro-style flat sheet
    static StyleSheet scribeDefaults();   // DeScribe-style tree, rooted at "Document"
    static QStringList functionKeys();

    ParaStyle* find(const QString& name);
    const ParaStyle* find(const QString& name) const;
    const ParaStyle& bodyText() const;
    QStringList namesByKey() const;
    QString styleForKey(const QString& key) const;
    QString freeKey() const;
    void set(const ParaStyle& s);   // add or replace; steals the F-key from others
    void ensureDefaults();

    // ---- hierarchy ----
    QString path(const QString& name) const;          // "\Document\Hanging indent"
    QStringList children(const QString& name) const;  // direct children, in sheet order
    QStringList roots() const;
    bool isAncestor(const QString& maybeAncestor, const QString& name) const;
    // Applies a change of `before` -> `after` to every descendant: attributes the descendant
    // inherited unchanged from its parent follow the parent. Returns (old, new) pairs of every
    // style that changed, `after` included, so the document can be restyled.
    QList<QPair<ParaStyle, ParaStyle>> modify(const ParaStyle& before, const ParaStyle& after);
    void remove(const QString& name);                  // children move up to the removed style's parent
    // The style this sheet uses for a role: body, single, title, subhead, bullet, bullet2, number
    QString roleStyle(const QString& role) const;

    QJsonArray toJson() const;
    static StyleSheet fromJson(const QJsonArray& a);
};

QString alignName(Qt::Alignment a);
Qt::Alignment alignFromName(const QString& s);
