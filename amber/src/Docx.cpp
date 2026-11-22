#include "Docx.h"
#include "Fields.h"
#include "DocEdit.h"
#include "Zip.h"
#include <algorithm>
#include <QBuffer>
#include <QDateTime>
#include <QFile>
#include <QImage>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QUrl>
#include <QXmlStreamReader>
#include <cmath>

namespace {

QString xe(QString s) {
    s.replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;").replace('"', "&quot;");
    // strip characters XML 1.0 forbids
    QString out;
    out.reserve(s.size());
    for (QChar c : s) if (c.unicode() >= 0x20 || c == '\t' || c == '\n' || c == '\r') out += c;
    return out;
}
int tw(double inches) { return int(std::lround(inches * 1440)); }
int twPx(double px) { return int(std::lround(px * 15)); }   // 96 dpi -> twips
QString jcName(Qt::Alignment a) {
    if (a & Qt::AlignHCenter) return "center";
    if (a & Qt::AlignRight) return "right";
    if (a & Qt::AlignJustify) return "both";
    return "left";
}
QString styleId(const QString& name) {
    QString id;
    for (QChar c : name) if (c.isLetterOrNumber()) id += c;
    return id.isEmpty() ? QString("Style") : id;
}
const char* NS =
    "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
    "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
    "xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\" "
    "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
    "xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"";

struct Exporter {
    DocEdit* ed = nullptr;
    QTextDocument* doc = nullptr;
    QStringList media;           // file names under word/media
    QList<QByteArray> mediaData;
    int revId = 1, picId = 1;

    QString rPr(const QTextCharFormat& f, bool forDeleted) {
        QTextCharFormat c = forDeleted || f.intProperty(Prop::RevType) ? DocEdit::cleanFormat(f) : f;
        QString o;
        QString fam = c.fontFamilies().toStringList().value(0);
        if (!fam.isEmpty()) o += QString("<w:rFonts w:ascii=\"%1\" w:hAnsi=\"%1\" w:cs=\"%1\"/>").arg(xe(fam));
        if (c.fontWeight() >= QFont::DemiBold) o += "<w:b/>";
        if (c.fontItalic()) o += "<w:i/>";
        if (c.fontStrikeOut()) o += "<w:strike/>";
        if (c.foreground().style() != Qt::NoBrush && c.foreground().color() != Qt::black)
            o += QString("<w:color w:val=\"%1\"/>").arg(c.foreground().color().name().mid(1).toUpper());
        if (c.fontPointSize() > 0) o += QString("<w:sz w:val=\"%1\"/>").arg(int(std::lround(c.fontPointSize() * 2)));
        if (c.fontUnderline()) o += "<w:u w:val=\"single\"/>";
        if (c.verticalAlignment() == QTextCharFormat::AlignSuperScript) o += "<w:vertAlign w:val=\"superscript\"/>";
        else if (c.verticalAlignment() == QTextCharFormat::AlignSubScript) o += "<w:vertAlign w:val=\"subscript\"/>";
        return o.isEmpty() ? QString() : "<w:rPr>" + o + "</w:rPr>";
    }

    QString textRuns(const QString& text, const QString& props, bool deleted) {
        // split on tabs and line separators
        QString o, cur;
        const QString tTag = deleted ? "w:delText" : "w:t";
        auto flush = [&] {
            if (!cur.isEmpty()) o += QString("<%1 xml:space=\"preserve\">%2</%1>").arg(tTag, xe(cur));
            cur.clear();
        };
        for (QChar ch : text) {
            if (ch == '\t') { flush(); o += "<w:tab/>"; }
            else if (ch == QChar::LineSeparator || ch == '\n') { flush(); o += "<w:br/>"; }
            else if (ch == QChar::ObjectReplacementCharacter) {}
            else cur += ch;
        }
        flush();
        return "<w:r>" + props + o + "</w:r>";
    }

    QString imageRun(const QTextImageFormat& f) {
        QVariant v = doc->resource(QTextDocument::ImageResource, QUrl(f.name()));
        QImage img;
        if (v.canConvert<QImage>()) img = v.value<QImage>();
        if (img.isNull() && v.canConvert<QPixmap>()) img = v.value<QPixmap>().toImage();
        if (img.isNull()) img.load(f.name());
        if (img.isNull()) return {};
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        int n = media.size() + 1;
        QString file = QString("image%1.png").arg(n);
        media << file;
        mediaData << png;
        double w = f.width() > 0 ? f.width() : img.width();
        double h = f.height() > 0 ? f.height() : (f.width() > 0 ? img.height() * f.width() / img.width() : img.height());
        qint64 cx = qint64(w * 9525), cy = qint64(h * 9525);
        int id = picId++;
        return QString(
            "<w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\"><wp:extent cx=\"%1\" cy=\"%2\"/>"
            "<wp:docPr id=\"%3\" name=\"Picture %3\"/><a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
            "<pic:pic><pic:nvPicPr><pic:cNvPr id=\"%3\" name=\"%4\"/><pic:cNvPicPr/></pic:nvPicPr>"
            "<pic:blipFill><a:blip r:embed=\"rIdImg%5\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
            "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"%1\" cy=\"%2\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr>"
            "</pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>")
            .arg(cx).arg(cy).arg(id).arg(file).arg(n);
    }

