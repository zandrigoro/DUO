#include "duo/core/navigation/typed_path.h"

#include <QDir>

namespace duo::core {

namespace {

// "C:" (any letter case).
bool isDrive(QStringView text)
{
    return text.size() == 2 && text[0].isLetter() && text[0].unicode() < 128
           && text[1] == QLatin1Char(':');
}

bool startsWithDrive(QStringView path)
{
    return path.size() >= 2 && isDrive(path.left(2));
}

} // namespace

QString resolveTypedPath(const QString &text, const QString &currentFolder, const QString &home)
{
    QString path = text.trimmed();
    if (path.size() >= 2) {
        const QChar first = path.front();
        if ((first == QLatin1Char('"') || first == QLatin1Char('\'')) && path.back() == first)
            path = path.mid(1, path.size() - 2).trimmed();
    }
    if (path.isEmpty())
        return {};
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));

    if (path == QLatin1String("~") || path.startsWith(QLatin1String("~/"))) {
        QString base = home;
        base.replace(QLatin1Char('\\'), QLatin1Char('/'));
        path = base + path.mid(1);
    }

    QString current = currentFolder;
    current.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (isDrive(path)) {
        path += QLatin1Char('/');
    } else if (path.startsWith(QLatin1Char('/')) && !path.startsWith(QLatin1String("//"))
               && startsWithDrive(current)) {
        path = current.left(2) + path; // the root of the current folder's drive
    }

    // Drive paths count as absolute on every host, so the result does not depend on it.
    const bool absolute = path.startsWith(QLatin1Char('/'))
                          || (startsWithDrive(path) && path.size() >= 3
                              && path[2] == QLatin1Char('/'));
    if (!absolute) {
        if (current.isEmpty())
            return {};
        path = current + QLatin1Char('/') + path;
    }

    QString clean = QDir::cleanPath(path);
    // QDir::cleanPath knows drives only on Windows; elsewhere it gives "C:" for "C:/".
    if (isDrive(clean))
        clean += QLatin1Char('/');
    return clean;
}

} // namespace duo::core
