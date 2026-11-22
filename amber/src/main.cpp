#include "MainWindow.h"
#include "Icons.h"
#include <QApplication>
#include <QFileInfo>
#include <QPalette>
#include <QStyleFactory>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("AmberPro");
    QApplication::setApplicationName("Amber Pro");
    QApplication::setApplicationVersion("2.3");
    QApplication::setWindowIcon(appIcon());

    QStringList args = app.arguments().mid(1);
    if (!args.removeAll("--native-style")) {
        // A light, gray Presentation Manager-like look
        QApplication::setStyle(QStyleFactory::create("Fusion"));
        QPalette p;
        p.setColor(QPalette::Window, QColor(201, 199, 194));
        p.setColor(QPalette::WindowText, QColor(27, 27, 27));
        p.setColor(QPalette::Base, Qt::white);
        p.setColor(QPalette::AlternateBase, QColor(239, 237, 232));
        p.setColor(QPalette::Text, QColor(27, 27, 27));
        p.setColor(QPalette::Button, QColor(201, 199, 194));
        p.setColor(QPalette::ButtonText, QColor(27, 27, 27));
        p.setColor(QPalette::Highlight, QColor(31, 58, 122));
        p.setColor(QPalette::HighlightedText, Qt::white);
        p.setColor(QPalette::ToolTipBase, QColor(255, 250, 220));
        p.setColor(QPalette::ToolTipText, Qt::black);
        p.setColor(QPalette::Link, QColor(31, 58, 122));
        p.setColor(QPalette::Disabled, QPalette::Text, QColor(125, 123, 118));
        p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(125, 123, 118));
        p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(125, 123, 118));
        QApplication::setPalette(p);
    }

    // --interface amipro | wordpro | describe (RetroWrite's look picker starts Amber Pro this way)
    int profile = -1;
    int ii = args.indexOf("--interface");
    if (ii >= 0 && ii + 1 < args.size()) {
        QString v = args.at(ii + 1).toLower();
        profile = (v == "describe" || v == "classic") ? 1 : (v == "wordpro") ? 2 : 0;
        args.removeAt(ii + 1);
        args.removeAt(ii);
    }

    MainWindow w;
    if (profile >= 0) w.applyProfile(MainWindow::Profile(profile));
    w.show();
    bool opened = false;
    for (const QString& a : args) {
        if (a.startsWith("--")) continue;
        if (QFileInfo::exists(a)) { w.openPath(a); opened = true; }
    }
    if (!opened) w.newDocument(true);
    return app.exec();
}
