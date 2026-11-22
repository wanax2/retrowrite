#pragma once
#include <QString>

class DocEdit;

// Microsoft Word .docx export and import, including tracked changes,
// merge fields, tables, inline pictures, headers and footers.
bool writeDocx(DocEdit* ed, const QString& title, const QString& path, QString* error);
bool readDocx(const QString& path, DocEdit* ed, QString* error);
