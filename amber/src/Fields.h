#pragma once
#include <QHash>
#include <QList>
#include <QString>

class DocEdit;
class DocWindow;
class QTextDocument;

// Ami Pro's Power Fields: bits of text that work themselves out - the date, the page number,
// the file name, a running number, a sum. Each field keeps its code in the text format
// (Prop::FieldCode), so it can be updated whenever you like and saved with the document.
namespace Fields {

struct Def {
    QString name;      // DATE
    QString example;   // DATE "MMMM d, yyyy"
    QString help;
};
QList<Def> catalog();

struct Run { int a = 0, b = 0; QString code; int id = 0; };
QList<Run> runs(QTextDocument* doc);

// Work out a field. seq carries the running numbers for SEQ fields through one update pass.
QString evaluate(const QString& code, DocWindow* w, int pos, QHash<QString, int>* seq = nullptr);
double calc(const QString& expr, bool* ok);       // + - * / ( ) and numbers

void insert(DocWindow* w, const QString& code);   // at the cursor
int updateAll(DocWindow* w);                      // returns how many fields were updated
bool updateAtCursor(DocWindow* w);
bool goTo(DocEdit* e, bool forward);              // select the next or previous field

QString toWord(const QString& code);              // Word field instruction, or empty when Word has none
QString fromWord(const QString& instruction);     // our code for a Word field, or empty
}
