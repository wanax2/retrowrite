#include "Fields.h"
#include "Common.h"
#include "DocEdit.h"
#include "DocWindow.h"
#include <QDateTime>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <cmath>

namespace Fields {

QList<Def> catalog() {
    return {
        {"DATE", "DATE \"MMMM d, yyyy\"", "Today's date. The format uses d, dd, ddd, dddd, M, MM, MMM, MMMM, yy, yyyy."},
        {"TIME", "TIME \"h:mm AP\"", "The time now. h hours, mm minutes, ss seconds, AP for AM/PM."},
        {"CREATEDATE", "CREATEDATE \"M/d/yy\"", "The date the document was created."},
        {"REVISIONDATE", "REVISIONDATE \"M/d/yy\"", "The date the document was last saved."},
        {"PAGE", "PAGE", "The number of the page the field is on."},
        {"NUMPAGES", "NUMPAGES", "How many pages the document has."},
        {"FILENAME", "FILENAME", "The document's file name."},
        {"PATH", "PATH", "The document's full path."},
        {"TITLE", "TITLE", "The document's title."},
        {"AUTHOR", "AUTHOR", "Your name, from User Setup."},
        {"WORDS", "WORDS", "How many words the document has."},
        {"SEQ", "SEQ Figure", "A running number: the first SEQ Figure is 1, the next 2, and so on."},
        {"CALC", "CALC 12.5 * 4 + 10", "Arithmetic: + - * / and parentheses."},
    };
}

static void split(const QString& code, QString& name, QString& arg) {
    QString c = code.trimmed();
    int sp = int(c.indexOf(' '));
    name = (sp < 0 ? c : c.left(sp)).toUpper();
    arg = sp < 0 ? QString() : c.mid(sp + 1).trimmed();
    if (arg.size() >= 2 && arg.startsWith('"') && arg.endsWith('"')) arg = arg.mid(1, arg.size() - 2);
}

QList<Run> runs(QTextDocument* doc) {
    QList<Run> out;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            QTextFragment fr = it.fragment();
            QString code = fr.charFormat().stringProperty(Prop::FieldCode);
            if (code.isEmpty()) continue;
            int id = fr.charFormat().intProperty(Prop::FieldId);
            if (!out.isEmpty() && out.last().b == fr.position() && out.last().id == id && out.last().code == code)
                out.last().b = fr.position() + fr.length();
            else
                out << Run{fr.position(), fr.position() + fr.length(), code, id};
        }
    }
    return out;
}

// ---------------------------------------------------------------- arithmetic

namespace {
struct Calc {
    QString s;
    int i = 0;
    bool ok = true;
    void ws() { while (i < s.size() && s[i].isSpace()) ++i; }
    double expr() {
        double v = term();
        for (;;) {
            ws();
            if (i < s.size() && s[i] == '+') { ++i; v += term(); }
            else if (i < s.size() && s[i] == '-') { ++i; v -= term(); }
            else return v;
        }
    }
    double term() {
        double v = factor();
        for (;;) {
            ws();
            if (i < s.size() && s[i] == '*') { ++i; v *= factor(); }
            else if (i < s.size() && s[i] == '/') {
                ++i;
                double d = factor();
                if (d == 0) ok = false;
                else v /= d;
            } else return v;
        }
    }
    double factor() {
        ws();
        if (i < s.size() && s[i] == '-') { ++i; return -factor(); }
        if (i < s.size() && s[i] == '(') {
            ++i;
            double v = expr();
            ws();
            if (i < s.size() && s[i] == ')') ++i;
            else ok = false;
            return v;
        }
        int st = i;
        while (i < s.size() && (s[i].isDigit() || s[i] == '.' || s[i] == ',')) ++i;
        if (st == i) { ok = false; return 0; }
        bool good = false;
        double v = s.mid(st, i - st).remove(',').toDouble(&good);
        if (!good) ok = false;
        return v;
    }
};
}

double calc(const QString& expr, bool* ok) {
    Calc c;
    c.s = expr;
    double v = c.expr();
    c.ws();
    if (c.i != c.s.size()) c.ok = false;
    if (ok) *ok = c.ok;
    return v;
}

// ---------------------------------------------------------------- evaluation

