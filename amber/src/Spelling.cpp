#include "Spelling.h"
#include "Common.h"
#include "DocEdit.h"
#include "Speller.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTextBlock>
#include <QTextDocument>
#include <QVBoxLayout>

// ================================================================ highlighter

DocHighlighter::DocHighlighter(QTextDocument* doc) : QSyntaxHighlighter(doc) {}

void DocHighlighter::setSpelling(bool on) {
    if (on == m_spell) return;
    m_spell = on;
    rehighlight();
}

void DocHighlighter::setShowFields(bool on) {
    if (on == m_fields) return;
    m_fields = on;
    rehighlight();
}

void DocHighlighter::highlightBlock(const QString& text) {
    if (!m_spell && !m_fields) return;
    const QTextBlock b = currentBlock();
    struct Span { int a, b; };
    QList<Span> skip;
    for (auto it = b.begin(); !it.atEnd(); ++it) {
        QTextFragment fr = it.fragment();
        if (!fr.isValid()) continue;
        const QTextCharFormat f = fr.charFormat();
        int a = fr.position() - b.position(), len = fr.length();
        if (Spelling::skipFormat(f)) skip << Span{a, a + len};
        if (m_fields && !f.stringProperty(Prop::FieldCode).isEmpty()) {
            QTextCharFormat shade;
            shade.setBackground(QColor(214, 222, 238));
            setFormat(a, len, shade);
        }
    }
    if (!m_spell || !Speller::instance().isLoaded()) return;
    QTextCharFormat squiggle;
    squiggle.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
    squiggle.setUnderlineColor(QColor(220, 0, 0));
    for (const Speller::Token& t : Speller::tokenize(text)) {
        bool skipped = false;
        for (const Span& s : skip) if (t.pos < s.b && t.pos + t.len > s.a) { skipped = true; break; }
        if (skipped) continue;
        if (!Speller::instance().check(text.mid(t.pos, t.len))) setFormat(t.pos, t.len, squiggle);
    }
}

// ================================================================ helpers

bool Spelling::skipFormat(const QTextCharFormat& f) {
    return f.intProperty(Prop::RevType) == RevDelete || !f.stringProperty(Prop::MergeField).isEmpty()
        || !f.stringProperty(Prop::FieldCode).isEmpty() || f.isImageFormat();
}

QTextCursor Spelling::wordAt(QTextDocument* doc, int pos) {
    QTextBlock b = doc->findBlock(pos);
    if (!b.isValid()) return {};
    int rel = pos - b.position();
    for (const Speller::Token& t : Speller::tokenize(b.text())) {
        if (rel >= t.pos && rel <= t.pos + t.len) {
            QTextCursor c(doc);
            c.setPosition(b.position() + t.pos);
            c.setPosition(b.position() + t.pos + t.len, QTextCursor::KeepAnchor);
            return c;
        }
    }
    return {};
}

bool Spelling::ensureLoaded(QWidget* parent) {
    Speller& s = Speller::instance();
    if (s.isLoaded()) return true;
    QString want = QSettings().value("spellLanguage", "en_US").toString();
    if (s.load(want)) return true;
    for (const QString& l : Speller::languages()) if (s.load(l)) return true;
    if (parent)
        QMessageBox::warning(parent, "Spell Check",
                             "The spelling dictionary was not found.\n\nAmber Pro looks for a folder named \"dict\" "
                             "next to the program, holding Hunspell dictionary files such as en_US.aff and en_US.dic.");
    return false;
}

static QTextCharFormat charAt(QTextDocument* doc, int pos) {
    QTextCursor c(doc);
    c.setPosition(std::min(pos + 1, doc->characterCount() - 1));
    return c.charFormat();
}

// ================================================================ spell panel

