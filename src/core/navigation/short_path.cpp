#include "duo/core/navigation/short_path.h"

#include <QStringList>

namespace duo::core {

namespace {

const QString kEllipsis = QStringLiteral("…");

// `name` cut at its end, with "…", to fit `room`; empty when not even "…" fits.
QString elidedAtEnd(const QString &name, int room,
                    const std::function<int(const QString &)> &width)
{
    if (width(name) <= room)
        return name;
    for (qsizetype keep = name.size() - 1; keep > 0; --keep) {
        // Never split a surrogate pair.
        if (name.at(keep - 1).isHighSurrogate())
            continue;
        const QString candidate = name.left(keep) + kEllipsis;
        if (width(candidate) <= room)
            return candidate;
    }
    return width(kEllipsis) <= room ? kEllipsis : QString();
}

} // namespace

QString shortPath(const QString &path, int maxWidth,
                  const std::function<int(const QString &)> &width, QChar separator)
{
    QString text = path.normalized(QString::NormalizationForm_C);
    text.replace(QLatin1Char('\\'), QLatin1Char('/'));

    // The root, written with `separator`.
    QString root;
    QString rest;
    if (text.startsWith(QLatin1String("//"))) {
        // UNC: "//server/share/" is the root.
        const QStringList head = text.mid(2).split(QLatin1Char('/'));
        const QString server = head.value(0);
        const QString share = head.value(1);
        root = QString(2, separator) + server + separator;
        if (!share.isEmpty())
            root += share + separator;
        rest = head.mid(2).join(QLatin1Char('/'));
    } else if (text.size() >= 2 && text.at(1) == QLatin1Char(':') && text.at(0).isLetter()) {
        root = text.left(2) + separator;
        rest = text.mid(2);
    } else if (text.startsWith(QLatin1Char('/'))) {
        root = QString(separator);
        rest = text.mid(1);
    } else {
        rest = text;
    }
    QStringList parts = rest.split(QLatin1Char('/'), Qt::SkipEmptyParts);

    const QString full = root + parts.join(separator);
    if (width(full) <= maxWidth || parts.isEmpty())
        return full;

    // Only one name after the root: nothing to drop, the name is cut.
    if (parts.size() == 1)
        return root + elidedAtEnd(parts.first(), maxWidth - width(root), width);

    // Root, "…", and as many last folders as fit.
    const QString prefix = root + kEllipsis + separator;
    for (qsizetype keep = parts.size() - 1; keep >= 1; --keep) {
        const QString candidate = prefix + parts.mid(parts.size() - keep).join(separator);
        if (width(candidate) <= maxWidth)
            return candidate;
    }
    // Not even root…last: the last name is cut at its end.
    return prefix + elidedAtEnd(parts.last(), maxWidth - width(prefix), width);
}

} // namespace duo::core
