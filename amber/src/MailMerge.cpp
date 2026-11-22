#include "MailMerge.h"
#include "DocEdit.h"
#include <algorithm>
#include <QFile>
#include <QJsonArray>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentFragment>

QString MergeData::value(int row, const QString& field) const {
    int c = headers.indexOf(field);
    if (c < 0) {
        for (int i = 0; i < headers.size(); ++i)
            if (headers[i].compare(field, Qt::CaseInsensitive) == 0) { c = i; break; }
    }
    if (c < 0 || row < 0 || row >= rows.size()) return {};
    return rows[row].value(c);
}

QJsonObject MergeData::toJson() const {
    QJsonObject o;
    o["path"] = path;
    o["headers"] = QJsonArray::fromStringList(headers);
    QJsonArray rs;
    for (auto& r : rows) rs.append(QJsonArray::fromStringList(r));
    o["rows"] = rs;
    return o;
}

MergeData MergeData::fromJson(const QJsonObject& o) {
    MergeData d;
    d.path = o["path"].toString();
    for (auto v : o["headers"].toArray()) d.headers << v.toString();
    for (auto r : o["rows"].toArray()) {
        QStringList row;
        for (auto v : r.toArray()) row << v.toString();
        d.rows << row;
    }
    return d;
}

QList<QStringList> MergeData::parseDelimited(const QString& textIn) {
    QString text = textIn;
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
    QString firstLine = text.section('\n', 0, 0);
    QChar delim = ',';
    int commas = firstLine.count(','), tabs = firstLine.count('\t'), semis = firstLine.count(';');
    if (tabs > commas && tabs >= semis) delim = '\t';
    else if (semis > commas) delim = ';';

    QList<QStringList> out;
    QStringList row;
    QString field;
    bool inQ = false;
    for (int i = 0; i < text.size(); ++i) {
        QChar ch = text[i];
        if (inQ) {
            if (ch == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') { field += '"'; ++i; }
                else inQ = false;
            } else field += ch;
        } else if (ch == '"') {
            inQ = true;
        } else if (ch == delim) {
            row << field; field.clear();
        } else if (ch == '\n' || ch == '\r') {
            if (ch == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
            row << field; field.clear();
            if (!(row.size() == 1 && row[0].isEmpty())) out << row;
            row.clear();
        } else field += ch;
    }
    if (!field.isEmpty() || !row.isEmpty()) { row << field; out << row; }
    return out;
}

MergeData MergeData::loadCsv(const QString& path, QString* error) {
    MergeData d;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return d;
    }
    QList<QStringList> all = parseDelimited(QString::fromUtf8(f.readAll()));
    if (all.isEmpty()) {
        if (error) *error = "The file is empty.";
        return d;
    }
    d.path = path;
    for (auto h : all.takeFirst()) d.headers << h.trimmed();
    d.rows = all;
    return d;
}

int performMerge(DocEdit* src, DocEdit* out, const MergeData& data, int from, int to,
                 const QString& filterField, const QString& filterValue) {
    out->styles = src->styles;
    out->page = src->page;
    QTextDocument* od = out->document();
    od->clear();
    QTextCursor oc(od);
    oc.beginEditBlock();
    int merged = 0;
    from = std::max(0, from);
    to = std::min(int(data.rows.size()) - 1, to);
    for (int r = from; r <= to; ++r) {
        if (!filterField.isEmpty() &&
            data.value(r, filterField).compare(filterValue, Qt::CaseInsensitive) != 0) continue;
        QTextDocument* t = src->document()->clone();
        // replace fields, last first so positions stay valid
        QList<DocEdit::Piece> runs;
        for (QTextBlock b = t->begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it) {
                QTextFragment fr = it.fragment();
                if (fr.charFormat().hasProperty(Prop::MergeField))
                    runs.append({fr.position(), fr.position() + fr.length(), fr.charFormat()});
            }
        // join adjacent fragments of the same field
        QList<DocEdit::Piece> fields;
        for (auto& p : runs) {
            if (!fields.isEmpty() && fields.last().b == p.a &&
                fields.last().f.stringProperty(Prop::MergeField) == p.f.stringProperty(Prop::MergeField))
                fields.last().b = p.b;
            else fields.append(p);
        }
        QTextCursor tc(t);
        for (int i = fields.size() - 1; i >= 0; --i) {
            tc.setPosition(fields[i].a);
            tc.setPosition(fields[i].b, QTextCursor::KeepAnchor);
            QTextCharFormat f = DocEdit::cleanFormat(fields[i].f);
            tc.insertText(data.value(r, fields[i].f.stringProperty(Prop::MergeField)), f);
        }
        if (merged > 0) {
            oc.movePosition(QTextCursor::End);
            oc.insertBlock();
        }
        const int startBlock = oc.blockNumber();
        QTextBlockFormat firstFmt = t->begin().blockFormat();
        QTextCharFormat firstChar = t->begin().charFormat();
        firstFmt.clearProperty(QTextFormat::ObjectIndex);
        QTextCursor all(t);
        all.select(QTextCursor::Document);
        oc.insertFragment(all.selection());
        // insertFragment merges the first paragraph into the current one; give it back its format
        QTextCursor fix(od->findBlockByNumber(startBlock));
        if (merged > 0) firstFmt.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        fix.mergeBlockFormat(firstFmt);
        fix.setBlockCharFormat(firstChar);
        delete t;
        ++merged;
    }
    oc.endEditBlock();
    // the first block of each record was merged into the block we inserted; make sure the break survived
    out->assignMissingStyles();
    return merged;
}
