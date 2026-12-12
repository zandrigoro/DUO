#pragma once

#include <QMutex>
#include <QStringList>
#include <atomic>
#include <optional>

namespace duo::core {

enum class PreviewKind { Picture, Text, Card };
enum class Encoding { Utf8, Utf16LE, Utf16BE, System, Windows1251 };
PreviewKind previewKind(const QString &suffix, QByteArrayView sample);
Encoding detectEncoding(QByteArrayView sample);
QString decodeText(QByteArrayView bytes, Encoding encoding);

struct FolderTotals
{
    qint64 files = 0;
    qint64 folders = 0;
    qint64 bytes = 0;
};

std::optional<FolderTotals> countFolder(const QString &path, const std::atomic_bool &cancel);

// One writer indexes in the background. Readers use their own file handles and can
// already page through the indexed prefix. The first page needs no index at all.
class TextIndex
{
public:
    TextIndex(const QString &path, Encoding encoding) : m_path(path), m_encoding(encoding) {}
    void scan(const std::atomic_bool &cancel);
    QStringList page(qint64 first, int count, const std::atomic_bool &cancel) const;
    qint64 lines() const;
    qsizetype checkpoints() const;

private:
    QString m_path;
    Encoding m_encoding;
    mutable QMutex m_lock;
    QList<qint64> m_offsets{0};
    qint64 m_stride = 256;
    qint64 m_lines = 0;
};

} // namespace duo::core
