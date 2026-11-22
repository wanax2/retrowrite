#include "Speller.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QFileInfo>
#include <QTextStream>
#include <functional>
#include <algorithm>

#ifndef AMBER_DICT_FALLBACK
#define AMBER_DICT_FALLBACK ""
#endif

// ================================================================ locating the data

QString Speller::dataDir() {
    QStringList tries;
    QString env = qEnvironmentVariable("AMBER_DICT_DIR");
    if (!env.isEmpty()) tries << env;
    QString app = QCoreApplication::instance() ? QCoreApplication::applicationDirPath() : QString(".");
    tries << app + "/dict" << app + "/../dict" << app + "/../share/amberpro/dict" << QString(AMBER_DICT_FALLBACK);
    for (const QString& t : tries) {
        if (t.isEmpty()) continue;
        QDir d(t);
        if (d.exists() && !d.entryList({"*.aff"}, QDir::Files).isEmpty()) return d.absolutePath();
    }
    return {};
}

QStringList Speller::languages() {
    QString dir = dataDir();
    QStringList out;
    if (dir.isEmpty()) return out;
    for (const QString& f : QDir(dir).entryList({"*.aff"}, QDir::Files, QDir::Name)) {
        QString base = f.left(f.size() - 4);
        if (QFile::exists(dir + "/" + base + ".dic")) out << base;
    }
    return out;
}

Speller& Speller::instance() {
    static Speller s;
    return s;
}

// ================================================================ affix conditions

QList<Speller::Cond> Speller::parseCond(const QString& c) {
    QList<Cond> out;
    if (c == ".") return out;
    for (int i = 0; i < c.size(); ++i) {
        if (c[i] == '.') { out << Cond{{}, false, true}; continue; }
        if (c[i] == '[') {
            int j = c.indexOf(']', i);
            if (j < 0) j = c.size();
            QString in = c.mid(i + 1, j - i - 1);
            bool neg = in.startsWith('^');
            if (neg) in.remove(0, 1);
            out << Cond{in, neg, false};
            i = j;
            continue;
        }
        out << Cond{QString(c[i]), false, false};
    }
    return out;
}

static bool condOk(const QChar ch, const Speller* , const QString& chars, bool neg, bool any) {
    if (any) return true;
    return chars.contains(ch) != neg;
}

bool Speller::matchSuffix(const QString& w, const QList<Cond>& c) {
    if (c.size() > w.size()) return false;
    int off = int(w.size() - c.size());
    for (int i = 0; i < c.size(); ++i)
        if (!condOk(w[off + i], nullptr, c[i].chars, c[i].neg, c[i].any)) return false;
    return true;
}

bool Speller::matchPrefix(const QString& w, const QList<Cond>& c) {
    if (c.size() > w.size()) return false;
    for (int i = 0; i < c.size(); ++i)
        if (!condOk(w[i], nullptr, c[i].chars, c[i].neg, c[i].any)) return false;
    return true;
}

// ================================================================ loading

static QString decode(const QByteArray& raw, const QByteArray& set) {
    if (set.isEmpty() || set == "UTF-8" || set == "utf-8") return QString::fromUtf8(raw);
    return QString::fromLatin1(raw);   // ISO8859-1 and friends: close enough for word lists
}

