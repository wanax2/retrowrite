#pragma once
#include "MailMerge.h"
#include <QString>

class DocEdit;

struct DocMeta {
    QString title = "Untitled";
    qint64 created = 0;
    qint64 revised = 0;
    MergeData merge;
};

namespace FileFormats {
QString openFilter();
QString saveFilter();
QString defaultSuffixForFilter(const QString& filter);
bool isNative(const QString& path);

bool load(const QString& path, DocEdit* ed, DocMeta& meta, QString* error);
bool save(const QString& path, DocEdit* ed, DocMeta& meta, QString* error);

QByteArray toNative(DocEdit* ed, const DocMeta& meta);
bool fromNative(const QByteArray& data, DocEdit* ed, DocMeta& meta, QString* error);
bool fromWebHtml(const QString& html, DocEdit* ed, DocMeta& meta);
}