    QString para(const QTextBlock& b) {
        QTextBlockFormat bf = b.blockFormat();
        QString name = bf.stringProperty(Prop::StyleName);
        const ParaStyle* st = ed->styles.find(name);
        if (!st) { st = &ed->styles.bodyText(); name = st->name; }
        QString ppr = QString("<w:pStyle w:val=\"%1\"/>").arg(styleId(name));
        if (bf.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore) ppr += "<w:pageBreakBefore/>";
        if (!st->isList()) {
            double left = bf.leftMargin(), first = bf.textIndent();
            if (std::abs(left - inToPx(st->left)) > 0.5 || std::abs(first - inToPx(st->first)) > 0.5) {
                ppr += first < 0 ? QString("<w:ind w:left=\"%1\" w:hanging=\"%2\"/>").arg(twPx(left)).arg(twPx(-first))
                                 : QString("<w:ind w:left=\"%1\" w:firstLine=\"%2\"/>").arg(twPx(left)).arg(twPx(first));
            }
        }
        if ((bf.alignment() & Qt::AlignHorizontal_Mask) != (st->align & Qt::AlignHorizontal_Mask))
            ppr += QString("<w:jc w:val=\"%1\"/>").arg(jcName(bf.alignment()));
        QString o = "<w:p><w:pPr>" + ppr + "</w:pPr>";
        if (QTextList* l = b.textList()) {
            QString prefix = l->itemText(b);
            if (prefix.isEmpty()) {
                auto s = l->format().style();
                prefix = s == QTextListFormat::ListCircle ? QString::fromUtf8("◦")
                       : s == QTextListFormat::ListSquare ? QString::fromUtf8("▪") : QString::fromUtf8("•");
            }
            o += textRuns(prefix + "\t", rPr(b.charFormat(), false), false);
        }
        // group fragments
        QString mergeName;
        QString mergeBuf;
        QString fieldCode, fieldBuf;
        int fieldId = -1;
        auto flushField = [&] {
            if (fieldCode.isEmpty()) return;
            QString instr = Fields::toWord(fieldCode);
            if (instr.isEmpty()) o += fieldBuf;
            else o += QString("<w:fldSimple w:instr=\" %1 \">%2</w:fldSimple>").arg(xe(instr), fieldBuf);
            fieldCode.clear(); fieldBuf.clear(); fieldId = -1;
        };
        auto flushMerge = [&] {
            flushField();
            if (mergeName.isEmpty()) return;
            o += QString("<w:fldSimple w:instr=\" MERGEFIELD %1 \\* MERGEFORMAT \">%2</w:fldSimple>").arg(xe(mergeName), mergeBuf);
            mergeName.clear(); mergeBuf.clear();
        };
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            QTextFragment fr = it.fragment();
            QTextCharFormat f = fr.charFormat();
            if (f.isImageFormat()) { flushMerge(); o += imageRun(f.toImageFormat()); continue; }
            QString pf = f.stringProperty(Prop::FieldCode);
            if (!pf.isEmpty()) {
                int id = f.intProperty(Prop::FieldId);
                if (pf != fieldCode || id != fieldId) flushMerge();
                fieldCode = pf;
                fieldId = id;
                fieldBuf += textRuns(fr.text(), rPr(f, false), false);
                continue;
            }
            QString mf = f.stringProperty(Prop::MergeField);
            if (!mf.isEmpty()) {
                if (mf != mergeName) flushMerge();
                mergeName = mf;
                QTextCharFormat cf = f; cf.clearBackground();
                mergeBuf += textRuns(fr.text(), rPr(cf, false), false);
                continue;
            }
            flushMerge();
            int rev = f.intProperty(Prop::RevType);
            if (rev == RevNone) { o += textRuns(fr.text(), rPr(f, false), false); continue; }
            QString who = xe(f.stringProperty(Prop::RevAuthor));
            qint64 t = f.property(Prop::RevTime).toLongLong();
            QString when = QDateTime::fromSecsSinceEpoch(t ? t : QDateTime::currentSecsSinceEpoch()).toUTC().toString("yyyy-MM-ddTHH:mm:ssZ");
            QString tag = rev == RevInsert ? "w:ins" : "w:del";
            o += QString("<%1 w:id=\"%2\" w:author=\"%3\" w:date=\"%4\">").arg(tag).arg(revId++).arg(who.isEmpty() ? "Author" : who, when);
            o += textRuns(fr.text(), rPr(f, true), rev == RevDelete);
            o += "</" + tag + ">";
        }
        flushMerge();
        return o + "</w:p>";
    }

    QString table(QTextTable* t) {
        int cols = t->columns();
        int width = tw(ed->page.widthIn() - ed->page.ml - ed->page.mr);
        int cw = width / std::max(1, cols);
        QString o = "<w:tbl><w:tblPr><w:tblW w:w=\"0\" w:type=\"auto\"/><w:tblBorders>";
        for (const char* side : {"top", "left", "bottom", "right", "insideH", "insideV"})
            o += QString("<w:%1 w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"444444\"/>").arg(side);
        o += "</w:tblBorders></w:tblPr><w:tblGrid>";
        for (int c = 0; c < cols; ++c) o += QString("<w:gridCol w:w=\"%1\"/>").arg(cw);
        o += "</w:tblGrid>";
        for (int r = 0; r < t->rows(); ++r) {
            o += "<w:tr>";
            for (int c = 0; c < cols; ++c) {
                QTextTableCell cell = t->cellAt(r, c);
                if (cell.row() != r || cell.column() != c) {
                    if (cell.column() != c) continue;   // horizontally merged: covered by gridSpan
                    o += QString("<w:tc><w:tcPr><w:tcW w:w=\"%1\" w:type=\"dxa\"/><w:vMerge/></w:tcPr><w:p/></w:tc>").arg(cw * cell.columnSpan());
                    c += cell.columnSpan() - 1;
                    continue;
                }
                QString pr = QString("<w:tcW w:w=\"%1\" w:type=\"dxa\"/>").arg(cw * cell.columnSpan());
                if (cell.columnSpan() > 1) pr += QString("<w:gridSpan w:val=\"%1\"/>").arg(cell.columnSpan());
                if (cell.rowSpan() > 1) pr += "<w:vMerge w:val=\"restart\"/>";
                QBrush bg = cell.format().background();
                if (bg.style() != Qt::NoBrush) pr += QString("<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%1\"/>").arg(bg.color().name().mid(1));
                o += "<w:tc><w:tcPr>" + pr + "</w:tcPr>";
                QString inner = frameContent(cell.begin(), cell.end());
                o += inner.isEmpty() ? "<w:p/>" : inner;
                o += "</w:tc>";
                c += cell.columnSpan() - 1;
            }
            o += "</w:tr>";
        }
        return o + "</w:tbl>";
    }

