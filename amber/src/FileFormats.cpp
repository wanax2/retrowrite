#include "FileFormats.h"
#include "DocEdit.h"
#include "Docx.h"
#include "Printing.h"
#include <algorithm>
#include <QBuffer>
#include <QDataStream>
#include <QPixmap>
#include <QTextTable>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentWriter>
#include <QTextFrame>
#include <QTextList>
#include <QUrl>

namespace FileFormats {

QString openFilter() {
    return "All documents (*.amp *.docx *.html *.htm *.md *.txt);;Amber Pro document (*.amp);;Microsoft Word (*.docx);;"
           "HTML or Amber Pro web file (*.html *.htm);;Markdown (*.md);;Plain text (*.txt);;All files (*)";
}
QString saveFilter() {
    return "Amber Pro document (*.amp);;Microsoft Word (*.docx);;OpenDocument Text (*.odt);;PDF (*.pdf);;HTML (*.html);;"
           "Markdown (*.md);;Plain text (*.txt)";
}
QString defaultSuffixForFilter(const QString& filter) {
    static const QRegularExpression re("\\*\\.(\\w+)");
    auto m = re.match(filter);
    return m.hasMatch() ? m.captured(1) : QString("amp");
}
bool isNative(const QString& path) { return QFileInfo(path).suffix().compare("amp", Qt::CaseInsensitive) == 0; }

// ---------------------------------------------------------------- native

static QJsonObject pageToJson(const PageSetup& p) {
    QJsonObject o;
    o["paper"] = p.paper; o["landscape"] = p.landscape;
    o["mt"] = p.mt; o["mb"] = p.mb; o["ml"] = p.ml; o["mr"] = p.mr;
    o["header"] = p.header; o["footer"] = p.footer; o["firstPageHeader"] = p.firstPageHeader;
    return o;
}
static PageSetup pageFromJson(const QJsonObject& o) {
    PageSetup p;
    p.paper = o["paper"].toString("Letter"); p.landscape = o["landscape"].toBool();
    p.mt = o["mt"].toDouble(1); p.mb = o["mb"].toDouble(1); p.ml = o["ml"].toDouble(1); p.mr = o["mr"].toDouble(1);
    p.header = o["header"].toString(); p.footer = o["footer"].toString();
    p.firstPageHeader = o["firstPageHeader"].toBool(true);
    return p;
}

// The native format stores the document tree exactly: every block, fragment, frame and table,
// with Qt text formats serialized through QDataStream (so custom properties such as paragraph
// style names, revision marks and merge fields come back untouched).
namespace {
struct NativeWriter {
    QTextDocument* doc = nullptr;
    QJsonArray formats;
    QHash<QByteArray, int> index;
    QHash<QTextList*, int> lists;
    QJsonObject images;

    int fmt(QTextFormat f) {
        f.clearProperty(QTextFormat::ObjectIndex);
        QByteArray b;
        QDataStream ds(&b, QIODevice::WriteOnly);
        ds.setVersion(QDataStream::Qt_6_0);
        ds << f;
        auto it = index.find(b);
        if (it != index.end()) return *it;
        int i = int(formats.size());
        formats.append(QString::fromLatin1(b.toBase64()));
        index.insert(b, i);
        return i;
    }

    void keepImage(const QString& name) {
        if (images.contains(name)) return;
        QVariant v = doc->resource(QTextDocument::ImageResource, QUrl(name));
        QImage img = v.value<QImage>();
        if (img.isNull()) img = v.value<QPixmap>().toImage();
        if (img.isNull()) img.load(name);
        if (img.isNull()) return;
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        images[name] = QString::fromLatin1(png.toBase64());
    }

    QJsonObject block(const QTextBlock& b) {
        QJsonObject o;
        o["b"] = fmt(b.blockFormat());
        o["c"] = fmt(b.charFormat());
        if (QTextList* l = b.textList()) {
            if (!lists.contains(l)) lists.insert(l, int(lists.size()));
            o["l"] = lists.value(l);
            o["lf"] = fmt(l->format());
        }
        QJsonArray runs;
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            QTextFragment fr = it.fragment();
            if (fr.charFormat().isImageFormat()) keepImage(fr.charFormat().toImageFormat().name());
            runs.append(QJsonArray{fr.text(), fmt(fr.charFormat())});
        }
        o["r"] = runs;
        return o;
    }

