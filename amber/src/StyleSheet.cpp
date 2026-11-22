#include "StyleSheet.h"
#include "Common.h"
#include <algorithm>
#include <cmath>

QString alignName(Qt::Alignment a) {
    if (a & Qt::AlignHCenter) return "center";
    if (a & Qt::AlignRight) return "right";
    if (a & Qt::AlignJustify) return "justify";
    return "left";
}
Qt::Alignment alignFromName(const QString& s) {
    if (s == "center") return Qt::AlignHCenter;
    if (s == "right") return Qt::AlignRight;
    if (s == "justify") return Qt::AlignJustify;
    return Qt::AlignLeft;
}

QTextBlockFormat ParaStyle::blockFormat() const {
    QTextBlockFormat bf;
    bf.setAlignment(align);
    bf.setTopMargin(ptToPx(sb));
    bf.setBottomMargin(ptToPx(sa));
    if (isList()) {
        bf.setLeftMargin(0);
        bf.setTextIndent(0);
    } else {
        bf.setLeftMargin(inToPx(left));
        bf.setTextIndent(inToPx(first));
    }
    bf.setLineHeight(lh * 100.0, QTextBlockFormat::ProportionalHeight);
    bf.setHeadingLevel(lvl);
    bf.setProperty(Prop::StyleName, name);
    return bf;
}

QTextCharFormat ParaStyle::charFormat() const {
    QTextCharFormat cf;
    cf.setFontFamilies(QStringList{font});
    cf.setFontPointSize(size);
    cf.setFontWeight(bold ? QFont::Bold : QFont::Normal);
    cf.setFontItalic(italic);
    cf.setFontUnderline(underline);
    cf.setForeground(color);
    return cf;
}

int ParaStyle::listIndent() const {
    return std::max(1, int(std::lround(left / 0.25)));
}

QTextListFormat ParaStyle::listFormat() const {
    QTextListFormat lf;
    QTextListFormat::Style s = QTextListFormat::ListDisc;
    if (bullet == "circle") s = QTextListFormat::ListCircle;
    else if (bullet == "square") s = QTextListFormat::ListSquare;
    else if (bullet == "decimal") s = QTextListFormat::ListDecimal;
    else if (bullet == "alpha") s = QTextListFormat::ListLowerAlpha;
    else if (bullet == "roman") s = QTextListFormat::ListLowerRoman;
    lf.setStyle(s);
    lf.setIndent(listIndent());
    lf.setProperty(Prop::StyleName, name);
    return lf;
}

QJsonObject ParaStyle::toJson() const {
    QJsonObject o;
    o["name"] = name; o["font"] = font; o["size"] = size;
    o["bold"] = bold; o["italic"] = italic; o["underline"] = underline;
    o["color"] = color.name(); o["align"] = alignName(align);
    o["left"] = left; o["first"] = first; o["sb"] = sb; o["sa"] = sa; o["lh"] = lh;
    o["bullet"] = bullet; o["next"] = next; o["key"] = key; o["lvl"] = lvl;
    if (!parent.isEmpty()) o["parent"] = parent;
    return o;
}

ParaStyle ParaStyle::fromJson(const QJsonObject& o) {
    ParaStyle s;
    s.name = o["name"].toString();
    s.font = o["font"].toString(s.font);
    s.size = o["size"].toDouble(s.size);
    s.bold = o["bold"].toBool(); s.italic = o["italic"].toBool(); s.underline = o["underline"].toBool();
    s.color = QColor(o["color"].toString("#000000"));
    s.align = alignFromName(o["align"].toString());
    s.left = o["left"].toDouble(); s.first = o["first"].toDouble();
    s.sb = o["sb"].toDouble(); s.sa = o["sa"].toDouble(6); s.lh = o["lh"].toDouble(1.15);
    s.bullet = o["bullet"].toString("none"); s.next = o["next"].toString();
    s.key = o["key"].toString(); s.lvl = o["lvl"].toInt();
    s.parent = o["parent"].toString();
    return s;
}