    QString frameContent(QTextFrame::iterator it, QTextFrame::iterator end) {
        // Qt keeps an empty paragraph on each side of a frame; Word does not need them.
        struct Item { QTextFrame* frame; QTextBlock block; };
        QList<Item> list;
        for (; it != end; ++it) {
            if (QTextFrame* child = it.currentFrame()) list.append(Item{child, QTextBlock()});
            else if (it.currentBlock().isValid()) list.append(Item{nullptr, it.currentBlock()});
        }
        QString o;
        for (int i = 0; i < list.size(); ++i) {
            if (QTextFrame* child = list[i].frame) {
                if (auto* t = qobject_cast<QTextTable*>(child)) o += table(t);
                else o += frameContent(child->begin(), child->end());   // floating frame: contents inline
                continue;
            }
            const QTextBlock& b = list[i].block;
            bool besideFrame = (i > 0 && list[i - 1].frame && !qobject_cast<QTextTable*>(list[i - 1].frame)) ||
                               (i + 1 < list.size() && list[i + 1].frame && !qobject_cast<QTextTable*>(list[i + 1].frame));
            if (besideFrame && b.length() <= 1 && list.size() > 1) continue;
            o += para(b);
        }
        return o;
    }

    QString stylesXml() {
        QString s = QString("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:styles %1>"
                            "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Times New Roman\" w:hAnsi=\"Times New Roman\"/>"
                            "<w:sz w:val=\"24\"/></w:rPr></w:rPrDefault></w:docDefaults>").arg(NS);
        for (const ParaStyle& st : ed->styles.styles) {
            double left = st.left, first = st.first;
            if (st.isList()) { left = st.listIndent() * 0.25; first = -0.25; }
            QString ind = first < 0 ? QString("<w:ind w:left=\"%1\" w:hanging=\"%2\"/>").arg(tw(left)).arg(tw(-first))
                                    : QString("<w:ind w:left=\"%1\" w:firstLine=\"%2\"/>").arg(tw(left)).arg(tw(first));
            QString tabs = st.isList() ? QString("<w:tabs><w:tab w:val=\"left\" w:pos=\"%1\"/></w:tabs>").arg(tw(left)) : QString();
            QString based = !st.parent.isEmpty() && ed->styles.find(st.parent) ? QString("<w:basedOn w:val=\"%1\"/>").arg(styleId(st.parent)) : QString();
            s += QString("<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"%1\"><w:name w:val=\"%2\"/>" + based + "%3<w:qFormat/>"
                         "<w:pPr>%4<w:spacing w:before=\"%5\" w:after=\"%6\" w:line=\"%7\" w:lineRule=\"auto\"/>%8<w:jc w:val=\"%9\"/>")
                     .arg(styleId(st.name), xe(st.name),
                          st.next.isEmpty() ? QString() : QString("<w:next w:val=\"%1\"/>").arg(styleId(st.next)),
                          tabs).arg(int(st.sb * 20)).arg(int(st.sa * 20)).arg(int(std::lround(st.lh * 240)))
                     .arg(ind, jcName(st.align));
            if (st.lvl > 0) s += QString("<w:outlineLvl w:val=\"%1\"/>").arg(st.lvl - 1);
            s += QString("</w:pPr><w:rPr><w:rFonts w:ascii=\"%1\" w:hAnsi=\"%1\" w:cs=\"%1\"/>%2%3%4<w:sz w:val=\"%5\"/>%6</w:rPr></w:style>")
                     .arg(xe(st.font), st.bold ? "<w:b/>" : "", st.italic ? "<w:i/>" : "",
                          st.color != Qt::black ? QString("<w:color w:val=\"%1\"/>").arg(st.color.name().mid(1).toUpper()) : QString())
                     .arg(int(std::lround(st.size * 2)))
                     .arg(st.underline ? "<w:u w:val=\"single\"/>" : "");
        }
        return s + "</w:styles>";
    }

    QString headerFooter(const QString& text, const char* kind, bool center) {
        QString o = QString("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:%1 %2><w:p><w:pPr><w:jc w:val=\"%3\"/></w:pPr>")
                        .arg(kind, NS, center ? "center" : "left");
        QStringList segs = text.split('#');
        for (int i = 0; i < segs.size(); ++i) {
            if (i) o += "<w:fldSimple w:instr=\" PAGE \"><w:r><w:t>1</w:t></w:r></w:fldSimple>";
            if (!segs[i].isEmpty()) o += QString("<w:r><w:t xml:space=\"preserve\">%1</w:t></w:r>").arg(xe(segs[i]));
        }
        return o + QString("</w:p></w:%1>").arg(kind);
    }
};

} // namespace