SpellPanel::SpellPanel(std::function<DocEdit*()> current, bool bar, QWidget* parent)
    : QWidget(parent), m_current(std::move(current)), m_bar(bar) {
    m_label = new QLabel;
    m_label->setTextFormat(Qt::RichText);
    auto mk = [this](const QString& t, void (SpellPanel::*fn)()) {
        auto* b = new QPushButton(t);
        b->setAutoDefault(false);
        connect(b, &QPushButton::clicked, this, fn);
        m_buttons << b;
        return b;
    };
    QPushButton* bAll = mk("Replace &All", &SpellPanel::replaceAll);
    QPushButton* bRep = mk("&Replace", &SpellPanel::replace);
    QPushButton* bSkipAll = mk("S&kip All", &SpellPanel::skipAll);
    QPushButton* bSkip = mk("&Skip", &SpellPanel::skip);
    QPushButton* bAdd = mk("A&dd To Dictionary", &SpellPanel::addToDictionary);
    auto* done = new QPushButton(bar ? "D&one" : "&Close");
    done->setAutoDefault(false);
    connect(done, &QPushButton::clicked, this, &SpellPanel::closeRequested);

    if (bar) {
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(4, 2, 4, 2);
        m_label->setMinimumWidth(170);
        h->addWidget(m_label);
        h->addWidget(new QLabel("Replace with:"));
        m_combo = new QComboBox;
        m_combo->setEditable(true);
        m_combo->setMinimumWidth(160);
        m_combo->setInsertPolicy(QComboBox::NoInsert);
        h->addWidget(m_combo);
        for (QPushButton* b : {bAll, bRep, bSkipAll, bSkip, bAdd, done}) h->addWidget(b);
        h->addStretch();
        connect(m_combo->lineEdit(), &QLineEdit::returnPressed, this, &SpellPanel::replace);
    } else {
        auto* g = new QGridLayout(this);
        g->addWidget(m_label, 0, 0, 1, 2);
        auto* lw = new QLabel("Replace &with:");
        g->addWidget(lw, 1, 0, 1, 2);
        m_edit1 = new QLineEdit;
        lw->setBuddy(m_edit1);
        g->addWidget(m_edit1, 2, 0);
        m_list = new QListWidget;
        m_list->setMinimumSize(200, 150);
        g->addWidget(m_list, 3, 0, 6, 1);
        int r = 2;
        for (QPushButton* b : {bAll, bRep, bSkipAll, bSkip, bAdd}) g->addWidget(b, r++, 1);
        g->addWidget(done, 8, 1, Qt::AlignBottom);
        connect(m_list, &QListWidget::currentTextChanged, m_edit1, &QLineEdit::setText);
        connect(m_list, &QListWidget::itemDoubleClicked, this, [this] { replace(); });
        connect(m_edit1, &QLineEdit::returnPressed, this, &SpellPanel::replace);
    }
    for (QPushButton* b : m_buttons) b->setEnabled(false);
}

QString SpellPanel::replacement() const {
    return m_bar ? m_combo->currentText() : m_edit1->text();
}

void SpellPanel::setReplacement(const QString& t) {
    if (m_bar) m_combo->setEditText(t);
    else m_edit1->setText(t);
}

void SpellPanel::start(Range r) {
    m_edit = m_current();
    m_auto.clear();
    m_skipAll.clear();
    m_changes = 0;
    m_word = QTextCursor();
    if (!m_edit) { finish("There is no document to check."); return; }
    if (!Spelling::ensureLoaded(window())) { finish("No dictionary."); return; }
    QTextDocument* doc = m_edit->document();
    QTextCursor c = m_edit->textCursor();
    m_pos = QTextCursor(doc);
    m_end = QTextCursor(doc);
    m_end.movePosition(QTextCursor::End);
    if (r == Selection && c.hasSelection()) {
        m_pos.setPosition(c.selectionStart());
        m_end.setPosition(c.selectionEnd());
    } else if (r == FromCursor) {
        QTextCursor w = Spelling::wordAt(doc, c.selectionStart());
        m_pos.setPosition(w.isNull() ? c.selectionStart() : w.selectionStart());
    }
    findNext();
}