    QJsonArray items(QTextFrame::iterator it, QTextFrame::iterator end) {
        QJsonArray out;
        for (; it != end; ++it) {
            if (QTextFrame* f = it.currentFrame()) {
                if (auto* t = qobject_cast<QTextTable*>(f)) {
                    QJsonObject o;
                    o["t"] = fmt(t->format());
                    o["rows"] = t->rows();
                    o["cols"] = t->columns();
                    QJsonArray cells;
                    for (int r = 0; r < t->rows(); ++r)
                        for (int c = 0; c < t->columns(); ++c) {
                            QTextTableCell cell = t->cellAt(r, c);
                            if (cell.row() != r || cell.column() != c) continue;
                            QJsonObject co;
                            co["r"] = r; co["c"] = c;
                            co["rs"] = cell.rowSpan(); co["cs"] = cell.columnSpan();
                            co["f"] = fmt(cell.format());
                            co["items"] = items(cell.begin(), cell.end());
                            cells.append(co);
                        }
                    o["cells"] = cells;
                    out.append(o);
                } else {
                    QJsonObject o;
                    o["f"] = fmt(f->frameFormat());
                    o["items"] = items(f->begin(), f->end());
                    out.append(o);
                }
            } else if (it.currentBlock().isValid()) {
                out.append(block(it.currentBlock()));
            }
        }
        return out;
    }
};

struct NativeReader {
    QTextDocument* doc = nullptr;
    QList<QTextFormat> formats;
    QHash<int, QTextList*> lists;

    QTextFormat fmt(const QJsonValue& v) const {
        int i = v.toInt(-1);
        return i >= 0 && i < formats.size() ? formats[i] : QTextFormat();
    }

    void items(QTextCursor& c, const QJsonArray& arr) {
        bool first = true;   // the cursor sits in an empty block that the next block item fills
        for (const QJsonValue& v : arr) {
            QJsonObject o = v.toObject();
            if (o.contains("r")) {
                QTextBlockFormat bf = fmt(o["b"]).toBlockFormat();
                QTextCharFormat cf = fmt(o["c"]).toCharFormat();
                if (first) { c.setBlockFormat(bf); c.setBlockCharFormat(cf); }
                else c.insertBlock(bf, cf);
                first = false;
                if (o.contains("l")) {
                    int id = o["l"].toInt();
                    if (QTextList* l = lists.value(id)) l->add(c.block());
                    else lists.insert(id, c.createList(fmt(o["lf"]).toListFormat()));
                }
                for (const QJsonValue& rv : o["r"].toArray()) {
                    QJsonArray run = rv.toArray();
                    QTextCharFormat f = fmt(run.at(1)).toCharFormat();
                    if (f.isImageFormat()) c.insertImage(f.toImageFormat());
                    else c.insertText(run.at(0).toString(), f);
                }
            } else if (o.contains("t")) {
                int rows = std::max(1, o["rows"].toInt()), cols = std::max(1, o["cols"].toInt());
                QTextTable* t = c.insertTable(rows, cols, fmt(o["t"]).toTableFormat());
                for (const QJsonValue& cv : o["cells"].toArray()) {
                    QJsonObject co = cv.toObject();
                    int r = co["r"].toInt(), k = co["c"].toInt(), rs = co["rs"].toInt(1), cs = co["cs"].toInt(1);
                    if (rs > 1 || cs > 1) t->mergeCells(r, k, rs, cs);
                    QTextTableCell cell = t->cellAt(r, k);
                    cell.setFormat(fmt(co["f"]).toTableCellFormat());
                    QTextCursor cc = cell.firstCursorPosition();
                    items(cc, co["items"].toArray());
                }
                c.setPosition(t->lastPosition() + 1);
                first = true;
            } else if (o.contains("f")) {
                QTextFrame* f = c.insertFrame(fmt(o["f"]).toFrameFormat());
                QTextCursor fc = f->firstCursorPosition();
                items(fc, o["items"].toArray());
                c.setPosition(f->lastPosition() + 1);
                first = true;
            }
        }
    }
};
} // namespace