bool writeDocx(DocEdit* ed, const QString& title, const QString& path, QString* error) {
    Exporter ex;
    ex.ed = ed;
    ex.doc = ed->document();
    QTextFrame* root = ed->document()->rootFrame();
    QString body = ex.frameContent(root->begin(), root->end());
    const PageSetup& pg = ed->page;
    bool hasH = !pg.header.isEmpty(), hasF = !pg.footer.isEmpty();
    QString sect = "<w:sectPr>";
    if (hasH) sect += "<w:headerReference w:type=\"default\" r:id=\"rIdH\"/>";
    if (hasF) sect += "<w:footerReference w:type=\"default\" r:id=\"rIdF\"/>";
    sect += QString("<w:pgSz w:w=\"%1\" w:h=\"%2\"%3/>").arg(tw(pg.widthIn())).arg(tw(pg.heightIn()))
                .arg(pg.landscape ? " w:orient=\"landscape\"" : "");
    sect += QString("<w:pgMar w:top=\"%1\" w:right=\"%2\" w:bottom=\"%3\" w:left=\"%4\" w:header=\"%5\" w:footer=\"%6\" w:gutter=\"0\"/>")
                .arg(tw(pg.mt)).arg(tw(pg.mr)).arg(tw(pg.mb)).arg(tw(pg.ml)).arg(tw(pg.mt / 2)).arg(tw(pg.mb / 2));
    if (!pg.firstPageHeader && (hasH || hasF)) sect += "<w:titlePg/>";
    sect += "</w:sectPr>";

    QString document = QString("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:document %1><w:body>%2%3</w:body></w:document>")
                           .arg(NS, body, sect);

    QString ct = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
                 "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
                 "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Default Extension=\"png\" ContentType=\"image/png\"/>"
                 "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
                 "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
                 "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>";
    if (hasH) ct += "<Override PartName=\"/word/header1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.header+xml\"/>";
    if (hasF) ct += "<Override PartName=\"/word/footer1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml\"/>";
    ct += "</Types>";

    QString rels = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                   "<Relationship Id=\"rIdS\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>";
    if (hasH) rels += "<Relationship Id=\"rIdH\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/header\" Target=\"header1.xml\"/>";
    if (hasF) rels += "<Relationship Id=\"rIdF\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer\" Target=\"footer1.xml\"/>";
    for (int i = 0; i < ex.media.size(); ++i)
        rels += QString("<Relationship Id=\"rIdImg%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"media/%2\"/>")
                    .arg(i + 1).arg(ex.media[i]);
    rels += "</Relationships>";

    QString now = QDateTime::currentDateTimeUtc().toString("yyyy-MM-ddTHH:mm:ssZ");
    QString core = QString("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><cp:coreProperties "
                           "xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
                           "xmlns:dcterms=\"http://purl.org/dc/terms/\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">"
                           "<dc:title>%1</dc:title><dc:creator>Amber Pro</dc:creator>"
                           "<dcterms:created xsi:type=\"dcterms:W3CDTF\">%2</dcterms:created><dcterms:modified xsi:type=\"dcterms:W3CDTF\">%2</dcterms:modified>"
                           "</cp:coreProperties>").arg(xe(title), now);

    ZipWriter z;
    z.add("[Content_Types].xml", ct.toUtf8());
    z.add("_rels/.rels", QByteArray("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                                    "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
                                    "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>"
                                    "</Relationships>"));
    z.add("docProps/core.xml", core.toUtf8());
    z.add("word/_rels/document.xml.rels", rels.toUtf8());
    z.add("word/styles.xml", ex.stylesXml().toUtf8());
    if (hasH) z.add("word/header1.xml", ex.headerFooter(pg.header, "hdr", false).toUtf8());
    if (hasF) z.add("word/footer1.xml", ex.headerFooter(pg.footer, "ftr", true).toUtf8());
    for (int i = 0; i < ex.media.size(); ++i) z.add("word/media/" + ex.media[i], ex.mediaData[i]);
    z.add("word/document.xml", document.toUtf8());

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { if (error) *error = f.errorString(); return false; }
    f.write(z.finish());
    return true;
}

// =================================================================== import

namespace {

struct DRun {
    QString text;
    QTextCharFormat fmt;
    int rev = RevNone;
    QString author;
    qint64 time = 0;
    QString merge;
    QString power;        // power field code
    int powerId = 0;
    bool pageBreak = false;
    QImage img;
    QSizeF imgSize;
};
struct DPara {
    QString style;      // Word style name
    int ilvl = -1;
    int numId = 0;
    QString jc;
    bool pageBreakBefore = false;
    QList<DRun> runs;
};
struct DCell { QList<DPara> paras; int span = 1; bool vmergeCont = false; };
struct DItem {
    bool isTable = false;
    DPara p;
    QList<QList<DCell>> rows;
};

bool on(QXmlStreamReader& x) {
    QString v = x.attributes().value("w:val").toString();
    return v.isEmpty() || (v != "0" && v != "false" && v != "none");
}

struct Importer {
    ZipReader zip;
    QMap<QString, QString> styleNames;            // id -> name
    QMap<QString, QString> rels;                  // rId -> target
    QMap<QString, QMap<int, QString>> numFormats; // numId -> ilvl -> numFmt
    PageSetup page;
    QString headerText, footerText;