bool SpellPanel::findNext() {
    if (!m_edit) return false;
    QTextDocument* doc = m_edit->document();
    Speller& sp = Speller::instance();
    int pos = m_pos.position();
    bool restart = true;
    while (restart) {
        restart = false;
        const int end = m_end.position();
        for (QTextBlock b = doc->findBlock(pos); b.isValid() && b.position() < end && !restart; b = b.next()) {
            const QString text = b.text();
            for (const Speller::Token& t : Speller::tokenize(text)) {
                const int abs = b.position() + t.pos;
                if (abs < pos) continue;
                if (abs + t.len > end) break;
                if (Spelling::skipFormat(charAt(doc, abs))) continue;
                const QString w = text.mid(t.pos, t.len);
                QTextCursor wc(doc);
                wc.setPosition(abs);
                wc.setPosition(abs + t.len, QTextCursor::KeepAnchor);
                auto a = m_auto.constFind(w);
                if (a != m_auto.constEnd()) {
                    wc.insertText(*a);
                    ++m_changes;
                    pos = abs + int(a->size());
                    restart = true;    // the block changed under us: look again from here
                    break;
                }
                if (m_skipAll.contains(w) || sp.check(w)) continue;
                m_word = wc;
                m_pos.setPosition(abs);
                m_edit->setTextCursor(wc);
                m_edit->ensureCursorVisible();
                showWord(w);
                return true;
            }
        }
    }
    QString msg = "Spell check is complete.";
    if (m_changes) msg += QString(" %1 word%2 changed.").arg(m_changes).arg(m_changes == 1 ? "" : "s");
    finish(msg);
    return false;
}

void SpellPanel::showWord(const QString& word) {
    m_wordText = word;
    m_sugg = Speller::instance().suggest(word);
    m_label->setText(QString("Unknown word: <b>%1</b>").arg(word.toHtmlEscaped()));
    if (m_bar) {
        m_combo->clear();
        m_combo->addItems(m_sugg);
        m_combo->setEditText(m_sugg.value(0, word));
    } else {
        m_list->clear();
        m_list->addItems(m_sugg);
        if (m_sugg.isEmpty()) m_edit1->setText(word);
        else m_list->setCurrentRow(0);
        m_edit1->setFocus();
        m_edit1->selectAll();
    }
    for (QPushButton* b : m_buttons) b->setEnabled(true);
}

void SpellPanel::finish(const QString& msg) {
    m_word = QTextCursor();
    m_wordText.clear();
    m_sugg.clear();
    m_label->setText(msg);
    if (m_list) m_list->clear();
    if (m_edit1) m_edit1->clear();
    if (m_combo) m_combo->clear();
    for (QPushButton* b : m_buttons) b->setEnabled(false);
    emit finished(msg);
}

void SpellPanel::replace() {
    if (m_word.isNull() || !m_edit) return;
    QString r = replacement();
    if (m_word.selectedText() != m_wordText) { findNext(); return; }   // the text moved; look again
    m_word.insertText(r);
    ++m_changes;
    m_pos.setPosition(m_word.position());
    findNext();
}

void SpellPanel::replaceAll() {
    if (m_word.isNull()) return;
    m_auto[m_wordText] = replacement();
    replace();
}

void SpellPanel::skip() {
    if (m_word.isNull()) return;
    m_pos.setPosition(m_word.selectionEnd());
    findNext();
}

void SpellPanel::skipAll() {
    if (m_word.isNull()) return;
    m_skipAll.insert(m_wordText);
    skip();
}

void SpellPanel::addToDictionary() {
    if (m_word.isNull()) return;
    Speller::instance().addUserWord(m_wordText);
    if (m_edit) m_edit->recheckSpelling();
    skip();
}

SpellDialog::SpellDialog(std::function<DocEdit*()> current, QWidget* parent) : QDialog(parent) {
    setWindowTitle("Spell Check");
    auto* v = new QVBoxLayout(this);
    m_panel = new SpellPanel(std::move(current), false, this);
    v->addWidget(m_panel);
    connect(m_panel, &SpellPanel::closeRequested, this, &QDialog::close);
}

// ================================================================ thesaurus