bool Speller::load(const QString& language) {
    QString dir = dataDir();
    QFile af(dir + "/" + language + ".aff"), df(dir + "/" + language + ".dic");
    if (dir.isEmpty() || !af.open(QIODevice::ReadOnly) || !df.open(QIODevice::ReadOnly)) return false;
    m_words.clear(); m_lower.clear(); m_noSuggest.clear(); m_stem.clear(); m_rep.clear(); m_try.clear();

    QByteArray affRaw = af.readAll();
    QByteArray set;
    for (const QByteArray& l : affRaw.split('\n'))
        if (l.startsWith("SET ")) set = l.mid(4).trimmed();
    int flagMode = 0;   // 0 single char, 1 long (two chars), 2 numbers
    QString noSuggest, onlyCompound;
    QHash<QString, Affix> pfx, sfx;
    for (const QString& line : decode(affRaw, set).split('\n')) {
        QStringList p = line.simplified().split(' ', Qt::SkipEmptyParts);
        if (p.isEmpty() || p[0].startsWith('#')) continue;
        if (p[0] == "FLAG" && p.size() > 1) flagMode = p[1] == "long" ? 1 : p[1] == "num" ? 2 : 0;
        else if (p[0] == "TRY" && p.size() > 1) m_try = p[1];
        else if (p[0] == "NOSUGGEST" && p.size() > 1) noSuggest = p[1];
        else if (p[0] == "ONLYINCOMPOUND" && p.size() > 1) onlyCompound = p[1];
        else if (p[0] == "REP" && p.size() >= 3) m_rep << qMakePair(p[1].replace('_', ' '), p[2].replace('_', ' '));
        else if ((p[0] == "PFX" || p[0] == "SFX") && p.size() >= 4) {
            QHash<QString, Affix>& tab = p[0] == "PFX" ? pfx : sfx;
            bool header = p.size() == 4 && (p[2] == "Y" || p[2] == "N");
            if (header) { tab[p[1]].cross = p[2] == "Y"; continue; }
            Rule r;
            r.strip = p[2] == "0" ? QString() : p[2];
            QString add = p[3];
            int slash = int(add.indexOf('/'));
            if (slash >= 0) add = add.left(slash);
            r.add = add == "0" ? QString() : add;
            r.cond = parseCond(p.size() > 4 ? p[4] : QString("."));
            tab[p[1]].rules << r;
        }
    }

    auto splitFlags = [&](const QString& f) {
        QStringList out;
        if (flagMode == 2) out = f.split(',', Qt::SkipEmptyParts);
        else if (flagMode == 1) for (int i = 0; i + 1 < f.size(); i += 2) out << f.mid(i, 2);
        else for (QChar c : f) out << QString(c);
        return out;
    };

    QByteArray dicRaw = df.readAll();
    QList<QByteArray> lines = dicRaw.split('\n');
    m_words.reserve(int(lines.size()) * 2);
    for (int li = 1; li < lines.size(); ++li) {
        QString line = decode(lines[li], set).trimmed();
        if (line.isEmpty()) continue;
        int tab = int(line.indexOf('\t'));
        if (tab >= 0) line = line.left(tab);
        QString word = line, flagStr;
        int slash = -1;
        for (int i = 0; i < line.size(); ++i)
            if (line[i] == '/' && (i == 0 || line[i - 1] != '\\')) { slash = i; break; }
        if (slash > 0) { word = line.left(slash); flagStr = line.mid(slash + 1); }
        word.replace("\\/", "/");
        QStringList flags = splitFlags(flagStr);
        if (!onlyCompound.isEmpty() && flags.contains(onlyCompound)) continue;
        bool noSug = !noSuggest.isEmpty() && flags.contains(noSuggest);

        QStringList forms{word};
        QList<QPair<QString, bool>> suffixed;   // form, cross-product allowed
        for (const QString& fl : flags) {
            auto it = sfx.constFind(fl);
            if (it == sfx.constEnd()) continue;
            for (const Rule& r : it->rules) {
                if (!word.endsWith(r.strip) || !matchSuffix(word, r.cond)) continue;
                QString f = word.left(word.size() - r.strip.size()) + r.add;
                forms << f;
                suffixed << qMakePair(f, it->cross);
            }
        }
        for (const QString& fl : flags) {
            auto it = pfx.constFind(fl);
            if (it == pfx.constEnd()) continue;
            for (const Rule& r : it->rules) {
                if (!word.startsWith(r.strip) || !matchPrefix(word, r.cond)) continue;
                forms << r.add + word.mid(r.strip.size());
                if (!it->cross) continue;
                for (const auto& [s, cross] : suffixed)
                    if (cross && s.startsWith(r.strip)) forms << r.add + s.mid(r.strip.size());
            }
        }
        for (const QString& f : forms) {
            m_words.insert(f);
            m_lower.insert(f.toLower());
            if (noSug) m_noSuggest.insert(f);
            if (f != word) {
                QStringList& st = m_stem[f.toLower()];
                if (!st.contains(word)) st << word;
            }
        }
    }
    m_lang = language;
    loadUser();
    return !m_words.isEmpty();
}

QString Speller::userFile() const {
    QString d = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return d + "/user.dic";
}

