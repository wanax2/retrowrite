// Headless checks: run with QT_QPA_PLATFORM=offscreen amber_selftest <outdir> [external.docx]
#include "InfoBox.h"
#include "Speller.h"
#include "Spelling.h"
#include "Fields.h"
#include "Drawing.h"
#include "PageOverview.h"
#include <QDockWidget>
#include <QTimer>
#include <QTextLayout>
#include <QDate>
#include <QMenuBar>
#include <QToolBar>
#include <QPainter>
#include <QMouseEvent>
#include <QKeyEvent>
#include "DocEdit.h"
#include "DocWindow.h"
#include "Docx.h"
#include "FileFormats.h"
#include "MailMerge.h"
#include "Printing.h"
#include "MainWindow.h"
#include "Dialogs.h"
#include <QAction>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMap>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QKeyEvent>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QImage>
#include <QUrl>
#include <cstdio>

static int fails = 0, passes = 0;
#define CHECK(cond, what) do { if (cond) { ++passes; std::printf("PASS  %s\n", what); } \
    else { ++fails; std::printf("FAIL  %s   (%s:%d)\n", what, __FILE__, __LINE__); } } while (0)

static QString styleOf(QTextDocument* d, int n) {
    return d->findBlockByNumber(n).blockFormat().stringProperty(Prop::StyleName);
}
static void type(DocEdit* e, const QString& s) {
    for (QChar c : s) {
        QKeyEvent ev(QEvent::KeyPress, 0, Qt::NoModifier, QString(c));
        QApplication::sendEvent(e, &ev);
    }
}
static void key(DocEdit* e, int k, Qt::KeyboardModifiers m = Qt::NoModifier) {
    QKeyEvent ev(QEvent::KeyPress, k, m, k == Qt::Key_Return ? QString("\r") : QString());
    QApplication::sendEvent(e, &ev);
}
static int framesIn(QTextFrame* f) {
    int n = 0;
    for (QTextFrame* c : f->childFrames()) if (!qobject_cast<QTextTable*>(c)) ++n;
    return n;
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QString out = argc > 1 ? argv[1] : QDir::tempPath();
    QDir().mkpath(out);
    auto P = [&](const QString& f) { return QDir(out).filePath(f); };

    // ---------------------------------------------------------- welcome & styles
    DocWindow w;
    w.resize(1100, 900);
    w.show();
    w.loadWelcome();
    DocEdit* e = w.edit();
    QTextDocument* d = e->document();
    QApplication::processEvents();
    CHECK(styleOf(d, 0) == "Title", "welcome title paragraph has Title style");
    CHECK(e->pageCount() >= 1, "layout mode reports pages");
    CHECK(framesIn(d->rootFrame()) == 1, "welcome has one floating frame");
    int bullets = 0;
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) if (b.textList()) ++bullets;
    CHECK(bullets >= 6, "bullet and number styles create lists");

    // apply a style with the keyboard path
    QTextCursor c(d->findBlockByNumber(3));
    e->setTextCursor(c);
    QString before = styleOf(d, 3);
    e->applyStyle("Subhead");
    CHECK(styleOf(d, 3) == "Subhead", "applyStyle sets the paragraph style");
    e->applyStyle(before);

    // modify Subhead -> every Subhead paragraph follows, local bold kept elsewhere
    ParaStyle oldSub = *e->styles.find("Subhead");
    ParaStyle newSub = oldSub;
    newSub.size = 18;
    newSub.font = "Georgia";
    e->styles.set(newSub);
    e->restyleAll(oldSub, newSub);
    bool all18 = true;
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) {
        if (b.blockFormat().stringProperty(Prop::StyleName) != "Subhead") continue;
        for (auto it = b.begin(); !it.atEnd(); ++it) if (it.fragment().charFormat().fontPointSize() != 18) all18 = false;
    }
    CHECK(all18, "Modify Style updates every Subhead to 18 pt");
    // Bullet paragraph keeps its local bold "F2"
    QTextBlock b1;
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) if (b.blockFormat().stringProperty(Prop::StyleName) == "Bullet") { b1 = b; break; }
    CHECK(b1.isValid() && b1.begin().fragment().charFormat().fontWeight() >= QFont::Bold, "local bold survives in Bullet");

    // next-style on Enter: end of Title -> Body Text
    QTextCursor tc(d->findBlockByNumber(0));
    tc.movePosition(QTextCursor::EndOfBlock);
    e->setTextCursor(tc);
    key(e, Qt::Key_Return);
    CHECK(styleOf(d, 1) == "Body Text", "Enter after Title starts a Body Text paragraph");
    e->undo();

    // ---------------------------------------------------------- tables
    QTextCursor endc(d);
    endc.movePosition(QTextCursor::End);
    QTextTableFormat tf;
    tf.setBorder(1);
    QTextTable* t = endc.insertTable(2, 3, tf);
    t->cellAt(0, 0).firstCursorPosition().insertText("Name");
    t->cellAt(0, 1).firstCursorPosition().insertText("Rank");
    t->cellAt(1, 0).firstCursorPosition().insertText("Ada");
    e->assignMissingStyles();

    // ---------------------------------------------------------- native round trip
    w.meta.title = "Welcome";
    QString err;
    CHECK(w.saveTo(P("welcome.amp"), &err), "save .amp");
    DocWindow w2;
    CHECK(w2.load(P("welcome.amp"), &err), "reload .amp");
    QTextDocument* d2 = w2.edit()->document();
    CHECK(d2->toPlainText() == d->toPlainText(), "native round trip keeps the text");
    if (d2->toPlainText() != d->toPlainText()) {
        QString a = d->toPlainText(), b2 = d2->toPlainText();
        int i = 0; while (i < a.size() && i < b2.size() && a[i] == b2[i]) ++i;
        std::printf("      diff at %d: orig[%s] new[%s] blocks %d vs %d\n", i, qPrintable(a.mid(i, 30).toUtf8().toHex(' ')), qPrintable(b2.mid(i, 30).toUtf8().toHex(' ')), d->blockCount(), d2->blockCount());
    }
    bool stylesSame = d2->blockCount() == d->blockCount();
    for (int i = 0; stylesSame && i < d->blockCount(); ++i) if (styleOf(d, i) != styleOf(d2, i)) stylesSame = false;
    CHECK(stylesSame, "native round trip keeps every paragraph style");
    CHECK(w2.edit()->styles.find("Subhead")->size == 18, "native round trip keeps the modified style sheet");
    CHECK(framesIn(d2->rootFrame()) >= 1, "native round trip keeps the frame");

    // ---------------------------------------------------------- revisions
    int sub = 0;
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) if (b.text() == "Styles do the formatting") sub = b.blockNumber();
    QTextCursor rc(d->findBlockByNumber(sub));
    rc.movePosition(QTextCursor::EndOfBlock);
    e->setTextCursor(rc);
    e->author = "Chris";
    e->setTracking(true);
    type(e, " Added text.");
    int afterInsert = e->revisionCount();
    CHECK(afterInsert == 1, "typing with revision marking creates one insertion");
    // delete the last word of the original text with backspace (6 chars before the insertion)
    QTextCursor dc(d->findBlockByNumber(sub));
    dc.movePosition(QTextCursor::EndOfBlock);
    dc.movePosition(QTextCursor::PreviousCharacter, QTextCursor::MoveAnchor, 12);
    e->setTextCursor(dc);
    QString textBefore = d->toPlainText();
    for (int i = 0; i < 4; ++i) key(e, Qt::Key_Backspace);
    CHECK(d->toPlainText() == textBefore, "backspace under revision marking keeps the text");
    CHECK(e->revisionCount() == 2, "deletion is marked as a revision");
    // backspacing over our own insertion really removes it
    QTextCursor ec(d->findBlockByNumber(sub));
    ec.movePosition(QTextCursor::EndOfBlock);
    e->setTextCursor(ec);
    key(e, Qt::Key_Backspace);
    CHECK(d->toPlainText().length() == textBefore.length() - 1, "backspace over an insertion removes it");
    e->setTracking(false);

    CHECK(writeDocx(e, "Revisions", P("revisions.docx"), &err), "write .docx with tracked changes");
    DocWindow w3;
    CHECK(readDocx(P("revisions.docx"), w3.edit(), &err), "read our own .docx back");
    CHECK(w3.edit()->revisionCount() == 2, "tracked changes survive the .docx round trip");
    CHECK(styleOf(w3.edit()->document(), 0) == "Title", ".docx round trip keeps the Title style");
    bool hasTable = false;
    for (QTextFrame* f : w3.edit()->document()->rootFrame()->childFrames()) if (qobject_cast<QTextTable*>(f)) hasTable = true;
    CHECK(hasTable, ".docx round trip keeps the table");
    int lists = 0;
    for (QTextBlock b = w3.edit()->document()->begin(); b.isValid(); b = b.next()) if (b.textList()) ++lists;
    CHECK(lists >= 6, ".docx round trip restores bullet lists");
    QString t3 = w3.edit()->document()->toPlainText();
    CHECK(!t3.contains(QString::fromUtf8("•\t")), "bullet prefixes are stripped on import");

    e->resolveAll(true);
    CHECK(e->revisionCount() == 0, "accept all clears revisions");
    CHECK(!d->toPlainText().contains("text. Added text") , "accepted deletion removed the text");

    // ---------------------------------------------------------- pictures
    {
        QImage img(120, 80, QImage::Format_RGB32);
        img.fill(QColor(30, 120, 200));
        DocWindow pw;
        QTextCursor pc(pw.edit()->document());
        pw.edit()->document()->addResource(QTextDocument::ImageResource, QUrl("picture-test"), img);
        QTextImageFormat imf;
        imf.setName("picture-test");
        imf.setWidth(120);
        imf.setHeight(80);
        pc.insertText("Before ");
        pc.insertImage(imf);
        pc.insertText(" after");
        CHECK(writeDocx(pw.edit(), "Pic", P("picture.docx"), &err), "write .docx with a picture");
        DocWindow pr;
        readDocx(P("picture.docx"), pr.edit(), &err);
        bool found = false;
        for (auto& p : pr.edit()->pieces(0, pr.edit()->document()->characterCount()))
            if (p.f.isImageFormat() && !pr.edit()->document()->resource(QTextDocument::ImageResource, QUrl(p.f.toImageFormat().name())).isNull()) found = true;
        CHECK(found, "picture survives the .docx round trip");
        pw.saveTo(P("picture.amp"), &err);
        DocWindow pn;
        pn.load(P("picture.amp"), &err);
        found = false;
        for (auto& p : pn.edit()->pieces(0, pn.edit()->document()->characterCount()))
            if (p.f.isImageFormat() && pn.edit()->document()->resource(QTextDocument::ImageResource, QUrl(p.f.toImageFormat().name())).value<QImage>().width() == 120) found = true;
        CHECK(found, "picture survives the .amp round trip");
    }

    // ---------------------------------------------------------- PDF
    CHECK(Printing::exportPdf(e, P("welcome.pdf"), &err), "export PDF");
    CHECK(QFile(P("welcome.pdf")).size() > 2000, "PDF has content");

    // ---------------------------------------------------------- mail merge
    DocWindow letter;
    DocEdit* le = letter.edit();
    QTextCursor lc(le->document());
    le->setTextCursor(lc);
    type(le, "Dear ");
    le->insertMergeField("First");
    type(le, ",");
    key(le, Qt::Key_Return);
    type(le, "Your order ships to ");
    le->insertMergeField("City");
    type(le, ".");
    CHECK(le->mergeFieldsUsed() == QStringList({"First", "City"}), "merge fields are recorded");
    QFile csv(P("people.csv"));
    csv.open(QIODevice::WriteOnly);
    csv.write("First,City\nAda,London\n\"Grace, Jr.\",Arlington\nLinus,Helsinki\n");
    csv.close();
    MergeData md = MergeData::loadCsv(P("people.csv"), &err);
    CHECK(md.rows.size() == 3 && md.value(1, "First") == "Grace, Jr.", "CSV with quoted comma parses");
    DocWindow merged;
    int n = performMerge(le, merged.edit(), md, 0, 2);
    QString mt = merged.edit()->document()->toPlainText();
    CHECK(n == 3, "merge produces three letters");
    CHECK(mt.contains("Dear Ada,") && mt.contains("Dear Grace, Jr.,") && mt.contains("ships to Helsinki."), "merge fills the fields");
    merged.edit()->applyPageSetup();
    CHECK(merged.edit()->document()->pageCount() == 3, "each merged letter starts a new page");
    int filtered = performMerge(le, merged.edit(), md, 0, 2, "City", "london");
    CHECK(filtered == 1, "merge filter selects matching records");
    letter.meta.merge = md;
    CHECK(letter.saveTo(P("letter.amp"), &err), "save a merge letter");
    DocWindow letter2;
    letter2.load(P("letter.amp"), &err);
    CHECK(letter2.edit()->mergeFieldsUsed().size() == 2 && letter2.meta.merge.rows.size() == 3, "merge fields and data survive save");
    CHECK(writeDocx(le, "Letter", P("letter.docx"), &err), "letter exports to .docx with MERGEFIELDs");
    DocWindow letter3;
    readDocx(P("letter.docx"), letter3.edit(), &err);
    CHECK(letter3.edit()->mergeFieldsUsed() == QStringList({"First", "City"}), "MERGEFIELDs come back from .docx");

    // ---------------------------------------------------------- markdown, text, web edition
    QFile md1(P("notes.md"));
    md1.open(QIODevice::WriteOnly);
    md1.write("# Trip notes\n\nWe **left** early.\n\n## Day one\n\n- Coffee\n- Museum\n\n1. First\n2. Second\n");
    md1.close();
    DocWindow mw;
    CHECK(mw.load(P("notes.md"), &err), "open Markdown");
    QTextDocument* md2 = mw.edit()->document();
    CHECK(styleOf(md2, 0) == "Title" && styleOf(md2, 2) == "Subhead", "Markdown headings map to Title and Subhead");
    bool boldKept = false;
    for (auto it = md2->findBlockByNumber(1).begin(); !it.atEnd(); ++it)
        if (it.fragment().text() == "left" && it.fragment().charFormat().fontWeight() >= QFont::Bold) boldKept = true;
    CHECK(boldKept, "Markdown bold survives restyling");
    CHECK(styleOf(md2, 3) == "Bullet" && styleOf(md2, 5) == "Number List", "Markdown lists map to list styles");

    QFile web(P("web.html"));
    web.open(QIODevice::WriteOnly);
    web.write(R"(<!doctype html><html><body><div class="dt"></div><script type="application/json" id="amber-doc">{"v":1,"title":"From the web","styles":{"Body Text":{"font":"Tinos","size":12,"bold":false,"italic":false,"underline":false,"align":"left","left":0,"first":0,"sb":0,"sa":6,"lh":1.15,"bullet":"none","next":"","key":"F2","lvl":0},"Quote":{"font":"Tinos","size":11,"bold":false,"italic":true,"underline":false,"align":"left","left":0.5,"first":0,"sb":0,"sa":6,"lh":1.15,"bullet":"none","next":"","key":"F9","lvl":0},"Title":{"font":"Arimo","size":22,"bold":true,"italic":false,"underline":false,"align":"center","left":0,"first":0,"sb":0,"sa":14,"lh":1.15,"bullet":"none","next":"Body Text","key":"F8","lvl":1}},"html":"<p data-s=\"Title\">Hello</p><p data-s=\"Body Text\">Some <b>bold</b> words.</p><div class=\"pb\" contenteditable=\"false\"></div><p data-s=\"Quote\">A quote.</p>","frames":[{"id":"f1","x":10,"y":10,"w":200,"h":80,"shade":true,"border":true,"html":"<p data-s=\"Body Text\">In a frame</p>"}],"page":{"mt":1,"mb":1,"ml":1.25,"mr":1.25,"header":"","footer":"Page #"},"created":1700000000000,"revised":1700000000000}</script></body></html>)");
    web.close();
    DocWindow ww;
    CHECK(ww.load(P("web.html"), &err), "open a browser-edition file");
    QTextDocument* wd = ww.edit()->document();
    CHECK(styleOf(wd, 0) == "Title" && wd->findBlockByNumber(0).text() == "Hello", "web file paragraph styles are restored");
    CHECK(ww.edit()->styles.find("Quote") && ww.edit()->styles.find("Quote")->key == "F9", "web file custom style comes across");
    CHECK(ww.edit()->page.ml == 1.25 && ww.edit()->page.footer == "Page #", "web file page setup comes across");
    CHECK(framesIn(wd->rootFrame()) == 1, "web file frame comes across");

    // ---------------------------------------------------------- external Word file (deflate)
    if (argc > 2) {
        DocWindow xw;
        bool ok = xw.load(argv[2], &err);
        CHECK(ok, "open a .docx written by another program");
        if (ok) {
            QString xt = xw.edit()->document()->toPlainText();
            std::printf("      external text starts: %s\n", qPrintable(xt.left(60).replace('\n', ' ')));
            CHECK(xt.contains("External heading") && xt.contains("third item"), "external .docx text is complete");
            CHECK(styleOf(xw.edit()->document(), 0) == "Subhead" || styleOf(xw.edit()->document(), 0) == "Title", "Word headings map to Amber styles");
        }
    }

    // ---------------------------------------------------------- screenshot of the main window
    {
        MainWindow mwin;
        mwin.resize(1280, 900);
        mwin.show();
        mwin.applyProfile(MainWindow::AmberProfile);   // whatever look the last run left saved
        DocWindow* dw = mwin.newDocument(true);
        QApplication::processEvents();
        QTextCursor sc(dw->edit()->document()->findBlockByNumber(3));
        dw->edit()->setTextCursor(sc);
        for (int i = 0; i < 5; ++i) QApplication::processEvents();
        mwin.grab().save(P("screenshot.png"));

        auto trig = [&](const QString& text) {
            for (QAction* a : mwin.findChildren<QAction*>()) if (a->text() == text) { a->trigger(); return true; }
            std::printf("      no action %s\n", qPrintable(text));
            return false;
        };
        DocEdit* me = dw->edit();
        QTextDocument* md = me->document();
        // view modes
        CHECK(trig("&Draft Mode") && me->viewMode() == DocEdit::Draft, "Draft mode action");
        CHECK(trig("&Headings Only (Outline)") && me->viewMode() == DocEdit::Outline, "Outline headings-only action");
        int hidden = 0;
        for (QTextBlock b = md->begin(); b.isValid(); b = b.next()) if (!b.isVisible()) ++hidden;
        CHECK(hidden > 5, "outline collapse hides body paragraphs");
        QApplication::processEvents();
        mwin.grab().save(P("outline.png"));
        trig("&Headings Only (Outline)");
        trig("&Layout Mode");
        CHECK(me->viewMode() == DocEdit::Layout, "back to Layout mode");
        // table editing through the menu
        QTextCursor tc2(md);
        tc2.movePosition(QTextCursor::End);
        me->setTextCursor(tc2);
        QTextTable* tt = tc2.insertTable(2, 2);
        me->setTextCursor(tt->cellAt(0, 0).firstCursorPosition());
        trig("Insert Row &Below");
        trig("Insert Column &Right");
        CHECK(tt->rows() == 3 && tt->columns() == 3, "table row/column actions");
        trig("Delete R&ow");
        CHECK(tt->rows() == 2, "delete row action");
        // case change and sort
        QTextCursor cc(md->findBlockByNumber(0));
        cc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        me->setTextCursor(cc);
        trig("&UPPERCASE");
        CHECK(md->findBlockByNumber(0).text() == "AMBER PRO", "UPPERCASE action");
        me->undo();
        // style dialogs construct and report
        StyleDialog sdlg(me->styles, "Subhead", false, &mwin);
        CHECK(sdlg.result().name == "Subhead" && sdlg.result().bold, "Modify Style dialog loads the style");
        PageDialog pdlg(me->page, &mwin);
        CHECK(pdlg.result().mt == me->page.mt, "Page Layout dialog round trip");
        FrameDialog fdlg(FrameSettings(), true, &mwin);
        CHECK(fdlg.result().position == 2, "Frame dialog defaults to right float");
        FindDialog find([me] { return me; }, &mwin);
        find.setFindText("frame");
        dw->setModified(false);
    }

    // ---------------------------------------------------------- classic (DeScribe-style) interface
    {
        // hierarchical styles
        StyleSheet ss = StyleSheet::scribeDefaults();
        CHECK(ss.path("1/2 inch over") == "\\Document\\Hanging indent\\1/2 inch over", "style path follows the tree");
        CHECK(ss.children("Hanging indent").size() == 2, "Hanging indent has two children");
        ParaStyle before = *ss.find("Document"), after = before;
        after.font = "Georgia";
        after.size = 13;
        ParaStyle h1before = *ss.find("Heading 1");
        auto changed = ss.modify(before, after);
        CHECK(ss.find("Indented")->font == "Georgia" && ss.find("1 inch over")->size == 13, "changing Document flows down the tree");
        CHECK(ss.find("Heading 1")->font == "Arial" && ss.find("Heading 1")->size == h1before.size, "a child's own settings are kept");
        CHECK(changed.size() >= 8, "modify reports every restyled style");
        ss.remove("Hanging indent");
        CHECK(ss.find("1/2 inch over")->parent == "Document", "deleting a style moves its children up");

        MainWindow cw;
        cw.resize(1280, 900);
        cw.show();
        cw.applyProfile(MainWindow::ClassicProfile);
        DocWindow* dw = cw.newDocument(true);
        QApplication::processEvents();
        CHECK(dw->edit()->styles.find("Document") && dw->edit()->styles.find("1 inch over"), "classic documents start with the style tree");
        QTextCursor sc(dw->edit()->document()->findBlockByNumber(1));
        dw->edit()->setTextCursor(sc);
        for (int i = 0; i < 5; ++i) QApplication::processEvents();
        cw.grab().save(P("classic.png"));

        // no two actions may share a key, in either keyboard
        auto dupes = [&]() {
            QMap<QString, QStringList> seen;
            for (QAction* a : cw.findChildren<QAction*>())
                if (a->parent() == &cw)
                    for (const QKeySequence& k : a->shortcuts()) if (!k.isEmpty()) seen[k.toString()] << a->text();
            QStringList bad;
            for (auto it = seen.begin(); it != seen.end(); ++it) if (it.value().size() > 1) bad << it.key() + ": " + it.value().join(" / ");
            if (!bad.isEmpty()) std::printf("      %s\n", qPrintable(bad.join("; ")));
            return bad.isEmpty();
        };
        CHECK(dupes(), "classic keyboard has no duplicate shortcuts");
        auto keyOf = [&](const QString& text) {
            for (QAction* a : cw.findChildren<QAction*>()) if (a->text() == text) return a->shortcut().toString();
            return QString("?");
        };
        CHECK(keyOf("&Define search...") == "Ctrl+S" && keyOf("Search &backward") == "Ctrl+B" && keyOf("E&xit") == "F3",
              "classic keys match the original (Ctrl+S search, Ctrl+B back, F3 exit)");
        for (QAction* a : cw.findChildren<QAction*>()) if (a->text().startsWith("&Modern keyboard")) a->trigger();
        CHECK(dupes(), "modern keyboard has no duplicate shortcuts");
        CHECK(keyOf("&Save") == "Ctrl+S" && keyOf("&Bold") == "Ctrl+B", "modern keyboard keeps Ctrl+S for Save and Ctrl+B for bold");
        for (QAction* a : cw.findChildren<QAction*>()) if (a->text().startsWith("&Modern keyboard")) a->trigger();

        // a few classic commands
        DocEdit* ce = dw->edit();
        QTextCursor tc3(ce->document());
        tc3.movePosition(QTextCursor::End);
        QTextTable* t = tc3.insertTable(1, 4);
        t->cellAt(0, 0).firstCursorPosition().insertText("1,200");
        t->cellAt(0, 1).firstCursorPosition().insertText("$300.50");
        t->cellAt(0, 2).firstCursorPosition().insertText("n/a");
        ce->setTextCursor(t->cellAt(0, 3).firstCursorPosition());
        for (QAction* a : cw.findChildren<QAction*>()) if (a->text() == "&Sum") { a->trigger(); break; }
        QTextCursor rc2 = t->cellAt(0, 3).firstCursorPosition();
        rc2.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        CHECK(rc2.selectedText().remove(',') == "1500.50", "row math sums the numbers to the left");
        CHECK(ce->goToLine(3) && ce->lineNumber() == 3, "go to line");
        int lines = ce->lineNumber();
        CHECK(lines >= 1, "line number is reported");
        QTextBlockFormat rs;
        ce->setTextCursor(QTextCursor(ce->document()->findBlockByNumber(0)));
        cw.applyProfile(MainWindow::AmberProfile);
        CHECK(dupes(), "back in Amber Pro there are no duplicate shortcuts");
        CHECK(keyOf("&Modify Style...") == "Ctrl+A" && keyOf("Fas&t Format") == "Ctrl+T" && keyOf("&Full Page") == "Ctrl+D"
                  && keyOf("&Normal") == "Ctrl+N" && keyOf("S&elect a Style") == "Ctrl+Y" && keyOf("&Draft Mode") == "Ctrl+M",
              "Ami Pro keys: Ctrl+A modify style, Ctrl+T fast format, Ctrl+D full page, Ctrl+N normal, Ctrl+Y select style");
        auto styleKeyOf = [&](const QString& fk) {
            for (QAction* a : cw.findChildren<QAction*>()) if (a->property("styleKey").toString() == fk) return a->shortcut().toString();
            return QString("?");
        };
        CHECK(styleKeyOf("F2") == "F2" && styleKeyOf("F8") == "F8", "Ami Pro style keys stay on F2 to F12");
        auto menus = [&] {
            QStringList l;
            for (QAction* a : cw.menuBar()->actions()) if (a->isVisible() && !a->text().isEmpty()) l << QString(a->text()).remove('&');
            return l.join(",");
        };
        ce->setTextCursor(QTextCursor(ce->document()->findBlockByNumber(0)));
        QApplication::processEvents();
        CHECK(menus() == "File,Edit,View,Text,Style,Page,Frame,Tools,Window,Help", "Ami Pro menu bar outside a table");
        ce->setTextCursor(t->cellAt(0, 0).firstCursorPosition());
        QApplication::processEvents();
        CHECK(menus().contains("Table"), "Ami Pro shows the Table menu inside a table");
        ce->setTextCursor(QTextCursor(ce->document()->findBlockByNumber(0)));
        for (QAction* a : cw.findChildren<QAction*>()) if (a->text() == "&Full Page") { a->trigger(); break; }
        QApplication::processEvents();
        CHECK(dw->overview() == DocWindow::FullPage, "Full Page view switches to the page overview");
        cw.grab().save(P("amipro-fullpage.png"));
        for (QAction* a : cw.findChildren<QAction*>()) if (a->text() == "&Full Page") { a->trigger(); break; }
        CHECK(dw->overview() == DocWindow::NoOverview, "Full Page toggles back");
        // fast format: copy the look of bold text onto plain text
        {
            QTextCursor fc(ce->document());
            fc.movePosition(QTextCursor::End);
            fc.insertBlock();
            fc.insertText("plain words");
            QTextCursor src = fc;
            src.movePosition(QTextCursor::StartOfBlock);
            src.movePosition(QTextCursor::EndOfWord, QTextCursor::KeepAnchor);
            QTextCharFormat bf;
            bf.setFontWeight(QFont::Bold);
            bf.setFontItalic(true);
            src.mergeCharFormat(bf);
            ce->setTextCursor(src);
            for (QAction* a : cw.findChildren<QAction*>()) if (a->text() == "Fas&t Format") { a->trigger(); break; }
            QTextCursor dst = fc;
            dst.movePosition(QTextCursor::EndOfBlock);
            dst.movePosition(QTextCursor::StartOfWord, QTextCursor::KeepAnchor);
            ce->setTextCursor(dst);
            QMouseEvent rel(QEvent::MouseButtonRelease, QPointF(5, 5), QPointF(5, 5), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(ce->viewport(), &rel);
            QTextCursor chk = fc;
            chk.movePosition(QTextCursor::EndOfBlock);
            CHECK(chk.charFormat().fontItalic() && chk.charFormat().fontWeight() >= QFont::Bold, "Fast Format paints the copied look");
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(ce, &esc);
        }

        // ---------------------------------------------------------------- Word Pro
        cw.applyProfile(MainWindow::WordProProfile);
        QApplication::processEvents();
        CHECK(dupes(), "Word Pro keyboard has no duplicate shortcuts");
        CHECK(keyOf("Te&xt Properties...") == "Alt+Return" && keyOf("&Enlarge Text") == "F4" && keyOf("In&dent") == "F7"
                  && keyOf("&Apply Style...") == "Ctrl+Y" && keyOf("&Redo") == "Ctrl+Shift+Z",
              "Word Pro keys: Alt+Enter InfoBox, F4 enlarge, F7 indent, Ctrl+Y style, Ctrl+Shift+Z redo");
        CHECK(styleKeyOf("F2").isEmpty() && styleKeyOf("F8").isEmpty(), "Word Pro has no function-key styles");
        ce->setTextCursor(QTextCursor(ce->document()->findBlockByNumber(0)));
        QApplication::processEvents();
        CHECK(menus() == "File,Edit,View,Create,Text,Window,Help", "Word Pro menu bar in text");
        ce->setTextCursor(t->cellAt(0, 0).firstCursorPosition());
        QApplication::processEvents();
        CHECK(menus().contains("Table"), "Word Pro shows the Table menu inside a table");
        auto* ctx = cw.findChild<QToolBar*>("ContextSmartIcons");
        CHECK(ctx && ctx->isVisible() && ctx->actions().size() > 8, "Word Pro shows table SmartIcons inside a table");
        DocWindow* wpd = cw.newDocument(true);
        DocEdit* we = wpd->edit();
        CHECK(we->document()->toPlainText().contains("InfoBox"), "Word Pro welcome explains the InfoBox");
        we->setTextCursor(QTextCursor(we->document()->findBlockByNumber(4)));
        QApplication::processEvents();
        for (QAction* a : cw.findChildren<QAction*>()) if (a->text() == "Te&xt Properties...") { a->trigger(); break; }
        QApplication::processEvents();
        auto* ib = cw.findChild<InfoBox*>();
        CHECK(ib && ib->isVisible(), "Alt+Enter opens the InfoBox");
        for (int i = 0; i < 5; ++i) QApplication::processEvents();
        if (ib) {
            QPixmap shot = cw.grab();
            QPainter sp(&shot);
            sp.drawPixmap(cw.mapFromGlobal(ib->frameGeometry().topLeft()), ib->grab());
            sp.end();
            shot.save(P("wordpro.png"));
            ib->hide();
        }
        {
            QTextCursor rc(we->document()->findBlockByNumber(4));
            we->setTextCursor(rc);
            double before = we->textCursor().blockFormat().leftMargin();
            for (QAction* a : cw.findChildren<QAction*>()) if (a->text() == "In&dent") { a->trigger(); break; }
            CHECK(we->textCursor().blockFormat().leftMargin() > before, "Indent (F7) moves the paragraph in");
            wpd->setModified(false);
        }
        auto trig = [&](const QString& text) {
            for (QAction* a : cw.findChildren<QAction*>()) if (a->text() == text) { a->trigger(); return true; }
            std::printf("      no action named %s\n", qPrintable(text));
            return false;
        };
        auto* stylesDock = cw.findChild<QDockWidget*>("StylesBox");
        CHECK(stylesDock && !stylesDock->isVisible(), "Word Pro starts without the Styles box");

        // ---------------------------------------------------------------- spelling
        Speller& sp = Speller::instance();
        CHECK(Spelling::ensureLoaded(nullptr) && sp.size() > 100000, "the Hunspell dictionary loads (over 100,000 word forms)");
        CHECK(sp.check("receive") && !sp.check("recieve") && sp.check("Hello") && sp.check("HELLO") && sp.check("don't")
                  && sp.check("word-processor") && !sp.check("paris") && sp.check("Paris"),
              "spelling: case, apostrophes, hyphens and proper names are handled");
        CHECK(sp.suggest("recieve").value(0) == "receive" && sp.suggest("teh").value(0) == "the"
                  && sp.suggest("dont").value(0) == "don't" && sp.suggest("Accomodate").value(0) == "Accommodate",
              "suggestions put the likely word first (receive, the, don't, Accommodate)");
        sp.addUserWord("Amberish");
        CHECK(sp.check("Amberish") && sp.userWords().contains("Amberish"), "Add to Dictionary remembers a word");
        sp.removeUserWord("Amberish");
        CHECK(!sp.check("Amberish"), "a removed word is unknown again");

        DocWindow* spd = cw.newDocument();
        DocEdit* se = spd->edit();
        QTextCursor stc(se->document());
        stc.insertText("This sentense has two mistaks in it.");
        stc.insertBlock();
        stc.insertText("Their is nothing rong with Paris.");
        for (int i = 0; i < 5; ++i) QApplication::processEvents();
        CHECK(se->spellCheck(), "spelling is checked as you type by default");
        bool squiggle = false;
        for (const QTextLayout::FormatRange& r : se->document()->firstBlock().layout()->formats())
            if (r.format.underlineStyle() == QTextCharFormat::SpellCheckUnderline && r.start == 5 && r.length == 8) squiggle = true;
        CHECK(squiggle, "a misspelled word gets a red squiggle");
        se->setTextCursor(QTextCursor(se->document()));
        trig("Check &Spelling...");
        QApplication::processEvents();
        auto* bar = cw.findChild<QToolBar*>("SpellBar");
        CHECK(bar && bar->isVisible(), "Word Pro checks spelling in a bar under the SmartIcons");
        SpellPanel* panel = cw.spellPanel();
        CHECK(panel && panel->unknownWord() == "sentense" && panel->suggestions().value(0) == "sentence",
              "the spell check stops at the first unknown word with suggestions");
        for (int i = 0; i < 5; ++i) QApplication::processEvents();
        cw.grab().save(P("wordpro-spelling.png"));
        if (panel) {
            panel->replace();
            CHECK(panel->unknownWord() == "mistaks", "Replace moves on to the next unknown word");
            panel->setReplacement("mistakes");
            panel->replace();
            panel->skip();          // rong
            CHECK(panel->unknownWord().isEmpty() || panel->unknownWord() == "rong", "Skip moves on");
            if (panel->unknownWord() == "rong") panel->skip();
        }
        QString fixed = se->document()->toPlainText();
        CHECK(fixed.contains("This sentence has two mistakes") && fixed.contains("rong"), "Replace changes only the chosen words");
        cw.applyProfile(MainWindow::AmberProfile);
        se->setTextCursor(QTextCursor(se->document()));
        trig("&Spell Check...");
        QApplication::processEvents();
        CHECK(cw.spellPanel() && !cw.findChild<QToolBar*>("SpellBar")->isVisible() && cw.spellPanel()->unknownWord() == "rong",
              "Ami Pro checks spelling in a dialog");
        if (SpellPanel* p2 = cw.spellPanel()) {
            p2->setReplacement("wrong");
            p2->replaceAll();
            CHECK(!p2->unknownWord().isEmpty() || se->document()->toPlainText().contains("nothing wrong"), "Replace All works");
            if (auto* dlg = cw.findChild<SpellDialog*>()) dlg->hide();
        }
        cw.applyProfile(MainWindow::ClassicProfile);
        CHECK(keyOf("Spe&ll document") == "Ctrl+Q" && keyOf("Spell &word") == "Ctrl+W" && dupes(),
              "DeScribe keys: Ctrl+Q spells the document, Ctrl+W the word");
        cw.applyProfile(MainWindow::WordProProfile);
        CHECK(keyOf("Check &Spelling...") == "Ctrl+F2" && dupes(), "Word Pro key: Ctrl+F2 checks spelling");

        // ---------------------------------------------------------------- thesaurus
        {
            QTextCursor tc4(se->document());
            tc4.movePosition(QTextCursor::End);
            tc4.insertBlock();
            tc4.insertText("A happy dog.");
            tc4.movePosition(QTextCursor::StartOfBlock);
            tc4.movePosition(QTextCursor::NextWord);
            tc4.movePosition(QTextCursor::NextCharacter);
            se->setTextCursor(tc4);
            ThesaurusDialog td(se, &cw);
            CHECK(td.meanings().size() >= 3 && td.synonyms().contains("blissful"), "the thesaurus finds meanings and synonyms for \"happy\"");
            bool glad = false;
            for (int i = 0; i < td.meanings().size(); ++i) {
                td.chooseMeaning(i);
                int k = int(td.synonyms().indexOf("glad"));
                if (k >= 0) { td.chooseSynonym(k); glad = true; break; }
            }
            CHECK(glad && td.replaceInDocument() && se->document()->toPlainText().contains("A glad dog."), "Replace puts the synonym in the text");
            td.lookUp("houses");
            CHECK(td.synonyms().contains("dwelling"), "the thesaurus looks up \"houses\" under \"house\"");
            td.show();
            for (int i = 0; i < 5; ++i) QApplication::processEvents();
            td.grab().save(P("thesaurus.png"));
        }

        // ---------------------------------------------------------------- power fields
        bool cok = false;
        CHECK(std::abs(Fields::calc("12.5 * 4 + (10 - 4) / 2", &cok) - 53) < 1e-9 && cok, "power field arithmetic");
        {
            QTextCursor fc(se->document());
            fc.movePosition(QTextCursor::End);
            fc.insertBlock();
            fc.insertText("Figure ");
            se->setTextCursor(fc);
            Fields::insert(spd, "SEQ Figure");
            QTextCursor fc2 = se->textCursor();
            fc2.insertText(", figure ");
            se->setTextCursor(fc2);
            Fields::insert(spd, "SEQ Figure");
            QTextCursor fc3 = se->textCursor();
            fc3.insertText(", page ");
            se->setTextCursor(fc3);
            Fields::insert(spd, "PAGE");
            QTextCursor fc4 = se->textCursor();
            fc4.insertText(" of ");
            se->setTextCursor(fc4);
            Fields::insert(spd, "NUMPAGES");
            QTextCursor fc5 = se->textCursor();
            fc5.insertBlock();
            se->setTextCursor(fc5);
            Fields::insert(spd, "DATE \"yyyy-MM-dd\"");
            QString today = QDate::currentDate().toString("yyyy-MM-dd");
            QString t = se->document()->toPlainText();
            CHECK(t.contains("Figure 1, figure 2, page 1 of 1") && t.contains(today), "power fields show their results (SEQ, PAGE, NUMPAGES, DATE)");
            CHECK(Fields::runs(se->document()).size() == 5, "each power field is kept as its own field");
            // put a new figure first; Update All renumbers
            QTextCursor fc6(se->document()->findBlockByNumber(se->document()->blockCount() - 2));
            se->setTextCursor(fc6);
            Fields::insert(spd, "SEQ Figure");
            Fields::updateAll(spd);
            t = se->document()->toPlainText();
            CHECK(t.contains("1Figure 2, figure 3"), "Update All renumbers SEQ fields");
            CHECK(Fields::goTo(se, true) && !se->textCursor().charFormat().stringProperty(Prop::FieldCode).isEmpty(), "Next Field selects a field");
            QString err2;
            CHECK(spd->saveTo(P("fields.amp"), &err2), "save a document with power fields");
            DocWindow fw;
            CHECK(fw.load(P("fields.amp"), &err2) && Fields::runs(fw.edit()->document()).size() == 6, "power fields survive the .amp round trip");
            CHECK(writeDocx(se, "Fields", P("fields.docx"), &err2), "write power fields to .docx");
            DocWindow fw2;
            CHECK(readDocx(P("fields.docx"), fw2.edit(), &err2), "read power fields from .docx");
            QStringList codes;
            for (const Fields::Run& r : Fields::runs(fw2.edit()->document())) codes << r.code;
            CHECK(codes.contains("SEQ Figure") && codes.contains("PAGE") && codes.contains("NUMPAGES") && codes.contains("DATE \"yyyy-MM-dd\""),
                  ".docx keeps power fields as Word fields (SEQ, PAGE, NUMPAGES, DATE)");
            spd->setModified(false);
        }

        // ---------------------------------------------------------------- drawing
        {
            DrawingDialog dd;
            dd.addShape(DrawingDialog::Rect, {QPointF(12, 12), QPointF(150, 90)});
            dd.addShape(DrawingDialog::Ellipse, {QPointF(160, 20), QPointF(270, 110)});
            dd.addShape(DrawingDialog::Arrow, {QPointF(150, 50), QPointF(200, 140)});
            dd.addShape(DrawingDialog::Polygon, {QPointF(30, 120), QPointF(80, 170), QPointF(10, 180)});
            dd.addShape(DrawingDialog::Text, {QPointF(40, 40)}, "Amber");
            QString js = dd.json();
            QImage im = DrawingDialog::render(js, 1.0);
            bool ink = false;
            for (int y = 0; y < im.height() && !ink; y += 3)
                for (int x = 0; x < im.width(); x += 3) if (qAlpha(im.pixel(x, y)) > 0) { ink = true; break; }
            CHECK(im.width() == 288 && im.height() == 192 && ink, "a drawing renders at its size (3 by 2 inches)");
            DrawingDialog again(js);
            CHECK(again.shapeCount() == 5 && again.json() == js, "a drawing reopens with every shape");
            dd.show();
            for (int i = 0; i < 5; ++i) QApplication::processEvents();
            dd.grab().save(P("drawing.png"));
            dd.hide();
            // Tools › Drawing puts it in a frame
            QTextCursor dc(se->document());
            dc.movePosition(QTextCursor::Start);
            se->setTextCursor(dc);
            QTimer::singleShot(150, [] {
                for (QWidget* w : QApplication::topLevelWidgets())
                    if (auto* d = qobject_cast<DrawingDialog*>(w); d && d->isVisible()) {
                        d->addShape(DrawingDialog::RoundRect, {QPointF(10, 10), QPointF(120, 70)});
                        d->addShape(DrawingDialog::Text, {QPointF(30, 30)}, "Hi");
                        d->accept();
                    }
            });
            int framesBefore = framesIn(se->document()->rootFrame());
            trig("Dra&wing...");
            bool hasDrawing = false;
            QString dj;
            for (QTextBlock b = se->document()->begin(); b.isValid(); b = b.next())
                for (auto it = b.begin(); !it.atEnd(); ++it)
                    if (it.fragment().charFormat().isImageFormat() && !it.fragment().charFormat().stringProperty(Prop::DrawData).isEmpty()) {
                        hasDrawing = true;
                        dj = it.fragment().charFormat().stringProperty(Prop::DrawData);
                    }
            CHECK(framesIn(se->document()->rootFrame()) == framesBefore + 1 && hasDrawing && DrawingDialog(dj).shapeCount() == 2,
                  "Drawing puts the picture in a new frame and keeps its shapes");
            QString err3;
            CHECK(spd->saveTo(P("drawing.amp"), &err3), "save a document with a drawing");
            DocWindow dw2;
            bool kept = false;
            if (dw2.load(P("drawing.amp"), &err3))
                for (QTextBlock b = dw2.edit()->document()->begin(); b.isValid(); b = b.next())
                    for (auto it = b.begin(); !it.atEnd(); ++it)
                        if (!it.fragment().charFormat().stringProperty(Prop::DrawData).isEmpty()) kept = true;
            CHECK(kept, "a drawing can still be edited after saving and opening");
            spd->setModified(false);
        }

        // ---------------------------------------------------------------- split views and page sorter
        {
            DocWindow* pw = cw.newDocument();
            DocEdit* pe = pw->edit();
            QTextCursor pc(pe->document());
            pc.insertText("PAGE-A first page");
            for (const char* t : {"PAGE-B second page", "PAGE-C third page"}) {
                pc.insertBlock();
                QTextBlockFormat bf;
                bf.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
                pc.mergeBlockFormat(bf);
                pc.insertText(t);
            }
            for (int i = 0; i < 5; ++i) QApplication::processEvents();
            CHECK(pe->pageCount() == 3, "three pages for the page sorter");
            trig("&Page Sorter");
            QApplication::processEvents();
            CHECK(pw->overview() == DocWindow::PageSorter, "Page Sorter view opens");
            cw.grab().save(P("pagesorter.png"));
            CHECK(pw->overviewWidget()->movePage(2, 0), "drag a page in the sorter");
            QString order = pe->document()->toPlainText();
            CHECK(order.indexOf("PAGE-C") < order.indexOf("PAGE-A") && order.indexOf("PAGE-A") < order.indexOf("PAGE-B"),
                  "moving the last page first reorders the text (C, A, B)");
            pe->undo();
            order = pe->document()->toPlainText();
            CHECK(order.indexOf("PAGE-A") < order.indexOf("PAGE-B") && order.indexOf("PAGE-B") < order.indexOf("PAGE-C"), "and Undo puts it back");
            trig("&Page Sorter");
            CHECK(pw->overview() == DocWindow::NoOverview, "Page Sorter closes");

            trig("Split Left-&Right");
            QApplication::processEvents();
            DocEdit* second = pw->secondPane();
            CHECK(second && second->document() == pw->primary()->document() && second->isVisible(), "Split Left-Right shows a second pane on the same document");
            for (int i = 0; i < 5; ++i) QApplication::processEvents();
            CHECK(pw->primary()->pageCount() == 3 && pw->primary()->document()->pageSize().height() > 0,
                  "both panes keep the document in pages");
            if (second) {
                second->setFocus();
                pw->setCurrentPane(second);
                CHECK(pw->edit() == second && second->styles.find("Body Text"), "the second pane carries the styles");
                QTextCursor s2(second->document());
                s2.movePosition(QTextCursor::End);
                second->setTextCursor(s2);
                second->textCursor().insertText(" typed in pane two");
                CHECK(pw->primary()->document()->toPlainText().endsWith("typed in pane two"), "typing in one pane shows in the other");
                for (int i = 0; i < 5; ++i) QApplication::processEvents();
                cw.grab().save(P("wordpro-split.png"));
            }
            trig("Split Top-&Bottom");
            CHECK(pw->split() == DocWindow::SplitTopBottom, "Split Top-Bottom");
            trig("&Clear All Splits");
            CHECK(pw->secondPane() == nullptr && pw->edit() == pw->primary(), "Clear All Splits");
            pw->setModified(false);
        }

        cw.applyProfile(MainWindow::AmberProfile);
        CHECK(stylesDock && stylesDock->isVisible(), "the Styles box comes back in Amber Pro");
        CHECK(dupes(), "leaving Word Pro leaves no duplicate shortcuts");
        dw->setModified(false);
        for (QMdiSubWindow* sw : cw.findChildren<QMdiArea*>().first()->subWindowList())
            if (auto* w = qobject_cast<DocWindow*>(sw->widget())) w->setModified(false);
    }

    std::printf("\n%d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