QByteArray toNative(DocEdit* ed, const DocMeta& meta) {
    QTextDocument* d = ed->document();
    NativeWriter w;
    w.doc = d;
    QJsonObject root;
    root["format"] = "amberpro";
    root["version"] = 3;
    root["title"] = meta.title;
    root["created"] = double(meta.created);
    root["revised"] = double(QDateTime::currentSecsSinceEpoch());
    root["page"] = pageToJson(ed->page);
    root["styles"] = ed->styles.toJson();
    root["tracking"] = ed->tracking();
    root["body"] = w.items(d->rootFrame()->begin(), d->rootFrame()->end());
    root["formats"] = w.formats;
    root["images"] = w.images;
    if (!meta.merge.isEmpty()) root["mergeData"] = meta.merge.toJson();
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool fromNative(const QByteArray& data, DocEdit* ed, DocMeta& meta, QString* error) {
    QJsonParseError pe;
    QJsonDocument jd = QJsonDocument::fromJson(data, &pe);
    QJsonObject root = jd.object();
    if (jd.isNull() || root["format"].toString() != "amberpro" || root["version"].toInt() < 3) {
        if (error) *error = jd.isNull() ? "The file is damaged: " + pe.errorString() : "This is not an Amber Pro document.";
        return false;
    }
    meta.title = root["title"].toString("Untitled");
    meta.created = qint64(root["created"].toDouble());
    meta.revised = qint64(root["revised"].toDouble());
    meta.merge = MergeData::fromJson(root["mergeData"].toObject());
    ed->page = pageFromJson(root["page"].toObject());
    ed->styles = StyleSheet::fromJson(root["styles"].toArray());

    QTextDocument* d = ed->document();
    NativeReader r;
    r.doc = d;
    for (const QJsonValue& v : root["formats"].toArray()) {
        QByteArray b = QByteArray::fromBase64(v.toString().toLatin1());
        QDataStream ds(b);
        ds.setVersion(QDataStream::Qt_6_0);
        QTextFormat f;
        ds >> f;
        r.formats << f;
    }
    d->clear();
    QJsonObject images = root["images"].toObject();
    for (auto it = images.begin(); it != images.end(); ++it) {
        QImage img;
        img.loadFromData(QByteArray::fromBase64(it.value().toString().toLatin1()));
        d->addResource(QTextDocument::ImageResource, QUrl(it.key()), img);
    }
    QTextCursor c(d);
    c.beginEditBlock();
    r.items(c, root["body"].toArray());
    c.endEditBlock();
    ed->applyPageSetup();
    ed->setTracking(root["tracking"].toBool());
    d->markContentsDirty(0, d->characterCount());
    return true;
}

// ---------------------------------------------------------------- web version (.html with embedded JSON)

static QString htmlUnescape(QString s) {
    s.replace("&quot;", "\"").replace("&lt;", "<").replace("&gt;", ">").replace("&#39;", "'").replace("&amp;", "&");
    return s;
}

static QString markStyles(QString html) {
    static const QRegularExpression pRe("<p data-s=\"([^\"]*)\"([^>]*)>");
    QString out;
    qsizetype last = 0;
    auto it = pRe.globalMatch(html);
    while (it.hasNext()) {
        auto m = it.next();
        out += html.mid(last, m.capturedStart() - last);
        out += "<p" + m.captured(2) + ">" + QChar(0x2063) + htmlUnescape(m.captured(1)) + QChar(0x2063);
        last = m.capturedEnd();
    }
    out += html.mid(last);
    static const QRegularExpression pb("<div class=\"pb\"[^>]*>\\s*</div>");
    out.replace(pb, QString("<p style=\"page-break-before:always\">") + QChar(0x2063) + "Body Text" + QChar(0x2063) + "</p>");
    return out;
}

static void applyMarkers(DocEdit* ed, int fromPos) {
    QTextDocument* d = ed->document();
    ParaStyle plain;
    plain.font = "Times New Roman";
    for (QTextBlock b = d->findBlock(fromPos); b.isValid(); b = b.next()) {
        QString t = b.text();
        if (!t.startsWith(QChar(0x2063))) continue;
        int end = t.indexOf(QChar(0x2063), 1);
        if (end < 0) continue;
        QString name = t.mid(1, end - 1);
        QTextCursor c(b);
        c.setPosition(b.position() + end + 1, QTextCursor::KeepAnchor);
        bool pageBreak = b.blockFormat().pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore;
        c.removeSelectedText();
        const ParaStyle* s = ed->styles.find(name);
        if (!s) s = &ed->styles.bodyText();
        ParaStyle st = *s;
        Qt::Alignment local = c.blockFormat().alignment();
        bool hasLocalAlign = c.blockFormat().hasProperty(QTextFormat::BlockAlignment);
        ed->applyStyleToBlock(c, st, &plain);
        QTextBlockFormat f;
        if (pageBreak) f.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        if (hasLocalAlign && local != Qt::AlignLeft) f.setAlignment(local);
        c.mergeBlockFormat(f);
    }
}

bool fromWebHtml(const QString& html, DocEdit* ed, DocMeta& meta) {
    static const QRegularExpression jsonRe("<script type=\"application/json\" id=\"amber-doc\">(.*?)</script>",
                                           QRegularExpression::DotMatchesEverythingOption);
    auto m = jsonRe.match(html);
    if (!m.hasMatch()) return false;
    QString js = m.captured(1);
    js.replace("\\u003c", "<");
    QJsonObject st = QJsonDocument::fromJson(js.toUtf8()).object();
    if (st.isEmpty()) return false;

    auto font = [](const QString& f) {
        if (f == "Tinos") return QString("Times New Roman");
        if (f == "Arimo") return QString("Arial");
        if (f == "Cousine") return QString("Courier New");
        return f;
    };
    StyleSheet ss;
    QJsonObject styles = st["styles"].toObject();
    for (auto it = styles.begin(); it != styles.end(); ++it) {
        QJsonObject o = it.value().toObject();
        ParaStyle s;
        s.name = it.key();
        s.font = font(o["font"].toString("Tinos"));
        s.size = o["size"].toDouble(12);
        s.bold = o["bold"].toBool(); s.italic = o["italic"].toBool(); s.underline = o["underline"].toBool();
        s.align = alignFromName(o["align"].toString());
        s.left = o["left"].toDouble(); s.first = o["first"].toDouble();
        s.sb = o["sb"].toDouble(); s.sa = o["sa"].toDouble(6); s.lh = o["lh"].toDouble(1.15);
        QString b = o["bullet"].toString("none");
        s.bullet = b == "disc" ? "disc" : b == "dash" ? "circle" : (b == "square" || b == "arrow") ? "square" : b == "num" ? "decimal" : "none";
        s.next = o["next"].toString(); s.key = o["key"].toString(); s.lvl = o["lvl"].toInt();
        ss.styles << s;
    }
    ss.ensureDefaults();
    ed->styles = ss;
    QJsonObject pg = st["page"].toObject();
    ed->page = PageSetup();
    ed->page.mt = pg["mt"].toDouble(1); ed->page.mb = pg["mb"].toDouble(1);
    ed->page.ml = pg["ml"].toDouble(1); ed->page.mr = pg["mr"].toDouble(1);
    ed->page.header = pg["header"].toString(); ed->page.footer = pg["footer"].toString();
    meta.title = st["title"].toString("Untitled");
    meta.created = qint64(st["created"].toDouble() / 1000);
    meta.revised = qint64(st["revised"].toDouble() / 1000);

    QTextDocument* d = ed->document();
    d->setHtml(markStyles(st["html"].toString()));
    applyMarkers(ed, 0);

    // frames: append as floating frames at the end
    for (auto fv : st["frames"].toArray()) {
        QJsonObject fo = fv.toObject();
        QTextCursor c(d);
        c.movePosition(QTextCursor::End);
        QTextFrameFormat ff;
        ff.setPosition(QTextFrameFormat::FloatRight);
        ff.setWidth(QTextLength(QTextLength::FixedLength, fo["w"].toDouble(240)));
        if (fo["border"].toBool(true)) { ff.setBorder(1); ff.setBorderStyle(QTextFrameFormat::BorderStyle_Solid); }
        if (fo["shade"].toBool()) ff.setBackground(QColor(241, 234, 210));
        ff.setPadding(6);
        ff.setMargin(8);
        QTextFrame* fr = c.insertFrame(ff);
        ed->makeFrameAnchor(fr);
        QTextCursor fc = fr->firstCursorPosition();
        int start = fc.position();
        fc.insertHtml(markStyles(fo["html"].toString()));
        applyMarkers(ed, start);
    }
    ed->assignMissingStyles();
    return true;
}

// ---------------------------------------------------------------- dispatch

bool load(const QString& path, DocEdit* ed, DocMeta& meta, QString* error) {
    QFileInfo fi(path);
    QString ext = fi.suffix().toLower();
    meta = DocMeta();
    meta.title = fi.completeBaseName();
    meta.created = fi.birthTime().isValid() ? fi.birthTime().toSecsSinceEpoch() : fi.lastModified().toSecsSinceEpoch();
    meta.revised = fi.lastModified().toSecsSinceEpoch();
    ed->styles = StyleSheet::defaults();
    ed->page = PageSetup();

    if (ext == "docx") {
        bool ok = readDocx(path, ed, error);
        if (ok) { meta.title = fi.completeBaseName(); ed->applyPageSetup(); }
        return ok;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = f.errorString(); return false; }
    QByteArray data = f.readAll();
    QTextDocument* d = ed->document();
    bool ok = true;
    if (ext == "amp" || data.trimmed().startsWith("{")) {
        ok = fromNative(data, ed, meta, error);
    } else if (ext == "html" || ext == "htm") {
        QString html = QString::fromUtf8(data);
        if (!fromWebHtml(html, ed, meta)) {
            d->setHtml(html);
            ed->restyleUnstyled();
        }
    } else if (ext == "md" || ext == "markdown") {
        d->setMarkdown(QString::fromUtf8(data));
        ed->restyleUnstyled();
    } else {
        QString t = QString::fromUtf8(data);
        if (t.startsWith(QChar(0xFEFF))) t.remove(0, 1);
        d->setPlainText(t);
        ed->restyleUnstyled();
    }
    if (ok) {
        ed->applyPageSetup();
        d->setModified(false);
    }
    return ok;
}

bool save(const QString& path, DocEdit* ed, DocMeta& meta, QString* error) {
    QString ext = QFileInfo(path).suffix().toLower();
    QTextDocument* d = ed->document();
    if (ext == "docx") return writeDocx(ed, meta.title, path, error);
    if (ext == "pdf") return Printing::exportPdf(ed, path, error);
    if (ext == "odt") {
        QTextDocumentWriter w(path, "odf");
        if (!w.write(d)) { if (error) *error = w.device() ? w.device()->errorString() : "Could not write the file."; return false; }
        return true;
    }
    QByteArray out;
    if (ext == "amp") out = toNative(ed, meta);
    else if (ext == "html" || ext == "htm") {
        QString html = d->toHtml();
        html.replace("<head>", QString("<head><title>%1</title>").arg(meta.title.toHtmlEscaped()));
        out = html.toUtf8();
    } else if (ext == "md") {
        out = d->toMarkdown().toUtf8();
    } else {
        out = d->toPlainText().replace(QChar::LineSeparator, '\n').toUtf8();
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { if (error) *error = f.errorString(); return false; }
    f.write(out);
    meta.revised = QDateTime::currentSecsSinceEpoch();
    return true;
}

} // namespace FileFormats