QString evaluate(const QString& code, DocWindow* w, int pos, QHash<QString, int>* seq) {
    QString name, arg;
    split(code, name, arg);
    QLocale loc;
    DocEdit* e = w ? w->edit() : nullptr;
    auto date = [&](qint64 secs, const QString& def) {
        QDateTime t = secs > 0 ? QDateTime::fromSecsSinceEpoch(secs) : QDateTime::currentDateTime();
        return loc.toString(t, arg.isEmpty() ? def : arg);
    };
    if (name == "DATE") return loc.toString(QDateTime::currentDateTime(), arg.isEmpty() ? QString("MMMM d, yyyy") : arg);
    if (name == "TIME") return loc.toString(QDateTime::currentDateTime(), arg.isEmpty() ? QString("h:mm AP") : arg);
    if (name == "CREATEDATE") return date(w ? w->meta.created : 0, "M/d/yy");
    if (name == "REVISIONDATE") return date(w ? w->meta.revised : 0, "M/d/yy");
    if (name == "PAGE") return QString::number(e ? e->pageOf(pos) : 1);
    if (name == "NUMPAGES") return QString::number(e ? e->pageCount() : 1);
    if (name == "FILENAME") return w ? (w->filePath.isEmpty() ? w->displayName() : QFileInfo(w->filePath).fileName()) : QString();
    if (name == "PATH") return w ? (w->filePath.isEmpty() ? w->displayName() : QFileInfo(w->filePath).absoluteFilePath()) : QString();
    if (name == "TITLE") return w ? w->meta.title : QString();
    if (name == "AUTHOR") return e ? e->author : QString();
    if (name == "WORDS") return QString::number(e ? e->wordCount() : 0);
    if (name == "SEQ") {
        QString key = arg.isEmpty() ? QString("Default") : arg;
        int n = seq ? ++(*seq)[key] : 1;
        return QString::number(n);
    }
    if (name == "CALC") {
        bool ok = false;
        double v = calc(arg, &ok);
        if (!ok) return "[error]";
        if (std::abs(v - std::round(v)) < 1e-9) return loc.toString(qint64(std::llround(v)));
        return loc.toString(v, 'f', 2);
    }
    return "[" + name + "?]";
}

// ---------------------------------------------------------------- editing

static int nextId(QTextDocument* doc) {
    int m = 0;
    for (const Run& r : runs(doc)) m = std::max(m, r.id);
    return m + 1;
}

void insert(DocWindow* w, const QString& code) {
    DocEdit* e = w->edit();
    QTextCursor c = e->textCursor();
    QTextCharFormat base = DocEdit::cleanFormat(c.charFormat());
    base.clearProperty(Prop::FieldCode);
    base.clearProperty(Prop::FieldId);
    base.clearProperty(Prop::MergeField);
    QHash<QString, int> seq;
    // SEQ fields count the ones before them
    for (const Run& r : runs(e->document())) {
        if (r.a >= c.selectionStart()) break;
        QString n, a;
        split(r.code, n, a);
        if (n == "SEQ") ++seq[a.isEmpty() ? QString("Default") : a];
    }
    QTextCharFormat f = base;
    f.setProperty(Prop::FieldCode, code.trimmed());
    f.setProperty(Prop::FieldId, nextId(e->document()));
    c.beginEditBlock();
    c.removeSelectedText();
    int at = c.position();
    QString text = evaluate(code, w, at, &seq);
    if (text.isEmpty()) text = " ";
    c.insertText(text, f);
    c.setCharFormat(base);
    c.endEditBlock();
    e->setTextCursor(c);
    e->setCurrentCharFormat(base);
}

static int update(DocWindow* w, int only) {
    DocEdit* e = w->edit();
    QTextDocument* doc = e->document();
    QList<Run> list = runs(doc);
    if (list.isEmpty()) return 0;
    QHash<QString, int> seq;
    QStringList values;
    for (const Run& r : list) values << evaluate(r.code, w, r.a, &seq);
    QTextCursor c(doc);
    c.beginEditBlock();
    int n = 0;
    for (int i = int(list.size()) - 1; i >= 0; --i) {
        const Run& r = list[i];
        if (only >= 0 && i != only) continue;
        QTextCursor sel(doc);
        sel.setPosition(r.a);
        sel.setPosition(r.b, QTextCursor::KeepAnchor);
        if (sel.selectedText() == values[i]) { ++n; continue; }
        QTextCursor fc(doc);
        fc.setPosition(r.a + 1);
        QTextCharFormat f = fc.charFormat();
        sel.insertText(values[i].isEmpty() ? QString(" ") : values[i], f);
        ++n;
    }
    c.endEditBlock();
    return n;
}