void Speller::loadUser() {
    m_user.clear();
    QFile f(userFile());
    if (!f.open(QIODevice::ReadOnly)) return;
    for (const QByteArray& l : f.readAll().split('\n')) {
        QString w = QString::fromUtf8(l).trimmed();
        if (!w.isEmpty()) m_user.insert(w);
    }
}

void Speller::addUserWord(const QString& w) {
    QString t = w.trimmed();
    if (t.isEmpty()) return;
    m_user.insert(t);
    QDir().mkpath(QFileInfo(userFile()).absolutePath());
    QFile f(userFile());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QStringList all(m_user.begin(), m_user.end());
        all.sort(Qt::CaseInsensitive);
        f.write(all.join('\n').toUtf8() + "\n");
    }
}

void Speller::removeUserWord(const QString& w) {
    m_user.remove(w);
    QFile f(userFile());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QStringList all(m_user.begin(), m_user.end());
        all.sort(Qt::CaseInsensitive);
        f.write(all.join('\n').toUtf8() + (all.isEmpty() ? "" : "\n"));
    }
}

QStringList Speller::userWords() const {
    QStringList all(m_user.begin(), m_user.end());
    all.sort(Qt::CaseInsensitive);
    return all;
}

void Speller::ignore(const QString& w) { m_ignored.insert(w); }

// ================================================================ checking

QList<Speller::Token> Speller::tokenize(const QString& t) {
    QList<Token> out;
    auto wordChar = [](QChar c) { return c.isLetterOrNumber() || c.isMark(); };
    int i = 0, n = int(t.size());
    while (i < n) {
        if (!wordChar(t[i])) { ++i; continue; }
        int s = i;
        while (i < n) {
            if (wordChar(t[i])) { ++i; continue; }
            bool apos = (t[i] == '\'' || t[i] == QChar(0x2019)) && i + 1 < n && wordChar(t[i + 1]);
            if (apos) { ++i; continue; }
            break;
        }
        out << Token{s, i - s};
    }
    return out;
}

bool Speller::known(const QString& w) const {
    return m_words.contains(w) || m_user.contains(w) || m_ignored.contains(w);
}

bool Speller::check(const QString& word) const {
    if (!isLoaded()) return true;
    QString w = word;
    w.replace(QChar(0x2019), '\'');
    if (w.size() <= 1) return true;
    for (QChar c : w) if (c.isDigit()) return true;
    if (known(w)) return true;
    bool firstUpper = w[0].isUpper();
    QString rest = w.mid(1);
    bool allUpper = w.toUpper() == w;
    if (firstUpper && !checkProperNames) return true;
    if (firstUpper && rest.toLower() == rest) {
        QString lowered = w[0].toLower() + rest;
        if (known(lowered)) return true;
    }
    if (allUpper) {
        QString lw = w.toLower();
        if (m_lower.contains(lw) || m_user.contains(lw)) return true;
    }
    if (w.endsWith("'s") && check(w.left(w.size() - 2))) return true;   // possessive of any known word
    if (w.contains('-')) {
        for (const QString& part : w.split('-', Qt::SkipEmptyParts)) if (!check(part)) return false;
        return true;
    }
    return false;
}

QStringList Speller::stems(const QString& word) const {
    return m_stem.value(word.toLower());
}

// how alike two words look: shared prefix, shared letters in order, same length
static int likeness(const QString& a, const QString& b) {
    int pre = 0;
    while (pre < a.size() && pre < b.size() && a[pre] == b[pre]) ++pre;
    // longest common subsequence
    QVector<int> prev(b.size() + 1, 0), cur(b.size() + 1, 0);
    for (int i = 1; i <= a.size(); ++i) {
        for (int j = 1; j <= b.size(); ++j)
            cur[j] = a[i - 1] == b[j - 1] ? prev[j - 1] + 1 : std::max(prev[j], cur[j - 1]);
        std::swap(prev, cur);
    }
    int lcs = prev[b.size()];
    return pre * 3 + lcs * 4 - std::abs(int(a.size() - b.size())) * 3 + (a.isEmpty() || b.isEmpty() || a[0] != b[0] ? -6 : 0);
}

