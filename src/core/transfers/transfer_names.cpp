#include "duo/core/transfers/transfer_names.h"

#include "duo/core/platform/path_case.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

namespace duo::core {

namespace {

bool existsIn(const QString &folder, const QString &name)
{
    const QFileInfo info(QDir(folder).filePath(name));
    // A broken link or shortcut still takes the name (QFileInfo follows a .lnk on Windows).
    return info.exists() || info.isSymbolicLink() || info.isShortcut();
}

} // namespace

QString nameKey(const QString &name, Qt::CaseSensitivity sensitivity)
{
    const QString normalized = name.normalized(QString::NormalizationForm_C);
    return sensitivity == Qt::CaseInsensitive ? normalized.toCaseFolded() : normalized;
}

QString numberedName(const QString &name, int n, bool isFolder)
{
    const QString number = QStringLiteral(" (%1)").arg(n);
    const qsizetype dot = isFolder ? -1 : name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0) // no extension, or a name that only starts with a dot
        return name + number;
    return name.left(dot) + number + name.mid(dot);
}

QString keepBothName(const QString &folder, const QString &name, bool isFolder)
{
    for (int n = 2;; ++n) {
        const QString candidate = numberedName(name, n, isFolder);
        if (!existsIn(folder, candidate))
            return candidate;
    }
}

QString copyName(const QString &folder, const QString &name, bool isFolder)
{
    const qsizetype dot = isFolder ? -1 : name.lastIndexOf(QLatin1Char('.'));
    const QString base = dot <= 0 ? name : name.left(dot);
    static const QRegularExpression number(QStringLiteral("^(.+) \\(\\d+\\)$"));
    const QRegularExpressionMatch match = number.match(base);
    if (match.hasMatch()) {
        const QString original = match.captured(1) + name.mid(base.size());
        if (existsIn(folder, original)) // else the number is a part of the name: "Звіт (2026)"
            return keepBothName(folder, original, isFolder);
    }
    return keepBothName(folder, name, isFolder);
}

namespace {

// The root ("C:/", "/", "//server/share") and then each folder name.
QStringList folderParts(const QString &path)
{
    QString rest = QDir::cleanPath(QDir::fromNativeSeparators(path));
    QStringList parts;
    if (rest.startsWith(QLatin1String("//"))) {
        const qsizetype share = rest.indexOf(QLatin1Char('/'), 2);
        const qsizetype end = share < 0 ? -1 : rest.indexOf(QLatin1Char('/'), share + 1);
        parts << (end < 0 ? rest : rest.left(end));
        rest = end < 0 ? QString() : rest.mid(end + 1);
    } else if (rest.size() >= 2 && rest.at(1) == QLatin1Char(':')) {
        parts << rest.left(2) + QLatin1Char('/');
        rest = rest.mid(3);
    } else if (rest.startsWith(QLatin1Char('/'))) {
        parts << QStringLiteral("/");
        rest = rest.mid(1);
    }
    parts << rest.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    return parts;
}

QString lastParts(const QStringList &parts, qsizetype count)
{
    count = std::min(count, parts.size());
    QStringList tail = parts.mid(parts.size() - count);
    QString text;
    if (count == parts.size() && !tail.isEmpty()) { // from the root
        QString root = tail.takeFirst();
        if (!root.endsWith(QLatin1Char('/')) && !tail.isEmpty())
            root += QLatin1Char('/');
        text = root + tail.join(QLatin1Char('/'));
    } else {
        text = tail.join(QLatin1Char('/'));
    }
    return QDir::toNativeSeparators(text);
}

} // namespace

QString folderName(const QString &path)
{
    return lastParts(folderParts(path), 1);
}

QString driveName(const QString &path)
{
    const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
    return clean.size() >= 2 && clean.at(1) == QLatin1Char(':') ? clean.left(2) : QString();
}

std::pair<QString, QString> shortFolderNames(const QString &from, const QString &to)
{
    const QStringList a = folderParts(from);
    const QStringList b = folderParts(to);
    const Qt::CaseSensitivity cs = platform::defaultPathCaseSensitivity(to);
    qsizetype count = 1;
    for (;;) {
        const QString left = lastParts(a, count);
        const QString right = lastParts(b, count);
        if (QString::compare(left.normalized(QString::NormalizationForm_C),
                             right.normalized(QString::NormalizationForm_C), cs)
                != 0
            || (count >= a.size() && count >= b.size()))
            return {left, right};
        ++count;
    }
}

} // namespace duo::core