int updateAll(DocWindow* w) { return update(w, -1); }

bool updateAtCursor(DocWindow* w) {
    int pos = w->edit()->textCursor().position();
    QList<Run> list = runs(w->edit()->document());
    for (int i = 0; i < list.size(); ++i)
        if (pos >= list[i].a && pos <= list[i].b) return update(w, i) > 0;
    return false;
}

bool goTo(DocEdit* e, bool forward) {
    QList<Run> list = runs(e->document());
    if (list.isEmpty()) return false;
    QTextCursor c = e->textCursor();
    int pos = forward ? c.selectionEnd() : c.selectionStart();
    const Run* hit = nullptr;
    if (forward) {
        for (const Run& r : list) if (r.a >= pos) { hit = &r; break; }
        if (!hit) hit = &list.first();
    } else {
        for (int i = int(list.size()) - 1; i >= 0; --i) if (list[i].b <= pos) { hit = &list[i]; break; }
        if (!hit) hit = &list.last();
    }
    c.setPosition(hit->a);
    c.setPosition(hit->b, QTextCursor::KeepAnchor);
    e->setTextCursor(c);
    e->ensureCursorVisible();
    return true;
}

// ---------------------------------------------------------------- Word

static QString toWordFormat(QString f) { return f.replace("AP", "AM/PM").replace("ap", "am/pm"); }
static QString fromWordFormat(QString f) { return f.replace("AM/PM", "AP").replace("am/pm", "ap"); }

QString toWord(const QString& code) {
    QString name, arg;
    split(code, name, arg);
    auto withFmt = [&](const QString& word) {
        return arg.isEmpty() ? word : QString("%1 \\@ \"%2\"").arg(word, toWordFormat(arg));
    };
    if (name == "DATE") return withFmt("DATE");
    if (name == "TIME") return withFmt("TIME");
    if (name == "CREATEDATE") return withFmt("CREATEDATE");
    if (name == "REVISIONDATE") return withFmt("SAVEDATE");
    if (name == "PAGE" || name == "NUMPAGES" || name == "FILENAME" || name == "TITLE" || name == "AUTHOR") return name;
    if (name == "PATH") return "FILENAME \\p";
    if (name == "WORDS") return "NUMWORDS";
    if (name == "SEQ") return "SEQ " + (arg.isEmpty() ? QString("Default") : arg);
    if (name == "CALC") return "= " + arg;
    return {};
}

QString fromWord(const QString& instruction) {
    QString t = instruction.simplified();
    if (t.isEmpty()) return {};
    static const QRegularExpression fmtRe("\\\\@\\s*\"([^\"]*)\"");
    QString fmt;
    auto m = fmtRe.match(t);
    if (m.hasMatch()) fmt = fromWordFormat(m.captured(1));
    QString word = t.section(' ', 0, 0).toUpper();
    auto withFmt = [&](const QString& ours) { return fmt.isEmpty() ? ours : QString("%1 \"%2\"").arg(ours, fmt); };
    if (word == "DATE") return withFmt("DATE");
    if (word == "TIME") return withFmt("TIME");
    if (word == "CREATEDATE") return withFmt("CREATEDATE");
    if (word == "SAVEDATE") return withFmt("REVISIONDATE");
    if (word == "PAGE" || word == "NUMPAGES" || word == "TITLE" || word == "AUTHOR") return word;
    if (word == "FILENAME") return t.contains("\\p") ? QString("PATH") : QString("FILENAME");
    if (word == "NUMWORDS") return "WORDS";
    if (word == "SEQ") return "SEQ " + t.section(' ', 1, 1);
    if (t.startsWith('=')) return "CALC " + t.mid(1).section("\\", 0, 0).trimmed();
    return {};
}

}  // namespace Fields
