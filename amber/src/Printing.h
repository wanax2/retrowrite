#pragma once
#include <QString>

class DocEdit;
class QPrinter;
class QWidget;

namespace Printing {
void setupPrinter(DocEdit* ed, QPrinter* printer);
bool paint(DocEdit* ed, QPrinter* printer, QString* error = nullptr);
bool exportPdf(DocEdit* ed, const QString& path, QString* error);
void print(DocEdit* ed, QWidget* parent, int onlyPage = 0);   // onlyPage > 0 presets the range to that page
void preview(DocEdit* ed, QWidget* parent);
}
