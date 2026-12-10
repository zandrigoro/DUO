#include "duo/core/platform/clipboard_files.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QUrl>
#include <QtEndian>

namespace duo::core::platform {

namespace {

// Qt's name for the registered Windows clipboard format "Preferred DropEffect".
const QString kDropEffect = QStringLiteral("application/x-qt-windows-mime;value=\"Preferred DropEffect\"");
constexpr quint32 kDropEffectCopy = 1;
constexpr quint32 kDropEffectMove = 2;

const QString kGnomeFiles = QStringLiteral("x-special/gnome-copied-files");
const QString kKdeCut = QStringLiteral("application/x-kde-cutselection");
const QString kDuoCut = QStringLiteral("application/x-duo-cutselection");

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

} // namespace

std::unique_ptr<QMimeData> makeClipboardFiles(const ClipboardFiles &files, PlatformOs os)
{
    auto data = std::make_unique<QMimeData>();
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

ClipboardFiles readClipboardFiles(const QMimeData &data, PlatformOs os)
{
    ClipboardFiles files;
    QSet<QString> seen;
    const QList<QUrl> urls = urlsOf(data, os);
    for (const QUrl &url : urls) {
        if (!url.isLocalFile())
            continue;
        const QString path = QDir::cleanPath(url.toLocalFile()); // Finder ends a folder with "/"
        // A drive or the root has no name to copy it under.
        if (!QDir::isAbsolutePath(path) || QFileInfo(path).fileName().isEmpty() || seen.contains(path))
            continue;
        seen.insert(path);
        files.paths << path;
    }
    files.cut = !files.isEmpty() && saysCut(data, os);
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
