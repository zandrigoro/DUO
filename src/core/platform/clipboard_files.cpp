#include "duo/core/platform/clipboard_files.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QUrl>
#include <QtEndian>

#include <vector>

namespace duo::core::platform {

namespace {

// Qt's name for the registered Windows clipboard format "Preferred DropEffect".
const QString kDropEffect = QStringLiteral("application/x-qt-windows-mime;value=\"Preferred DropEffect\"");
constexpr quint32 kDropEffectCopy = 1;
constexpr quint32 kDropEffectMove = 2;

const QString kGnomeFiles = QStringLiteral("x-special/gnome-copied-files");
const QString kKdeCut = QStringLiteral("application/x-kde-cutselection");
const QString kDuoCut = QStringLiteral("application/x-duo-cutselection");

// What DUO put on the clipboard itself: 100,000 URLs would take too long to read again (task 029).
class OwnFiles : public QMimeData
{
public:
    explicit OwnFiles(const ClipboardFiles &own) : files(own) {}
    const ClipboardFiles files;
};

bool saysCut(const QMimeData &data, PlatformOs os)
{
    switch (os) {
    case PlatformOs::Windows: {
        // A DWORD; the memory block may be longer. Explorer says 5 (copy or link) for a copy.
        const QByteArray effect = data.data(kDropEffect);
        if (effect.size() < qsizetype(sizeof(quint32)))
            return false;
        const quint32 value = qFromLittleEndian<quint32>(effect.constData());
        return (value & kDropEffectMove) && !(value & kDropEffectCopy);
    }
    case PlatformOs::Linux:
        return data.data(kKdeCut).startsWith('1')
               || data.data(kGnomeFiles).split('\n').constFirst().trimmed() == "cut";
    case PlatformOs::MacOS:
        return data.data(kDuoCut).startsWith('1');
    }
    return false;
}

QList<QUrl> urlsOf(const QMimeData &data, PlatformOs os)
{
    QList<QUrl> urls = data.urls();
    if (urls.isEmpty() && os == PlatformOs::Linux) {
        const QList<QByteArray> lines = data.data(kGnomeFiles).split('\n');
        for (const QByteArray &line : lines.mid(1)) // the first one is "copy" or "cut"
            urls << QUrl::fromEncoded(line.trimmed());
    }
    return urls;
}

// Takes the paths one by one: clean, each once, no drives.
class Reader
{
public:
    void reserve(qsizetype count)
    {
        files.paths.reserve(count);
        grow(count);
    }

    void add(QString path)
    {
        // Most are files of one folder: then only the name is new (100,000 of them, task 029).
        const QStringView name = QStringView(path).sliced(path.lastIndexOf(QLatin1Char('/')) + 1);
        const bool sameFolder = !m_folder.isEmpty() && path.size() == m_folder.size() + name.size()
                                && path.startsWith(m_folder);
        if (!sameFolder || name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..")) {
            path = QDir::cleanPath(path); // Finder ends a folder with "/"
            // A drive or the root has no name to copy it under.
            if (!QDir::isAbsolutePath(path) || QFileInfo(path).fileName().isEmpty())
                return;
            m_folder = path.left(path.lastIndexOf(QLatin1Char('/')) + 1);
        }
        if (2 * (files.paths.size() + 1) > qsizetype(m_slots.size()))
            grow(2 * files.paths.size() + 1);
        if (qsizetype *slot = slotOf(path); *slot == 0) {
            files.paths << std::move(path);
            *slot = files.paths.size();
        }
    }

    ClipboardFiles files;

private:
    // Each path once, without a set of strings: the slots keep where a path is in the list, plus 1
    // (task 031: 100,000 names of another program, read on the window's thread).
    qsizetype *slotOf(const QString &path)
    {
        const size_t mask = m_slots.size() - 1;
        for (size_t at = qHash(path) & mask;; at = (at + 1) & mask) {
            qsizetype &slot = m_slots[at];
            if (slot == 0 || files.paths.at(slot - 1) == path)
                return &slot;
        }
    }

    void grow(qsizetype count)
    {
        size_t size = 16;
        while (size < size_t(2 * count))
            size *= 2;
        if (size <= m_slots.size())
            return;
        m_slots.assign(size, 0);
        for (qsizetype i = 0; i < files.paths.size(); ++i)
            *slotOf(files.paths.at(i)) = i + 1;
    }

