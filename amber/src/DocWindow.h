#pragma once
#include <QWidget>
#include <functional>
#include "FileFormats.h"

class DocEdit;
class Ruler;
class PageOverview;
class QStackedWidget;
class QSplitter;

// One open document: ruler + editor + file identity.
class DocWindow : public QWidget {
    Q_OBJECT
public:
    explicit DocWindow(QWidget* parent = nullptr);

    DocEdit* edit() const { return m_current; }     // the pane you are working in
    DocEdit* primary() const { return m_edit; }
    DocEdit* secondPane() const { return m_second; }
    Ruler* ruler() const { return m_ruler; }
    DocMeta meta;
    QString importPath;  // the file a non-native document was imported from
    QString filePath;

    bool load(const QString& path, QString* error);
    bool saveTo(const QString& path, QString* error);   // updates filePath when native
    bool isModified() const;
    void setModified(bool m);
    QString displayName() const;
    void setRulerVisible(bool v);
    void loadWelcome(int look = 0);   // 0 Ami Pro, 1 DeScribe, 2 Word Pro
    enum Overview { NoOverview, FullPage, FacingPages, PageSorter };
    void setOverview(Overview o);
    Overview overview() const { return m_overviewMode; }
    PageOverview* overviewWidget() const { return m_overview; }
    // Word Pro's split views: a second pane on the same document
    enum Split { NoSplit, SplitLeftRight, SplitTopBottom };
    void setSplit(Split s);
    Split split() const { return m_split; }
    void setCurrentPane(DocEdit* e);
    std::function<bool(DocWindow*)> canClose;

signals:
    void titleChanged();
    void paneCreated(DocEdit* pane);
    void currentPaneChanged();

protected:
    void closeEvent(QCloseEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void loadClassicWelcome();
    DocEdit* m_edit;
    DocEdit* m_current;
    DocEdit* m_second = nullptr;
    QSplitter* m_splitter;
    Split m_split = NoSplit;
    Ruler* m_ruler;
    PageOverview* m_overview;
    QStackedWidget* m_stack;
    Overview m_overviewMode = NoOverview;
    bool m_rulerWanted = true;
};