    void readStyles() {
        QXmlStreamReader x(zip.read("word/styles.xml"));
        QString id;
        while (!x.atEnd()) {
            x.readNext();
            if (x.isStartElement() && x.name() == u"style") id = x.attributes().value("w:styleId").toString();
            else if (x.isStartElement() && x.name() == u"name" && !id.isEmpty()) styleNames[id] = x.attributes().value("w:val").toString();
        }
    }
    void readRels() {
        QXmlStreamReader x(zip.read("word/_rels/document.xml.rels"));
        while (!x.atEnd()) {
            x.readNext();
            if (x.isStartElement() && x.name() == u"Relationship")
                rels[x.attributes().value("Id").toString()] = x.attributes().value("Target").toString();
        }
    }
    void readNumbering() {
        if (!zip.contains("word/numbering.xml")) return;
        QXmlStreamReader x(zip.read("word/numbering.xml"));
        QMap<QString, QMap<int, QString>> abs;
        QString absId, numId;
        int lvl = -1;
        while (!x.atEnd()) {
            x.readNext();
            if (!x.isStartElement()) continue;
            auto n = x.name();
            if (n == u"abstractNum") { absId = x.attributes().value("w:abstractNumId").toString(); numId.clear(); }
            else if (n == u"lvl") lvl = x.attributes().value("w:ilvl").toInt();
            else if (n == u"numFmt" && !absId.isEmpty() && numId.isEmpty()) abs[absId][lvl] = x.attributes().value("w:val").toString();
            else if (n == u"num") numId = x.attributes().value("w:numId").toString();
            else if (n == u"abstractNumId" && !numId.isEmpty()) numFormats[numId] = abs.value(x.attributes().value("w:val").toString());
        }
    }

    QString hfText(const QString& part) {
        QXmlStreamReader x(zip.read("word/" + part));
        QString out;
        bool inPageField = false, skipResult = false;
        int depthSimple = 0;
        while (!x.atEnd()) {
            x.readNext();
            if (x.isStartElement()) {
                auto n = x.name();
                if (n == u"fldSimple") {
                    if (x.attributes().value("w:instr").toString().contains("PAGE")) { out += '#'; depthSimple = 1; }
                } else if (n == u"instrText") {
                    if (x.readElementText().contains("PAGE")) inPageField = true;
                } else if (n == u"fldChar") {
                    QString t = x.attributes().value("w:fldCharType").toString();
                    if (t == "separate" && inPageField) { out += '#'; skipResult = true; }
                    else if (t == "end") { inPageField = false; skipResult = false; }
                } else if (n == u"t") {
                    QString t = x.readElementText();
                    if (!depthSimple && !skipResult) out += t;
                } else if (n == u"tab") out += "    ";
                else if (n == u"p" && !out.isEmpty()) out += "  ";
            } else if (x.isEndElement() && x.name() == u"fldSimple") depthSimple = 0;
        }
        return out.trimmed();
    }

    void parseRPr(QXmlStreamReader& x, QTextCharFormat& f) {
        while (x.readNextStartElement()) {
            auto n = x.name();
            if (n == u"b") f.setFontWeight(on(x) ? QFont::Bold : QFont::Normal);
            else if (n == u"i") f.setFontItalic(on(x));
            else if (n == u"u") f.setFontUnderline(on(x));
            else if (n == u"strike") f.setFontStrikeOut(on(x));
            else if (n == u"sz") f.setFontPointSize(x.attributes().value("w:val").toDouble() / 2.0);
            else if (n == u"rFonts") {
                QString fam = x.attributes().value("w:ascii").toString();
                if (fam.isEmpty()) fam = x.attributes().value("w:hAnsi").toString();
                if (!fam.isEmpty()) f.setFontFamilies(QStringList{fam});
            } else if (n == u"color") {
                QString c = x.attributes().value("w:val").toString();
                if (c != "auto" && c.size() == 6) f.setForeground(QColor("#" + c));
            } else if (n == u"vertAlign") {
                QString v = x.attributes().value("w:val").toString();
                f.setVerticalAlignment(v == "superscript" ? QTextCharFormat::AlignSuperScript
                                     : v == "subscript" ? QTextCharFormat::AlignSubScript : QTextCharFormat::AlignNormal);
            }
            x.skipCurrentElement();
        }
    }

    void parseDrawing(QXmlStreamReader& x, DRun& r) {
        int depth = 1;
        qint64 cx = 0, cy = 0;
        while (depth > 0 && !x.atEnd()) {
            x.readNext();
            if (x.isStartElement()) {
                ++depth;
                if (x.name() == u"extent" && !cx) { cx = x.attributes().value("cx").toLongLong(); cy = x.attributes().value("cy").toLongLong(); }
                if (x.name() == u"blip") {
                    QString target = rels.value(x.attributes().value("r:embed").toString());
                    if (!target.isEmpty()) {
                        QString p = target.startsWith('/') ? target.mid(1) : "word/" + target;
                        r.img.loadFromData(zip.read(p));
                    }
                }
            } else if (x.isEndElement()) --depth;
        }
        if (!r.img.isNull()) r.imgSize = QSizeF(cx / 9525.0, cy / 9525.0);
    }

    // field state for complex MERGEFIELD fields
    QString fieldName;
    int fieldState = 0;   // 1 = reading instruction, 2 = in result
    // power fields (DATE, PAGE, ...) from simple or complex Word fields
    QString powerCode, powerInstr;
    int powerId = 0;

