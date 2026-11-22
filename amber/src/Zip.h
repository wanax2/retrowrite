#pragma once
#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>

// Minimal ZIP support for .docx: writes stored (uncompressed) entries, reads stored and deflated ones.
class ZipWriter {
public:
    void add(const QString& name, const QByteArray& data);
    QByteArray finish();
private:
    struct Entry { QByteArray name; quint32 crc; quint32 size; quint32 offset; };
    QList<Entry> m_entries;
    QByteArray m_out;
};

class ZipReader {
public:
    bool open(const QByteArray& zipData);
    QStringList names() const { return m_entries.keys(); }
    bool contains(const QString& name) const { return m_entries.contains(name); }
    QByteArray read(const QString& name, bool* ok = nullptr) const;
private:
    struct Entry { quint16 method; quint32 csize, usize, localOffset; };
    QByteArray m_data;
    QMap<QString, Entry> m_entries;
};

quint32 crc32(const QByteArray& data);
bool inflateRaw(const QByteArray& in, QByteArray& out, qsizetype expectedSize = -1);
