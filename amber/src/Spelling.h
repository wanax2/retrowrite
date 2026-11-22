#pragma once
#include <QDialog>
#include <QHash>
#include <QSet>
#include <QSyntaxHighlighter>
#include <QTextCursor>
#include <functional>

class DocEdit;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

// Draws the red squiggles under misspelled words and the shading behind power fields.
// It only changes how text is drawn, never the document itself, so nothing is saved or printed.
class DocHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit DocHighlighter(QTextDocument* doc);
    void setSpelling(bool on);
    bool spelling() const { return m_spell; }
    void setShowFields(bool on);
    bool showFields() const { return m_fields; }

protected:
    void highlightBlock(const QString& text) override;

private:
    bool m_spell = false;
    bool m_fields = true;
};

namespace Spelling {
// true for text that is not checked: deleted revisions, merge fields and power fields
bool skipFormat(const class QTextCharFormat& f);
// the word under a document position, or a null cursor
QTextCursor wordAt(QTextDocument* doc, int pos);
// make sure the dictionary is loaded; says why not if it can't be
bool ensureLoaded(QWidget* parent);
}

// The spell check box. Ami Pro and DeScribe show it as a dialog; Word Pro shows it as a bar
// across the top of the window (bar = true).
class SpellPanel : public QWidget {
    Q_OBJECT
public:
    enum Range { WholeDocument, FromCursor, Selection };
    SpellPanel(std::function<DocEdit*()> current, bool bar, QWidget* parent = nullptr);
    void start(Range r);
    bool findNext();                 // selects the next unknown word; false at the end
    QString unknownWord() const { return m_wordText; }
    QStringList suggestions() const { return m_sugg; }
    void setReplacement(const QString& t);
    void replace();
    void replaceAll();
    void skip();
    void skipAll();
    void addToDictionary();
    int changes() const { return m_changes; }

signals:
    void finished(const QString& message);
    void closeRequested();

private:
    QString replacement() const;
    void showWord(const QString& word);
    void finish(const QString& msg);
    std::function<DocEdit*()> m_current;
    bool m_bar;
    DocEdit* m_edit = nullptr;
    QTextCursor m_pos, m_end, m_word;
    QString m_wordText;
    QStringList m_sugg;
    QHash<QString, QString> m_auto;     // Replace All
    QSet<QString> m_skipAll;
    int m_changes = 0;
    QLabel* m_label;
    QListWidget* m_list = nullptr;
    QLineEdit* m_edit1 = nullptr;
    QComboBox* m_combo = nullptr;
    QList<QPushButton*> m_buttons;
};

// A dialog that hosts the panel for the Ami Pro and DeScribe looks.
class SpellDialog : public QDialog {
    Q_OBJECT
public:
    SpellDialog(std::function<DocEdit*()> current, QWidget* parent);
    SpellPanel* panel() const { return m_panel; }
private:
    SpellPanel* m_panel;
};

// Thesaurus: meanings on the left, synonyms on the right, Replace / Lookup / Previous.
class ThesaurusDialog : public QDialog {
    Q_OBJECT
public:
    ThesaurusDialog(DocEdit* edit, QWidget* parent);
    void lookUp(const QString& word, bool remember = true);
    QStringList meanings() const;
    QStringList synonyms() const;
    void chooseMeaning(int i);
    void chooseSynonym(int i);
    QString replacement() const;
    bool replaceInDocument();

private:
    DocEdit* m_edit;
    QTextCursor m_target;
    QStringList m_history;
    QLabel* m_looked;
    QLabel* m_meaning;
    QListWidget* m_meanings;
    QListWidget* m_synonyms;
    QLineEdit* m_replace;
    QPushButton* m_prev;
    struct Row { QString pos; QStringList words; QStringList antonyms; };
    QList<Row> m_rows;
};

// The user dictionary: words you added, plus the dictionary language.
class UserDictionaryDialog : public QDialog {
    Q_OBJECT
public:
    explicit UserDictionaryDialog(QWidget* parent);
signals:
    void languageChanged();
};
