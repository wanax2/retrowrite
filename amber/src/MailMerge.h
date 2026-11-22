#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

class DocEdit;

// Data file for a merge: first row = field names.
struct MergeData {
    QString path;
    QStringList headers;
    QList<QStringList> rows;

    bool isEmpty() const { return headers.isEmpty(); }
    QString value(int row, const QString& field) const;
    QJsonObject toJson() const;
    static MergeData fromJson(const QJsonObject& o);
    static MergeData loadCsv(const QString& path, QString* error);
    static QList<QStringList> parseDelimited(const QString& text);
};

// Builds one copy of `src` per record (from..to, 0-based, inclusive) into `out`,
// separated by page breaks. Returns the number of records merged.
int performMerge(DocEdit* src, DocEdit* out, const MergeData& data, int from, int to,
                 const QString& filterField = {}, const QString& filterValue = {});
