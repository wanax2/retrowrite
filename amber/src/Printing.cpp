#include "Printing.h"
#include "DocEdit.h"
#include <algorithm>
#include <QAbstractTextDocumentLayout>
#include <QMessageBox>
#include <QPainter>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFrame>
#include <QUrl>
#include <memory>

namespace Printing {

static QPageSize pageSizeFor(const PageSetup& p) {
    if (p.paper == "A4") return QPageSize(QPageSize::A4);
    if (p.paper == "A5") return QPageSize(QPageSize::A5);
    if (p.paper == "Legal") return QPageSize(QPageSize::Legal);
    return QPageSize(QPageSize::Letter);
}

void setupPrinter(DocEdit* ed, QPrinter* printer) {
    printer->setPageSize(pageSizeFor(ed->page));
    printer->setPageOrientation(ed->page.landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
    printer->setFullPage(true);
    printer->setDocName("Amber Pro document");
}

bool paint(DocEdit* ed, QPrinter* printer, QString* error) {
    const PageSetup& pg = ed->page;
    const double pw = pg.widthPx(), ph = pg.heightPx();
    std::unique_ptr<QTextDocument> d(ed->document()->clone());
    // copy picture resources the clone does not carry
    for (const DocEdit::Piece& p : ed->pieces(0, ed->document()->characterCount())) {
        if (!p.f.isImageFormat()) continue;
        QString n = p.f.toImageFormat().name();
        QVariant v = ed->document()->resource(QTextDocument::ImageResource, QUrl(n));
        if (v.isValid()) d->addResource(QTextDocument::ImageResource, QUrl(n), v);
    }
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) b.setVisible(true);
    QTextFrameFormat ff = d->rootFrame()->frameFormat();
    ff.setTopMargin(inToPx(pg.mt));
    ff.setBottomMargin(inToPx(pg.mb));
    ff.setLeftMargin(inToPx(pg.ml));
    ff.setRightMargin(inToPx(pg.mr));
    d->rootFrame()->setFrameFormat(ff);
    d->setPageSize(QSizeF(pw, ph));

    QPainter p;
    if (!p.begin(printer)) {
        if (error) *error = "The printer could not be started.";
        return false;
    }
    const int pages = d->pageCount();
    int from = printer->fromPage() > 0 ? printer->fromPage() : 1;
    int to = printer->toPage() > 0 ? std::min(printer->toPage(), pages) : pages;
    QRectF paper = printer->paperRect(QPrinter::DevicePixel);
    const double scale = paper.width() / pw;
    QFont hf("Times New Roman");
    hf.setPointSizeF(10);

    for (int i = from - 1; i < to; ++i) {
        if (i > from - 1) printer->newPage();
        p.save();
        p.scale(scale, scale);
        p.translate(0, -i * ph);
        QAbstractTextDocumentLayout::PaintContext ctx;
        ctx.clip = QRectF(0, i * ph, pw, ph);
        ctx.palette.setColor(QPalette::Text, Qt::black);
        p.setClipRect(ctx.clip);
        d->documentLayout()->draw(&p, ctx);
        p.restore();

        bool show = i > 0 || pg.firstPageHeader;
        if (show && (!pg.header.isEmpty() || !pg.footer.isEmpty())) {
            p.save();
            p.scale(scale, scale);
            p.setFont(hf);
            p.setPen(QColor(40, 40, 40));
            auto fill = [&](QString s) { return s.replace('#', QString::number(i + 1)); };
            double tw = pw - inToPx(pg.ml + pg.mr);
            if (!pg.header.isEmpty())
                p.drawText(QRectF(inToPx(pg.ml), inToPx(pg.mt) / 2 - 10, tw, 20), Qt::AlignLeft | Qt::AlignVCenter, fill(pg.header));
            if (!pg.footer.isEmpty())
                p.drawText(QRectF(inToPx(pg.ml), ph - inToPx(pg.mb) / 2 - 10, tw, 20), Qt::AlignHCenter | Qt::AlignVCenter, fill(pg.footer));
            p.restore();
        }
    }
    p.end();
    return true;
}

bool exportPdf(DocEdit* ed, const QString& path, QString* error) {
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    setupPrinter(ed, &printer);
    return paint(ed, &printer, error);
}

void print(DocEdit* ed, QWidget* parent, int onlyPage) {
    QPrinter printer(QPrinter::HighResolution);
    setupPrinter(ed, &printer);
    QPrintDialog dlg(&printer, parent);
    dlg.setOption(QAbstractPrintDialog::PrintPageRange);
    dlg.setOption(QAbstractPrintDialog::PrintCollateCopies);
    dlg.setOption(QAbstractPrintDialog::PrintCurrentPage);
    dlg.setMinMax(1, ed->pageCount());
    if (onlyPage > 0) {
        printer.setPrintRange(QPrinter::PageRange);
        printer.setFromTo(onlyPage, onlyPage);
    }
    if (dlg.exec() != QDialog::Accepted) return;
    if (printer.printRange() == QPrinter::CurrentPage) printer.setFromTo(ed->currentPage(), ed->currentPage());
    QString err;
    if (!paint(ed, &printer, &err)) QMessageBox::warning(parent, "Print", err);
}

void preview(DocEdit* ed, QWidget* parent) {
    QPrinter printer(QPrinter::HighResolution);
    setupPrinter(ed, &printer);
    QPrintPreviewDialog dlg(&printer, parent);
    dlg.setWindowTitle("Print Preview");
    dlg.resize(900, 1000);
    QObject::connect(&dlg, &QPrintPreviewDialog::paintRequested, [ed](QPrinter* pr) { paint(ed, pr); });
    dlg.exec();
}

} // namespace Printing