StyleSheet StyleSheet::defaults() {
    // The default style sheet of Ami Pro 3.0 for OS/2 (_DEFAULT.STY): names, function keys,
    // fonts, indents and spacing as shipped.
    StyleSheet ss;
    auto mk = [](const QString& n, const QString& key) { ParaStyle s; s.name = n; s.key = key; s.sa = 0; s.lh = 1.0; return s; };
    ParaStyle body = mk("Body Text", "F2");
    ParaStyle single = mk("Body Single", "F3");
    ParaStyle bullet = mk("Bullet", "F4"); bullet.left = 0.2; bullet.bullet = "disc";
    ParaStyle b1 = mk("Bullet 1", "F5"); b1.left = 0.4; b1.bullet = "circle";
    ParaStyle num = mk("Number List", "F6"); num.left = 0.25; num.bullet = "decimal";
    ParaStyle sub = mk("Subhead", "F7"); sub.bold = true; sub.sb = 3.6; sub.sa = 3.6; sub.next = "Body Text"; sub.lvl = 2;
    ParaStyle title = mk("Title", "F8"); title.font = "Arial"; title.size = 18; title.bold = true;
    title.align = Qt::AlignHCenter; title.sb = 7.2; title.sa = 3.6; title.next = "Body Text"; title.lvl = 1;
    ParaStyle header = mk("Header", "F9");
    ParaStyle footer = mk("Footer", "F11");
    ss.styles = {body, single, bullet, b1, num, sub, title, header, footer};
    return ss;
}

QStringList StyleSheet::functionKeys() {
    return {"F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"};
}

ParaStyle* StyleSheet::find(const QString& name) {
    for (auto& s : styles) if (s.name == name) return &s;
    return nullptr;
}
const ParaStyle* StyleSheet::find(const QString& name) const {
    for (auto& s : styles) if (s.name == name) return &s;
    return nullptr;
}
const ParaStyle& StyleSheet::bodyText() const {
    if (auto* s = find("Body Text")) return *s;
    return styles.first();
}

QStringList StyleSheet::namesByKey() const {
    QList<ParaStyle> sorted = styles;
    const QStringList keys = functionKeys();
    std::stable_sort(sorted.begin(), sorted.end(), [&](const ParaStyle& a, const ParaStyle& b) {
        int ka = keys.indexOf(a.key), kb = keys.indexOf(b.key);
        if (ka < 0) ka = 99;
        if (kb < 0) kb = 99;
        if (ka != kb) return ka < kb;
        return a.name.localeAwareCompare(b.name) < 0;
    });
    QStringList out;
    for (auto& s : sorted) out << s.name;
    return out;
}

QString StyleSheet::styleForKey(const QString& key) const {
    for (auto& s : styles) if (s.key == key) return s.name;
    return {};
}

QString StyleSheet::freeKey() const {
    for (auto& k : functionKeys()) if (styleForKey(k).isEmpty()) return k;
    return {};
}

void StyleSheet::set(const ParaStyle& s) {
    if (!s.key.isEmpty())
        for (auto& o : styles) if (o.name != s.name && o.key == s.key) o.key.clear();
    if (auto* e = find(s.name)) *e = s;
    else styles.append(s);
}

void StyleSheet::ensureDefaults() {
    // A DeScribe-style sheet is complete when it has its root; an Ami-style one needs its seven styles.
    if (find("Document")) {
        if (!find("Body Text")) {
            ParaStyle body = *find("Document");
            body.name = "Body Text";
            body.parent = "Document";
            body.key.clear();
            styles.append(body);   // imports and plain-text files look for Body Text
        }
        return;
    }
    for (auto& d : defaults().styles)
        if (!find(d.name)) { ParaStyle c = d; if (!styleForKey(c.key).isEmpty()) c.key.clear(); styles.append(c); }
}

QJsonArray StyleSheet::toJson() const {
    QJsonArray a;
    for (auto& s : styles) a.append(s.toJson());
    return a;
}

StyleSheet StyleSheet::fromJson(const QJsonArray& a) {
    StyleSheet ss;
    for (auto v : a) {
        ParaStyle s = ParaStyle::fromJson(v.toObject());
        if (!s.name.isEmpty()) ss.styles.append(s);
    }
    ss.ensureDefaults();
    return ss;
}

