#include "duo/core/navigation/address_segments.h"

#include <QStringList>

namespace duo::core {

namespace {

QString nfc(const QString &text)
{
    return text.normalized(QString::NormalizationForm_C);
}

QString joinPath(const QString &folder, const QString &name)
{
    return folder.endsWith(QLatin1Char('/')) ? folder + name : folder + QLatin1Char('/') + name;
}

// Adds one segment per name of `rest` (split at '/', empty parts and "." skipped) below `root`.
void appendNames(QList<AddressSegment> &segments, QString root, const QString &rest)
{
    for (const QString &part : rest.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (part == QLatin1String("."))
            continue;
        root = joinPath(root, part);
        segments.append(AddressSegment{nfc(part), root});
    }
}

} // namespace

QList<AddressSegment> addressSegments(const QString &path, platform::PlatformOs os)
{
    QList<AddressSegment> segments;
    if (path.isEmpty())
        return segments;

    if (os == platform::PlatformOs::Windows) {
        QString clean = path;
        clean.replace(QLatin1Char('\\'), QLatin1Char('/'));
        // "C:" or "C:/...": the drive first.
        if (clean.size() >= 2 && clean[1] == QLatin1Char(':') && clean[0].isLetter()
            && (clean.size() == 2 || clean[2] == QLatin1Char('/'))) {
            const QString drive = clean.left(1).toUpper() + QLatin1Char(':');
            segments.append(AddressSegment{drive, drive + QLatin1Char('/')});
            appendNames(segments, drive + QLatin1Char('/'), clean.mid(2));
            return segments;
        }
        // "//server/share/...": the share first (the server alone is not a folder).
        if (clean.startsWith(QLatin1String("//"))) {
            const QStringList parts = clean.mid(2).split(QLatin1Char('/'), Qt::SkipEmptyParts);
            if (parts.size() < 2)
                return segments;
            const QString share = QStringLiteral("//") + parts[0] + QLatin1Char('/') + parts[1];
            segments.append(AddressSegment{
                nfc(QStringLiteral("\\\\") + parts[0] + QLatin1Char('\\') + parts[1]), share});
            appendNames(segments, share, parts.mid(2).join(QLatin1Char('/')));
            return segments;
        }
        return segments; // relative or rooted without a drive: no segments
    }

    if (!path.startsWith(QLatin1Char('/')))
        return segments;
    segments.append(AddressSegment{QStringLiteral("/"), QStringLiteral("/")});
    appendNames(segments, QStringLiteral("/"), path);
    return segments;
}

} // namespace duo::core