    void parseRun(QXmlStreamReader& x, DPara& p, int rev, const QString& author, qint64 when, const QString& merge) {
        DRun r;
        r.rev = rev; r.author = author; r.time = when;
        r.merge = merge.isEmpty() && fieldState == 2 ? fieldName : merge;
        if (!powerCode.isEmpty()) { r.power = powerCode; r.powerId = powerId; }
        while (x.readNextStartElement()) {
            auto n = x.name();
            if (n == u"rPr") parseRPr(x, r.fmt);
            else if (n == u"t" || n == u"delText") r.text += x.readElementText();
            else if (n == u"tab") { r.text += '\t'; x.skipCurrentElement(); }
            else if (n == u"br") {
                if (x.attributes().value("w:type") == u"page") r.pageBreak = true;
                else r.text += QChar::LineSeparator;
                x.skipCurrentElement();
            } else if (n == u"cr") { r.text += QChar::LineSeparator; x.skipCurrentElement(); }
            else if (n == u"instrText") {
                QString t = x.readElementText();
                static const QRegularExpression re("MERGEFIELD\\s+\"?([^\\s\"\\\\]+)");
                auto m = re.match(t);
                if (m.hasMatch()) fieldName = m.captured(1);
                else powerInstr += t;
            } else if (n == u"fldChar") {
                QString t = x.attributes().value("w:fldCharType").toString();
                if (t == "begin") { fieldState = 1; fieldName.clear(); powerInstr.clear(); }
                else if (t == "separate") {
                    if (fieldName.isEmpty()) {
                        powerCode = Fields::fromWord(powerInstr);
                        if (!powerCode.isEmpty()) ++powerId;
                    }
                    fieldState = fieldName.isEmpty() ? 0 : 2;
                } else if (t == "end") { fieldState = 0; fieldName.clear(); powerCode.clear(); powerInstr.clear(); }
                x.skipCurrentElement();
            } else if (n == u"drawing" || n == u"pict") parseDrawing(x, r);
            else x.skipCurrentElement();
        }
        if (fieldState == 1) return;   // instruction runs are not text
        if (merge.isEmpty() && !r.merge.isEmpty() && !p.runs.isEmpty() && p.runs.last().merge == r.merge) return;
        if (r.pageBreak && r.text.isEmpty()) { DRun b; b.pageBreak = true; p.runs << b; return; }
        if (!r.text.isEmpty() || !r.img.isNull()) {
            if (!r.merge.isEmpty()) r.text = QString::fromUtf8("«%1»").arg(r.merge);
            p.runs << r;
        }
        if (r.pageBreak) { DRun b; b.pageBreak = true; p.runs << b; }
    }

    void parseInline(QXmlStreamReader& x, DPara& p, int rev, const QString& author, qint64 when, const QString& merge) {
        // children of p, ins, del, hyperlink, smartTag, sdtContent, fldSimple
        while (x.readNextStartElement()) {
            auto n = x.name();
            if (n == u"r") parseRun(x, p, rev, author, when, merge);
            else if (n == u"ins" || n == u"del") {
                int k = n == u"ins" ? RevInsert : RevDelete;
                QString a = x.attributes().value("w:author").toString();
                qint64 t = QDateTime::fromString(x.attributes().value("w:date").toString(), Qt::ISODate).toSecsSinceEpoch();
                parseInline(x, p, k, a, t, merge);
            } else if (n == u"fldSimple") {
                static const QRegularExpression re("MERGEFIELD\\s+\"?([^\\s\"\\\\]+)");
                auto m = re.match(x.attributes().value("w:instr").toString());
                QString name = m.hasMatch() ? m.captured(1) : QString();
                int before = int(p.runs.size());
                QString pc = name.isEmpty() ? Fields::fromWord(x.attributes().value("w:instr").toString()) : QString();
                if (!pc.isEmpty()) { powerCode = pc; ++powerId; }
                parseInline(x, p, rev, author, when, name);
                if (!pc.isEmpty()) powerCode.clear();
                // collapse multiple result runs of one merge field into one
                if (!name.isEmpty() && p.runs.size() > before + 1) {
                    DRun first = p.runs[before];
                    while (p.runs.size() > before) p.runs.removeLast();
                    p.runs << first;
                }
            } else if (n == u"hyperlink" || n == u"smartTag" || n == u"sdt" || n == u"sdtContent" || n == u"customXml")
                parseInline(x, p, rev, author, when, merge);
            else if (n == u"pPr") parsePPr(x, p);
            else x.skipCurrentElement();
        }
    }

    void parsePPr(QXmlStreamReader& x, DPara& p) {
        while (x.readNextStartElement()) {
            auto n = x.name();
            if (n == u"pStyle") { p.style = styleNames.value(x.attributes().value("w:val").toString(), x.attributes().value("w:val").toString()); x.skipCurrentElement(); }
            else if (n == u"jc") { p.jc = x.attributes().value("w:val").toString(); x.skipCurrentElement(); }
            else if (n == u"pageBreakBefore") { p.pageBreakBefore = on(x); x.skipCurrentElement(); }
            else if (n == u"numPr") {
                while (x.readNextStartElement()) {
                    if (x.name() == u"ilvl") p.ilvl = x.attributes().value("w:val").toInt();
                    else if (x.name() == u"numId") p.numId = x.attributes().value("w:val").toInt();
                    x.skipCurrentElement();
                }
                if (p.ilvl < 0 && p.numId) p.ilvl = 0;
            } else x.skipCurrentElement();
        }
    }

    DPara parsePara(QXmlStreamReader& x) {
        DPara p;
        fieldState = 0;
        parseInline(x, p, RevNone, {}, 0, {});
        return p;
    }