StyleSheet StyleSheet::scribeDefaults() {
    StyleSheet ss;
    ParaStyle doc;
    doc.name = "Document"; doc.font = "Times New Roman"; doc.size = 12; doc.sa = 6; doc.lh = 1.0; doc.key = "F2";
    auto child = [&](const QString& n, const QString& parent) {
        ParaStyle s = *ss.find(parent);
        s.name = n; s.parent = parent; s.key.clear(); s.next.clear(); s.lvl = 0;
        return s;
    };
    ss.styles << doc;
    ParaStyle bl = child("Bulleted List", "Document"); bl.left = 0.5; bl.bullet = "disc"; bl.sa = 3; bl.key = "F3"; ss.styles << bl;
    ParaStyle nl = child("Numbered List", "Document"); nl.left = 0.5; nl.bullet = "decimal"; nl.sa = 3; nl.key = "F4"; ss.styles << nl;
    ParaStyle hi = child("Hanging indent", "Document"); hi.left = 0.25; hi.first = -0.25; ss.styles << hi;
    ParaStyle h1 = child("1/2 inch over", "Hanging indent"); h1.left = 0.5; h1.first = -0.5; ss.styles << h1;
    ParaStyle h2 = child("1 inch over", "Hanging indent"); h2.left = 1.0; h2.first = -1.0; ss.styles << h2;
    ParaStyle in = child("Indented", "Document"); in.left = 0.5; in.key = "F5"; ss.styles << in;
    ParaStyle hd1 = child("Heading 1", "Document"); hd1.font = "Arial"; hd1.size = 16; hd1.bold = true; hd1.sb = 12; hd1.sa = 6;
    hd1.lvl = 1; hd1.next = "Document"; hd1.key = "F6"; ss.styles << hd1;
    ParaStyle hd2 = child("Heading 2", "Heading 1"); hd2.size = 13; hd2.sb = 10; hd2.sa = 4; hd2.lvl = 2; hd2.next = "Document";
    hd2.key = "F7"; ss.styles << hd2;
    ParaStyle note;
    note.name = "StickyNote"; note.font = "Arial"; note.size = 10; note.sa = 0; note.lh = 1.0; note.color = QColor(90, 60, 0);
    ss.styles << note;
    // what plain imports call body text
    ParaStyle body = child("Body Text", "Document"); ss.styles << body;
    ParaStyle single = child("Body Single", "Document"); single.sa = 0; ss.styles << single;
    return ss;
}

QString StyleSheet::path(const QString& name) const {
    QStringList parts;
    QString cur = name;
    for (int guard = 0; !cur.isEmpty() && guard < 32; ++guard) {
        parts.prepend(cur);
        const ParaStyle* s = find(cur);
        cur = s ? s->parent : QString();
    }
    return "\\" + parts.join("\\");
}

QStringList StyleSheet::children(const QString& name) const {
    QStringList out;
    for (auto& s : styles) if (s.parent == name && s.name != name) out << s.name;
    return out;
}

QStringList StyleSheet::roots() const {
    QStringList out;
    for (auto& s : styles) if (s.parent.isEmpty() || !find(s.parent)) out << s.name;
    return out;
}

bool StyleSheet::isAncestor(const QString& a, const QString& name) const {
    const ParaStyle* s = find(name);
    for (int guard = 0; s && guard < 32; ++guard) {
        if (s->parent == a) return true;
        s = find(s->parent);
    }
    return false;
}

QList<QPair<ParaStyle, ParaStyle>> StyleSheet::modify(const ParaStyle& before, const ParaStyle& after) {
    QList<QPair<ParaStyle, ParaStyle>> changed;
    set(after);
    changed.append({before, after});
    for (const QString& cn : children(after.name)) {
        ParaStyle c0 = *find(cn), c = c0;
        if (c.font == before.font) c.font = after.font;
        if (qFuzzyCompare(c.size, before.size)) c.size = after.size;
        if (c.bold == before.bold) c.bold = after.bold;
        if (c.italic == before.italic) c.italic = after.italic;
        if (c.underline == before.underline) c.underline = after.underline;
        if (c.color == before.color) c.color = after.color;
        if (c.align == before.align) c.align = after.align;
        if (qFuzzyCompare(c.lh, before.lh)) c.lh = after.lh;
        if (qFuzzyCompare(c.sb + 1, before.sb + 1)) c.sb = after.sb;
        if (qFuzzyCompare(c.sa + 1, before.sa + 1)) c.sa = after.sa;
        changed.append(modify(c0, c));
    }
    return changed;
}

void StyleSheet::remove(const QString& name) {
    const ParaStyle* s = find(name);
    if (!s) return;
    QString up = s->parent;
    for (auto& o : styles) if (o.parent == name) o.parent = up;
    for (auto& o : styles) if (o.next == name) o.next.clear();
    styles.erase(std::remove_if(styles.begin(), styles.end(), [&](const ParaStyle& x) { return x.name == name; }), styles.end());
}

QString StyleSheet::roleStyle(const QString& role) const {
    static const QMap<QString, QStringList> candidates = {
        {"body", {"Body Text", "Document"}},
        {"single", {"Body Single", "Body Text", "Document"}},
        {"title", {"Title", "Heading 1"}},
        {"subhead", {"Subhead", "Heading 2", "Heading 1"}},
        {"bullet", {"Bullet", "Bullet 1", "Bulleted List"}},
        {"bullet2", {"Bullet 1", "Bullet 2", "Bullet", "Bulleted List"}},
        {"number", {"Number List", "Numbered List"}},
    };
    for (const QString& n : candidates.value(role)) if (find(n)) return n;
    return bodyText().name;
}
