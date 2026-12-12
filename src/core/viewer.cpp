#include "duo/core/viewer.h"

#include <QDirListing>
#include <QFile>
#include <QStringConverter>

namespace duo::core {

Encoding detectEncoding(QByteArrayView sample)
{
    if (sample.startsWith("\xff\xfe"))
        return Encoding::Utf16LE;
    if (sample.startsWith("\xfe\xff"))
        return Encoding::Utf16BE;
    // A sample can end in the middle of a multibyte character.
    QStringDecoder utf8(QStringConverter::Utf8);
    static_cast<void>(QString(utf8(sample)));
    if (sample.startsWith("\xef\xbb\xbf") || !utf8.hasError())
        return Encoding::Utf8;
    return Encoding::System;
}

PreviewKind previewKind(const QString &suffix, QByteArrayView sample)
{
    const QString ext = suffix.toLower();
    static const auto pictures = QStringLiteral("jpg jpeg png gif webp bmp svg ico").split(u' ');
    static const auto texts = QStringLiteral("txt md log csv tsv json xml ini yaml yml c cpp h hpp py js ts css html rs java sh").split(u' ');
    if (pictures.contains(ext))
        return PreviewKind::Picture;
    if (texts.contains(ext) || sample.startsWith("\xff\xfe") || sample.startsWith("\xfe\xff")
        || sample.startsWith("\xef\xbb\xbf"))
        return PreviewKind::Text;
    if (sample.isEmpty() || sample.startsWith("%PDF-"))
        return PreviewKind::Card;
    for (unsigned char ch : sample) {
        if (ch < 32 && ch != '\n' && ch != '\r' && ch != '\t' && ch != '\f')
            return PreviewKind::Card;
    }
    return PreviewKind::Text;
}

QString decodeText(QByteArrayView bytes, Encoding encoding)
{
    if (encoding == Encoding::Windows1251) {
        // Qt builds without ICU do not have a Windows-1251 decoder.
        constexpr auto special = u"ЂЃ‚ѓ„…†‡€‰Љ‹ЊЌЋЏђ‘’“”•–—�™љ›њќћџ"
                                 u"\u00a0ЎўЈ¤Ґ¦§Ё©Є«¬\u00ad®Ї°±Ііґµ¶·ё№є»јЅѕї";
        QString result;
        result.reserve(bytes.size());
        for (unsigned char ch : bytes)
            result += QChar(ch < 128 ? char16_t(ch) : ch < 192 ? special[ch - 128] : char16_t(0x410 + ch - 192));
        return result;
    }
    auto codec = QStringConverter::Utf8;
    if (encoding == Encoding::Utf16LE)
        codec = QStringConverter::Utf16LE;
    else if (encoding == Encoding::Utf16BE)
        codec = QStringConverter::Utf16BE;
    else if (encoding == Encoding::System)
        codec = QStringConverter::System;
    QStringDecoder decoder(codec, QStringConverter::Flag::Stateless);
    return decoder(bytes);
}

std::optional<FolderTotals> countFolder(const QString &path, const std::atomic_bool &cancel)
{
    using Flag = QDirListing::IteratorFlag;
    FolderTotals totals;
    for (const auto &entry : QDirListing(path, Flag::Recursive | Flag::IncludeHidden)) {
        if (cancel)
            return {};
        if (entry.isDir())
            ++totals.folders;
        else {
            ++totals.files;
            totals.bytes += entry.size();
        }
    }
    if (cancel)
        return {};
    return totals;
}

namespace {

int unit(Encoding encoding)
{
    return encoding == Encoding::Utf16LE || encoding == Encoding::Utf16BE ? 2 : 1;
}

// Return the byte just past LF. UTF-16 matches only aligned code units.
qsizetype nextLine(QByteArrayView data, qsizetype start, Encoding encoding)
{
    if (unit(encoding) == 1)
        return data.indexOf('\n', start) + 1;
    const int low = encoding == Encoding::Utf16BE ? 1 : 0;
    for (auto i = start; i + 1 < data.size(); i += 2) {
        if (data[i + low] == '\n' && data[i + 1 - low] == 0)
            return i + 2;
    }
    return 0;
}

} // namespace

void TextIndex::scan(const std::atomic_bool &cancel)
{
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const qint64 size = file.size();
    qint64 completed = 0;
    qint64 last = 0;
    while (!cancel && file.pos() < size) {
        const qint64 base = file.pos();
        const QByteArray data = file.read(qMin<qint64>(size - base, 256 * 1024));
        if (data.isEmpty())
            break;
        qsizetype pos = 0;
        while ((pos = nextLine(data, pos, m_encoding)) != 0) {
            last = base + pos;
            if (++completed % m_stride != 0)
                continue;
            QMutexLocker lock(&m_lock);
            m_offsets.append(last);
            // Keep at most 512 KiB of offsets even for billions of short lines.
            if (m_offsets.size() == 65536) {
                for (int i = 1; i < 32768; ++i)
                    m_offsets[i] = m_offsets[2 * i];
                m_offsets.resize(32768);
                m_stride *= 2;
            }
        }
        QMutexLocker lock(&m_lock);
        m_lines = completed + (last < size);
    }
}

qint64 TextIndex::lines() const
{
    QMutexLocker lock(&m_lock);
    return m_lines;
}

qsizetype TextIndex::checkpoints() const
{
    QMutexLocker lock(&m_lock);
    return m_offsets.size();
}

QStringList TextIndex::page(qint64 first, int count, const std::atomic_bool &cancel) const
{
    QFile file(m_path);
    if (first < 0 || !file.open(QIODevice::ReadOnly))
        return {};
    qint64 offset;
    {
        QMutexLocker lock(&m_lock);
        if (first / m_stride >= m_offsets.size())
            return {};
        offset = m_offsets[first / m_stride];
        first %= m_stride;
    }
    if (!file.seek(offset))
        return {};
    QStringList result;
    QByteArray line;
    constexpr qsizetype limit = 65536;
    qsizetype used = 0;
    while (!cancel && result.size() < count && used < 512 * 1024) {
        const QByteArray data = file.read(65536);
        if (data.isEmpty()) {
            if (!line.isEmpty())
                result << decodeText(line, m_encoding);
            break;
        }
        qsizetype start = 0;
        while (start < data.size() && result.size() < count) {
            const auto end = nextLine(data, start, m_encoding);
            if (first == 0) {
                const auto length = (end ? end - unit(m_encoding) : data.size()) - start;
                line.append(data.constData() + start, qMin(length, limit - line.size()));
                if (line.size() == limit && !end) {
                    result << decodeText(line, m_encoding) + QChar(0x2026);
                    return result;
                }
                if (end) {
                    QString text = decodeText(line, m_encoding);
                    if (text.endsWith(u'\r'))
                        text.chop(1);
                    result << text;
                    used += line.size();
                    line.clear();
                }
            } else if (end) {
                --first;
            }
            if (!end)
                break;
            start = end;
        }
    }
    return result;
}

} // namespace duo::core