ThesaurusDialog::ThesaurusDialog(DocEdit* edit, QWidget* parent) : QDialog(parent), m_edit(edit) {
    setWindowTitle("Thesaurus");
    auto* g = new QGridLayout(this);
    g->addWidget(new QLabel("Word looked up:"), 0, 0);
    m_looked = new QLabel;
    QFont bf = m_looked->font();
    bf.setBold(true);
    m_looked->setFont(bf);
    g->addWidget(m_looked, 0, 1);
    auto* lm = new QLabel("&Meaning variations:");
    auto* ls = new QLabel("&Synonyms:");
    g->addWidget(lm, 1, 0);
    g->addWidget(ls, 1, 1);
    m_meanings = new QListWidget;
    m_synonyms = new QListWidget;
    lm->setBuddy(m_meanings);
    ls->setBuddy(m_synonyms);
    m_meanings->setMinimumSize(210, 190);
    m_synonyms->setMinimumSize(210, 190);
    g->addWidget(m_meanings, 2, 0);
    g->addWidget(m_synonyms, 2, 1);
    m_meaning = new QLabel;
    m_meaning->setWordWrap(true);
    m_meaning->setMinimumHeight(34);
    g->addWidget(m_meaning, 3, 0, 1, 2);
    auto* row = new QHBoxLayout;
    auto* lr = new QLabel("Replace &with:");
    row->addWidget(lr);
    m_replace = new QLineEdit;
    lr->setBuddy(m_replace);
    row->addWidget(m_replace, 1);
    g->addLayout(row, 4, 0, 1, 2);
    auto* bb = new QDialogButtonBox;
    QPushButton* rep = bb->addButton("&Replace", QDialogButtonBox::AcceptRole);
    QPushButton* look = bb->addButton("&Lookup", QDialogButtonBox::ActionRole);
    m_prev = bb->addButton("&Previous", QDialogButtonBox::ActionRole);
    bb->addButton(QDialogButtonBox::Cancel);
    g->addWidget(bb, 5, 0, 1, 2);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(rep, &QPushButton::clicked, this, [this] { if (replaceInDocument()) accept(); });
    connect(look, &QPushButton::clicked, this, [this] { lookUp(m_replace->text()); });
    connect(m_prev, &QPushButton::clicked, this, [this] {
        if (m_history.size() < 2) return;
        m_history.removeLast();
        lookUp(m_history.last(), false);
    });
    connect(m_meanings, &QListWidget::currentRowChanged, this, &ThesaurusDialog::chooseMeaning);
    connect(m_synonyms, &QListWidget::currentRowChanged, this, &ThesaurusDialog::chooseSynonym);
    connect(m_synonyms, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        lookUp(it->data(Qt::UserRole).toString());
    });

    Thesaurus::instance().load();
    QTextCursor c = edit ? edit->textCursor() : QTextCursor();
    QString word;
    if (edit) {
        if (c.hasSelection()) m_target = c;
        else m_target = Spelling::wordAt(edit->document(), c.position());
        word = m_target.isNull() ? QString() : m_target.selectedText().trimmed();
    }
    lookUp(word);
}

void ThesaurusDialog::lookUp(const QString& word, bool remember) {
    QString w = word.trimmed();
    m_looked->setText(w.isEmpty() ? QString("(no word)") : w);
    if (remember && !w.isEmpty() && (m_history.isEmpty() || m_history.last() != w)) m_history << w;
    m_prev->setEnabled(m_history.size() > 1);
    m_rows.clear();
    m_meanings->blockSignals(true);
    m_meanings->clear();
    m_meanings->blockSignals(false);
    m_synonyms->clear();
    if (!Thesaurus::instance().isLoaded()) {
        m_meaning->setText("The thesaurus file (dict/th_en_US.amt) was not found.");
        return;
    }
    QString found;
    for (const Thesaurus::Meaning& m : Thesaurus::instance().lookup(w, &found))
        m_rows << Row{m.pos, m.words, m.antonyms};
    if (m_rows.isEmpty()) {
        m_meaning->setText(w.isEmpty() ? QString("Type a word in Replace with and choose Lookup.")
                                       : QString("\"%1\" is not in the thesaurus.").arg(w));
        if (!w.isEmpty() && Spelling::ensureLoaded(nullptr) && !Speller::instance().check(w)) {
            m_meaning->setText(QString("\"%1\" is not in the thesaurus. Did you mean one of these?").arg(w));
            for (const QString& s : Speller::instance().suggest(w, 8)) {
                auto* it = new QListWidgetItem(s, m_synonyms);
                it->setData(Qt::UserRole, s);
            }
        }
        m_replace->setText(w);
        return;
    }
    if (found.compare(w, Qt::CaseInsensitive) != 0) m_looked->setText(QString("%1  (%2)").arg(w, found));
    for (const Row& r : m_rows) m_meanings->addItem(QString("%1 (%2)").arg(r.words.value(0, r.antonyms.value(0)), r.pos));
    m_meanings->setCurrentRow(0);
}