    QList<QList<DCell>> parseTable(QXmlStreamReader& x) {
        QList<QList<DCell>> rows;
        while (x.readNextStartElement()) {
            if (x.name() != u"tr") { x.skipCurrentElement(); continue; }
            QList<DCell> row;
            while (x.readNextStartElement()) {
                if (x.name() != u"tc") { x.skipCurrentElement(); continue; }
                DCell cell;
                while (x.readNextStartElement()) {
                    auto n = x.name();
                    if (n == u"p") cell.paras << parsePara(x);
                    else if (n == u"tcPr") {
                        while (x.readNextStartElement()) {
                            if (x.name() == u"gridSpan") cell.span = std::max(1, x.attributes().value("w:val").toInt());
                            else if (x.name() == u"vMerge") cell.vmergeCont = x.attributes().value("w:val") != u"restart";
                            x.skipCurrentElement();
                        }
                    } else if (n == u"tbl") {
                        // nested table: flatten its text
                        for (auto& r : parseTable(x)) for (auto& c : r) cell.paras << c.paras;
                    } else x.skipCurrentElement();
                }
                row << cell;
            }
            rows << row;
        }
        return rows;
    }

    void parseSect(QXmlStreamReader& x) {
        while (x.readNextStartElement()) {
            auto n = x.name();
            if (n == u"pgSz") {
                double w = x.attributes().value("w:w").toDouble() / 1440.0, h = x.attributes().value("w:h").toDouble() / 1440.0;
                bool land = w > h;
                double sw = land ? h : w, sh = land ? w : h;
                page.landscape = land;
                if (std::abs(sw - 8.27) < 0.1 && std::abs(sh - 11.69) < 0.1) page.paper = "A4";
                else if (std::abs(sh - 14) < 0.1) page.paper = "Legal";
                else if (std::abs(sw - 5.83) < 0.1) page.paper = "A5";
                else page.paper = "Letter";
            } else if (n == u"pgMar") {
                auto a = x.attributes();
                page.mt = std::max(0.25, a.value("w:top").toDouble() / 1440.0);
                page.mb = std::max(0.25, a.value("w:bottom").toDouble() / 1440.0);
                page.ml = std::max(0.25, a.value("w:left").toDouble() / 1440.0);
                page.mr = std::max(0.25, a.value("w:right").toDouble() / 1440.0);
            } else if (n == u"headerReference" || n == u"footerReference") {
                QString type = x.attributes().value("w:type").toString();
                QString target = rels.value(x.attributes().value("r:id").toString());
                if ((type == "default" || type.isEmpty()) && !target.isEmpty()) {
                    QString t = hfText(target);
                    if (n == u"headerReference") headerText = t; else footerText = t;
                }
            } else if (n == u"titlePg") page.firstPageHeader = !on(x);
            x.skipCurrentElement();
        }
    }
};

QString mapStyle(const DocEdit* ed, const Importer& im, const DPara& p) {
    if (p.numId > 0) {
        QString fmt = im.numFormats.value(QString::number(p.numId)).value(std::max(0, p.ilvl));
        bool numbered = !fmt.isEmpty() && fmt != "bullet" && fmt != "none";
        if (ed->styles.find(p.style) && ed->styles.find(p.style)->isList()) return p.style;
        if (numbered) return ed->styles.roleStyle("number");
        return ed->styles.roleStyle(p.ilvl > 0 ? "bullet2" : "bullet");
    }
    if (ed->styles.find(p.style)) return p.style;
    QString s = p.style.toLower();
    if (s == "title") return ed->styles.roleStyle("title");
    if (s == "heading 1" && ed->styles.find("Heading 1")) return "Heading 1";
    if (s.startsWith("heading") || s == "subtitle") return ed->styles.roleStyle("subhead");
    if (s.contains("list bullet")) return ed->styles.roleStyle(s.contains('2') ? "bullet2" : "bullet");
    if (s.contains("list number")) return ed->styles.roleStyle("number");
    if (s == "no spacing") return ed->styles.roleStyle("single");
    return ed->styles.roleStyle("body");
}

void insertPara(DocEdit* ed, QTextCursor& c, const Importer& im, const DPara& p, bool newBlock, int& imgCounter) {
    if (newBlock) c.insertBlock();
    QString sname = mapStyle(ed, im, p);
    const ParaStyle* st = ed->styles.find(sname);
    if (!st) st = &ed->styles.bodyText();
    ParaStyle style = *st;
    ed->applyStyleToBlock(c, style, nullptr);
    if (!p.jc.isEmpty() || p.pageBreakBefore) {
        QTextBlockFormat bf;
        if (p.jc == "center") bf.setAlignment(Qt::AlignHCenter);
        else if (p.jc == "right" || p.jc == "end") bf.setAlignment(Qt::AlignRight);
        else if (p.jc == "both" || p.jc == "distribute") bf.setAlignment(Qt::AlignJustify);
        else if (p.jc == "left" || p.jc == "start") bf.setAlignment(Qt::AlignLeft);
        if (p.pageBreakBefore) bf.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        c.mergeBlockFormat(bf);
    }
    QTextCharFormat base = style.charFormat();
    bool firstText = true;
    for (const DRun& r : p.runs) {
        if (r.pageBreak) {
            c.insertBlock();
            ed->applyStyleToBlock(c, style, nullptr);
            QTextBlockFormat bf;
            bf.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
            c.mergeBlockFormat(bf);
            continue;
        }
        if (!r.img.isNull()) {
            QString name = QString("docx-image-%1").arg(++imgCounter);
            ed->document()->addResource(QTextDocument::ImageResource, QUrl(name), r.img);
            QTextImageFormat imf;
            imf.setName(name);
            if (r.imgSize.width() > 0) { imf.setWidth(r.imgSize.width()); imf.setHeight(r.imgSize.height()); }
            c.insertImage(imf);
            continue;
        }
        QString text = r.text;
        // drop the bullet/number prefix that list exports carry
        if (firstText && style.isList()) {
            static const QRegularExpression pre(QString::fromUtf8("^(\\x{2022}|\\x{25E6}|\\x{25AA}|[0-9]+\\.|[a-z]+\\.|[ivxlc]+\\.)\\t"));
            text.remove(pre);
        }
        firstText = false;
        if (text.isEmpty()) continue;
        QTextCharFormat f = base;
        f.merge(r.fmt);
        if (!r.power.isEmpty()) {
            f.setProperty(Prop::FieldCode, r.power);
            f.setProperty(Prop::FieldId, r.powerId);
        }
        if (!r.merge.isEmpty()) {
            f.setProperty(Prop::MergeField, r.merge);
            f.setBackground(QColor(222, 226, 232));
        }
        if (r.rev != RevNone) {
            f.setProperty(Prop::RevType, r.rev);
            f.setProperty(Prop::RevAuthor, r.author);
            f.setProperty(Prop::RevTime, r.time);
            if (r.rev == RevInsert) {
                f.setForeground(QColor(25, 70, 175));
                f.setFontUnderline(true);
                f.setUnderlineStyle(QTextCharFormat::DashUnderline);
            } else {
                if (r.fmt.foreground().style() != Qt::NoBrush) f.setProperty(Prop::RevOrigFg, r.fmt.foreground().color().name());
                f.setForeground(QColor(185, 30, 30));
                f.setFontStrikeOut(true);
            }
        }
        c.insertText(text, f);
    }
}

} // namespace