    std::vector<qsizetype> m_slots;
    QString m_folder; // of the last path that was taken, with "/" at the end
};

// A DROPFILES block: where the names begin (DWORD), a point, a flag, whether they are UTF-16 (DWORD);
// then the names, each with a zero after it, and one more zero. -1: it is not one.
qsizetype namesBegin(const QByteArray &block)
{
    constexpr qsizetype kHeader = 20;
    constexpr qsizetype kIsWide = 16;
    if (block.size() < kHeader || qFromLittleEndian<quint32>(block.constData() + kIsWide) == 0)
        return -1; // the old 8-bit names are left to Qt
    const qsizetype begin = qFromLittleEndian<quint32>(block.constData());
    return begin < kHeader || begin > block.size() ? -1 : begin;
}

bool readWindowsList(const QByteArray &block, Reader &reader)
{
    const qsizetype begin = namesBegin(block);
    if (begin < 0)
        return false;
    QString names((block.size() - begin) / 2, Qt::Uninitialized);
    qFromLittleEndian<char16_t>(block.constData() + begin, names.size(), names.data());
    // Plain loops over the letters, not replace() and count(): 100,000 long paths (task 031).
    char16_t *letters = reinterpret_cast<char16_t *>(names.data());
    const qsizetype size = names.size();
    for (qsizetype i = 0; i < size; ++i)
        letters[i] = letters[i] == u'\\' ? u'/' : letters[i];
    qsizetype zeros = 0;
    for (qsizetype i = 0; i < size; ++i)
        zeros += letters[i] == 0;
    reader.reserve(zeros);
    for (qsizetype at = 0; at < names.size();) {
        const qsizetype zero = names.indexOf(QChar(u'\0'), at);
        const qsizetype end = zero < 0 ? names.size() : zero;
        if (end == at)
            break;
        reader.add(names.mid(at, end - at));
        at = end + 1;
    }
    return true;
}

} // namespace

std::unique_ptr<QMimeData> makeClipboardFiles(const ClipboardFiles &files, PlatformOs os)
{
    auto data = std::make_unique<OwnFiles>(files);
    QList<QUrl> urls;
    for (const QString &path : files.paths)
        urls << QUrl::fromLocalFile(path);
    data->setUrls(urls);
    switch (os) {
    case PlatformOs::Windows: {
        QByteArray effect(sizeof(quint32), '\0');
        qToLittleEndian(files.cut ? kDropEffectMove : kDropEffectCopy, effect.data());
        data->setData(kDropEffect, effect);
        break;
    }
    case PlatformOs::Linux: {
        QByteArray gnome = files.cut ? "cut" : "copy";
        for (const QUrl &url : std::as_const(urls))
            gnome += '\n' + url.toEncoded();
        data->setData(kGnomeFiles, gnome);
        data->setData(kKdeCut, files.cut ? "1" : "0");
        break;
    }
    case PlatformOs::MacOS:
        if (files.cut)
            data->setData(kDuoCut, "1");
        break;
    }
    return data;
}

std::unique_ptr<QMimeData> makeDraggedFiles(const ClipboardFiles &files, PlatformOs os)
{
    std::unique_ptr<QMimeData> data = makeClipboardFiles(files, os);
    data->removeFormat(kDropEffect);
    return data;
}

QStringList foldersOf(const ClipboardFiles &files)
{
    QStringList folders;
    QSet<QStringView> known;
    QStringView last;
    for (const QString &path : files.paths) {
        const QStringView from = QStringView(path).first(path.lastIndexOf(QLatin1Char('/')) + 1);
        if (from == last)
            continue;
        last = from;
        if (known.contains(from))
            continue;
        known.insert(from);
        folders << QDir::cleanPath(from.toString());
        if (files.folders)
            break; // all of them are in one
    }
    return folders;
}

ClipboardFiles readClipboardFiles(const QMimeData &data, PlatformOs os)
{
    if (const auto *own = dynamic_cast<const OwnFiles *>(&data))
        return own->files;
    Reader reader;
    if (os != PlatformOs::Windows || !readWindowsList(data.data(QLatin1String(kWindowsFileList)), reader)) {
        const QList<QUrl> urls = urlsOf(data, os);
        reader.reserve(urls.size());
        for (const QUrl &url : urls) {
            if (url.isLocalFile())
                reader.add(url.toLocalFile());
        }
    }
    ClipboardFiles files = std::move(reader.files);
    files.cut = !files.isEmpty() && saysCut(data, os);
    return files;
}

std::optional<ClipboardBytes> clipboardBytes(const QMimeData &data, PlatformOs os)
{
    if (os != PlatformOs::Windows || dynamic_cast<const OwnFiles *>(&data))
        return std::nullopt;
    ClipboardBytes bytes{data.data(QLatin1String(kWindowsFileList)), false};
    if (namesBegin(bytes.windowsList) < 0)
        return std::nullopt;
    bytes.cut = saysCut(data, os);
    return bytes;
}

ClipboardFiles readClipboardBytes(const ClipboardBytes &bytes)
{
    Reader reader;
    readWindowsList(bytes.windowsList, reader);
    ClipboardFiles files = std::move(reader.files);
    files.cut = !files.isEmpty() && bytes.cut;
    return files;
}

QString quotedPath(const QString &path, PlatformOs os)
{
    QString inside = path;
    if (os != PlatformOs::Windows) {
        // A Unix shell reads these signs inside the quotes too. Windows has no '"' in names.
        static const QString kSpecial = QStringLiteral("\\\"$`");
        for (qsizetype i = inside.size() - 1; i >= 0; --i) {
            if (kSpecial.contains(inside.at(i)))
                inside.insert(i, QLatin1Char('\\'));
        }
    }
    return QLatin1Char('"') + inside + QLatin1Char('"');
}

} // namespace duo::core::platform