QStringList Speller::suggest(const QString& word, int max) const {
    if (!isLoaded() || word.isEmpty()) return {};
    QString w = word;
    w.replace(QChar(0x2019), '\'');
    const bool allUpper = w.size() > 1 && w.toUpper() == w;
    const bool cap = w[0].isUpper() && !allUpper;
    QString base = (allUpper || cap) ? w.toLower() : w;

    QHash<QString, int> found;   // candidate -> score (lower is better)
    auto valid = [&](const QString& c) {
        if (c.isEmpty() || m_noSuggest.contains(c)) return false;
        if (m_words.contains(c) || m_user.contains(c)) return true;
        if (cap || allUpper) {
            QString cc = c;
            cc[0] = cc[0].toUpper();
            return m_words.contains(cc);
        }
        return false;
    };
    auto offer = [&](const QString& c, int level, int cost) {
        if (c == base) return;
        QString shown = c;
        if (!m_words.contains(c) && !m_user.contains(c) && (cap || allUpper)) shown[0] = shown[0].toUpper();
        int score = level * 1000 + cost * 6 - likeness(base, c);
        auto it = found.find(shown);
        if (it == found.end() || *it > score) found[shown] = score;
    };

    // 0. only the capital letter is wrong (paris -> Paris)
    if (!cap && !allUpper) {
        QString capd = base;
        capd[0] = capd[0].toUpper();
        if (m_words.contains(capd)) found[capd] = -1000;
    }
    // 1. the dictionary's own list of common mistakes
    for (const auto& [from, to] : m_rep) {
        int at = int(base.indexOf(from));
        while (at >= 0) {
            QString c = base.left(at) + to + base.mid(at + from.size());
            if (c.contains(' ')) {
                bool ok = true;
                for (const QString& part : c.split(' ')) if (!valid(part)) ok = false;
                if (ok) offer(c, 0, 0);
            } else if (valid(c)) offer(c, 0, 0);
            at = int(base.indexOf(from, at + 1));
        }
    }

    // 2. one edit away
    QString alpha = m_try.isEmpty() ? QString("abcdefghijklmnopqrstuvwxyz'") : m_try;
    QString lowerAlpha;
    for (QChar c : alpha) if (!c.isUpper() && !lowerAlpha.contains(c)) lowerAlpha += c;
    // each edit carries a cost: swapped letters and doubled letters are the usual slips
    static const char* rows[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
    auto near = [](QChar a, QChar b) {
        int ra = -1, ca = 0, rb = -1, cb = 0;
        for (int r = 0; r < 3; ++r) {
            int i = int(QString(rows[r]).indexOf(a)), j = int(QString(rows[r]).indexOf(b));
            if (i >= 0) { ra = r; ca = i; }
            if (j >= 0) { rb = r; cb = j; }
        }
        return ra >= 0 && rb >= 0 && std::abs(ra - rb) <= 1 && std::abs(ca - cb) <= 1;
    };
    auto vowel = [](QChar c) { return QString("aeiouy").contains(c); };
    auto edits = [&](const QString& s, const QString& letters, const std::function<void(const QString&, int)>& f) {
        for (int i = 0; i < s.size(); ++i) {                                                           // delete
            bool dbl = (i > 0 && s[i - 1] == s[i]) || (i + 1 < s.size() && s[i + 1] == s[i]);
            f(s.left(i) + s.mid(i + 1), dbl ? 1 : 5);
        }
        for (int i = 0; i + 1 < s.size(); ++i) { QString t = s; std::swap(t[i], t[i + 1]); f(t, 0); }  // swap
        for (int i = 0; i < s.size(); ++i)                                                             // change
            for (QChar c : letters) if (c != s[i]) {
                QString t = s; t[i] = c;
                f(t, (vowel(c) && vowel(s[i])) || near(c, s[i]) ? 3 : 6);
            }
        for (int i = 0; i <= s.size(); ++i)                                                            // insert
            for (QChar c : letters) {
                bool dbl = (i > 0 && s[i - 1] == c) || (i < s.size() && s[i] == c);
                f(s.left(i) + c + s.mid(i), c == '\'' ? 0 : dbl ? 1 : 5);
            }
    };
    QStringList ones;
    edits(base, lowerAlpha, [&](const QString& c, int cost) {
        ones << c;
        if (valid(c)) offer(c, 1, cost);
    });
    // two words run together
    for (int i = 1; i < base.size(); ++i) {
        QString a = base.left(i), b = base.mid(i);
        if (a.size() > 2 && b.size() > 2 && valid(a) && valid(b)) offer(a + " " + b, 2, 0);
    }

    // 3. two edits away, only when one edit found little
    if (found.size() < 4 && base.size() <= 14) {
        const QString letters = "abcdefghijklmnopqrstuvwxyz";
        QSet<QString> seen;
        for (const QString& o : ones) {
            if (seen.contains(o)) continue;
            seen.insert(o);
            edits(o, letters, [&](const QString& c, int cost) { if (valid(c)) offer(c, 3, cost); });
        }
    }

    QList<QPair<int, QString>> ranked;
    for (auto it = found.begin(); it != found.end(); ++it) ranked << qMakePair(it.value(), it.key());
    std::sort(ranked.begin(), ranked.end());
    QStringList out;
    for (const auto& [score, c] : ranked) {
        QString s = c;
        if (allUpper) s = s.toUpper();
        else if (cap) s[0] = s[0].toUpper();
        if (!out.contains(s)) out << s;
        if (out.size() >= max) break;
    }
    return out;
}

// ================================================================ thesaurus

Thesaurus& Thesaurus::instance() {
    static Thesaurus t;
    return t;
}

bool Thesaurus::load() {
    if (isLoaded()) return true;
    QString dir = Speller::dataDir();
    QFile f(dir + "/th_en_US.amt");
    if (dir.isEmpty() || !f.open(QIODevice::ReadOnly)) return false;
    m_data = qUncompress(f.readAll());
    if (m_data.isEmpty()) return false;
    m_index.reserve(160000);
    qsizetype pos = 0, n = m_data.size();
    while (pos < n) {
        qsizetype end = m_data.indexOf('\n', pos);
        if (end < 0) end = n;
        qsizetype tab = m_data.indexOf('\t', pos);
        if (tab > pos && tab < end) {
            QByteArray key = m_data.mid(pos, tab - pos);
            bool ascii = true;
            for (char c : key) if (uchar(c) >= 0x80) { ascii = false; break; }
            key = ascii ? key.toLower() : QString::fromUtf8(key).toLower().toUtf8();
            m_index.insert(key, pos);
        }
        pos = end + 1;
    }
    return isLoaded();
}

QList<Thesaurus::Meaning> Thesaurus::lookup(const QString& word, QString* found) const {
    QList<Meaning> out;
    if (!isLoaded()) return out;
    QString w = word.trimmed();
    w.replace(QChar(0x2019), '\'');
    QStringList tries{w};
    for (const QString& s : Speller::instance().stems(w)) if (!tries.contains(s)) tries << s;
    // plain English endings, in case the speller is not loaded
    for (const char* end : {"s", "es", "ed", "d", "ing", "ly"}) {
        QString e = end;
        if (w.size() > e.size() + 2 && w.endsWith(e, Qt::CaseInsensitive)) tries << w.left(w.size() - e.size());
    }
    if (w.endsWith("ies", Qt::CaseInsensitive) && w.size() > 4) tries << w.left(w.size() - 3) + "y";
    for (const QString& t : tries) {
        const QByteArray key = t.toLower().toUtf8();
        QList<qsizetype> offs = m_index.values(key);
        std::sort(offs.begin(), offs.end());
        for (qsizetype off : offs) {
            qsizetype end = m_data.indexOf('\n', off);
            if (end < 0) end = m_data.size();
            QStringList parts = QString::fromUtf8(m_data.mid(off, end - off)).split('\t');
            for (int i = 1; i < parts.size(); ++i) {
                QStringList ws = parts[i].split('|');
                Meaning m;
                m.pos = ws.value(0);
                for (int k = 1; k < ws.size(); ++k) {
                    if (ws[k].startsWith('~')) m.antonyms << ws[k].mid(1);
                    else if (ws[k].compare(t, Qt::CaseInsensitive) != 0) m.words << ws[k];
                }
                if (!m.words.isEmpty() || !m.antonyms.isEmpty()) out << m;
            }
        }
        if (!out.isEmpty()) {
            if (found) *found = t;
            return out;
        }
    }
    return out;
}