void ThesaurusDialog::chooseMeaning(int i) {
    m_synonyms->clear();
    if (i < 0 || i >= m_rows.size()) return;
    const Row& r = m_rows[i];
    QString pos = r.pos == "adj" ? "adjective" : r.pos == "adv" ? "adverb" : r.pos;
    m_meaning->setText(QString("%1: %2").arg(pos, r.words.mid(0, 4).join(", ")));
    for (const QString& s : r.words) {
        auto* it = new QListWidgetItem(s, m_synonyms);
        it->setData(Qt::UserRole, s);
    }
    for (const QString& a : r.antonyms) {
        auto* it = new QListWidgetItem(a + "  (antonym)", m_synonyms);
        it->setData(Qt::UserRole, a);
        it->setForeground(QColor(128, 0, 0));
    }
    m_synonyms->setCurrentRow(0);
}

void ThesaurusDialog::chooseSynonym(int i) {
    if (QListWidgetItem* it = m_synonyms->item(i)) m_replace->setText(it->data(Qt::UserRole).toString());
}

QStringList ThesaurusDialog::meanings() const {
    QStringList out;
    for (int i = 0; i < m_meanings->count(); ++i) out << m_meanings->item(i)->text();
    return out;
}

QStringList ThesaurusDialog::synonyms() const {
    QStringList out;
    for (int i = 0; i < m_synonyms->count(); ++i) out << m_synonyms->item(i)->data(Qt::UserRole).toString();
    return out;
}

QString ThesaurusDialog::replacement() const { return m_replace->text(); }

bool ThesaurusDialog::replaceInDocument() {
    if (!m_edit) return false;
    QString r = m_replace->text().trimmed();
    if (r.isEmpty()) return false;
    QTextCursor c = m_target.isNull() ? m_edit->textCursor() : m_target;
    QString old = c.selectedText();
    if (!old.isEmpty() && old[0].isUpper() && r[0].isLower()) {
        if (old.size() > 1 && old.toUpper() == old) r = r.toUpper();
        else r[0] = r[0].toUpper();
    }
    c.insertText(r);
    m_edit->setTextCursor(c);
    return true;
}

// ================================================================ user dictionary

UserDictionaryDialog::UserDictionaryDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("User Dictionary");
    auto* g = new QGridLayout(this);
    auto* ll = new QLabel("Dictionary &language:");
    g->addWidget(ll, 0, 0);
    auto* lang = new QComboBox;
    ll->setBuddy(lang);
    lang->addItems(Speller::languages());
    lang->setCurrentText(Speller::instance().isLoaded() ? Speller::instance().language()
                                                        : QSettings().value("spellLanguage", "en_US").toString());
    g->addWidget(lang, 0, 1);
    g->addWidget(new QLabel("Words you have added:"), 1, 0, 1, 2);
    auto* list = new QListWidget;
    list->addItems(Speller::instance().userWords());
    list->setMinimumSize(260, 220);
    g->addWidget(list, 2, 0, 4, 1);
    auto* add = new QPushButton("&Add...");
    auto* del = new QPushButton("&Delete");
    auto* close = new QPushButton("Close");
    g->addWidget(add, 2, 1);
    g->addWidget(del, 3, 1);
    g->addWidget(close, 5, 1, Qt::AlignBottom);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(add, &QPushButton::clicked, this, [this, list] {
        QString w = QInputDialog::getText(this, "Add Word", "Word:").trimmed();
        if (w.isEmpty()) return;
        Spelling::ensureLoaded(this);
        Speller::instance().addUserWord(w);
        list->clear();
        list->addItems(Speller::instance().userWords());
    });
    connect(del, &QPushButton::clicked, this, [list] {
        if (!list->currentItem()) return;
        Speller::instance().removeUserWord(list->currentItem()->text());
        delete list->takeItem(list->currentRow());
    });
    connect(lang, &QComboBox::currentTextChanged, this, [this](const QString& l) {
        if (Speller::instance().load(l)) {
            QSettings().setValue("spellLanguage", l);
            emit languageChanged();
        }
    });
}