bool readDocx(const QString& path, DocEdit* ed, QString* error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = f.errorString(); return false; }
    Importer im;
    if (!im.zip.open(f.readAll()) || !im.zip.contains("word/document.xml")) {
        if (error) *error = "This is not a Word .docx file.";
        return false;
    }
    im.readStyles();
    im.readRels();
    im.readNumbering();
    bool ok = false;
    QXmlStreamReader x(im.zip.read("word/document.xml", &ok));
    if (!ok) { if (error) *error = "The document part could not be decompressed."; return false; }

    QList<DItem> items;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement() && x.name() == u"body") {
            while (x.readNextStartElement()) {
                auto n = x.name();
                if (n == u"p") { DItem it; it.p = im.parsePara(x); items << it; }
                else if (n == u"tbl") { DItem it; it.isTable = true; it.rows = im.parseTable(x); items << it; }
                else if (n == u"sectPr") im.parseSect(x);
                else if (n == u"sdt") {
                    // content controls at body level: take their paragraphs
                    while (x.readNextStartElement()) {
                        if (x.name() == u"sdtContent") {
                            while (x.readNextStartElement()) {
                                if (x.name() == u"p") { DItem it; it.p = im.parsePara(x); items << it; }
                                else x.skipCurrentElement();
                            }
                        } else x.skipCurrentElement();
                    }
                } else x.skipCurrentElement();
            }
        }
    }
    if (x.hasError()) { if (error) *error = "The Word file is damaged: " + x.errorString(); return false; }

    ed->page = im.page;
    ed->page.header = im.headerText;
    ed->page.footer = im.footerText;
    QTextDocument* doc = ed->document();
    doc->clear();
    QTextCursor c(doc);
    c.beginEditBlock();
    bool first = true;
    int imgCounter = 0;
    for (const DItem& it : items) {
        if (!it.isTable) {
            insertPara(ed, c, im, it.p, !first, imgCounter);
            first = false;
            continue;
        }
        if (it.rows.isEmpty()) continue;
        int cols = 0;
        for (auto& r : it.rows) { int n = 0; for (auto& cell : r) n += cell.span; cols = std::max(cols, n); }
        if (!first) c.insertBlock();
        first = false;
        QTextTableFormat tf;
        tf.setBorder(1);
        tf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
        tf.setCellPadding(4);
        tf.setCellSpacing(0);
        tf.setBorderCollapse(true);
        tf.setWidth(QTextLength(QTextLength::PercentageLength, 100));
        QTextTable* t = c.insertTable(int(it.rows.size()), std::max(1, cols), tf);
        for (int r = 0; r < it.rows.size(); ++r) {
            int col = 0;
            for (const DCell& cell : it.rows[r]) {
                if (col >= cols) break;
                if (cell.span > 1) t->mergeCells(r, col, 1, cell.span);
                QTextCursor cc = t->cellAt(r, col).firstCursorPosition();
                bool firstPara = true;
                for (const DPara& p : cell.paras) {
                    DPara q = p;
                    if (q.style.isEmpty()) q.style = "Body Single";
                    insertPara(ed, cc, im, q, !firstPara, imgCounter);
                    firstPara = false;
                }
                if (cell.paras.isEmpty()) {
                    DPara q; q.style = "Body Single";
                    insertPara(ed, cc, im, q, false, imgCounter);
                }
                col += cell.span;
            }
        }
        c.setPosition(t->lastPosition() + 1);
    }
    if (first) {
        DPara empty;
        insertPara(ed, c, im, empty, false, imgCounter);
    }
    c.endEditBlock();
    doc->setModified(false);
    return true;
}
