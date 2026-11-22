#pragma once
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

// A small spell checker that reads Hunspell dictionaries (.aff + .dic). It expands each stem with its
// prefix and suffix rules at load time, so checking is a set lookup. Suggestions come from the
// dictionary's REP table and from words one or two edits away.
class Speller {
public:
    static Speller& instance();

    static QString dataDir();                         // where the dict folder is, or empty
    static QStringList languages();                   // e.g. "en_US", one per .aff/.dic pair found
    bool load(const QString& language = "en_US");     // false if the files are missing
    bool isLoaded() const { return !m_words.isEmpty(); }
    QString language() const { return m_lang; }

    bool check(const QString& word) const;            // true when the word is fine
    QStringList suggest(const QString& word, int max = 10) const;
    QStringList stems(const QString& word) const;     // dictionary stems a form came from

    void addUserWord(const QString& w);               // saved in the user dictionary file
    void removeUserWord(const QString& w);
    QStringList userWords() const;
    void ignore(const QString& w);                    // for this session only
    bool checkProperNames = true;                     // DeScribe's "Proper names": check capitalized words
    int size() const { return int(m_words.size()); }

    // word boundaries used everywhere spelling is checked: letters, digits and inner apostrophes
    struct Token { int pos, len; };
    static QList<Token> tokenize(const QString& text);

private:
    Speller() = default;
    struct Cond { QString chars; bool neg; bool any; };
    struct Rule { QString strip, add; QList<Cond> cond; };
    struct Affix { bool cross; QList<Rule> rules; };
    static QList<Cond> parseCond(const QString& c);
    static bool matchSuffix(const QString& w, const QList<Cond>& c);
    static bool matchPrefix(const QString& w, const QList<Cond>& c);
    bool known(const QString& w) const;               // exact dictionary or user word
    QString userFile() const;
    void loadUser();

    QString m_lang;
    QSet<QString> m_words;
    QSet<QString> m_lower;          // lower-cased copy, for ALL CAPS words
    QSet<QString> m_noSuggest;
    QSet<QString> m_user;
    QSet<QString> m_ignored;
    QHash<QString, QStringList> m_stem;
    QList<QPair<QString, QString>> m_rep;
    QString m_try;
};

// The thesaurus: meanings with their synonyms, from a compressed WordNet-based file.
class Thesaurus {
public:
    static Thesaurus& instance();
    struct Meaning { QString pos; QStringList words; QStringList antonyms; };
    bool load();
    bool isLoaded() const { return !m_index.isEmpty(); }
    QList<Meaning> lookup(const QString& word, QString* found = nullptr) const;   // tries stems too
    int size() const { return int(m_index.size()); }

private:
    Thesaurus() = default;
    QByteArray m_data;
    QMultiHash<QByteArray, qsizetype> m_index;
};
