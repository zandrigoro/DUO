#include "duo/core/transfers/transfer_names.h"

#include "duo/core/platform/path_case.h"
#include "duo/core/platform/platform_os.h"

#include <QDir>
#include <QFileInfo>

namespace duo::core {

namespace {

constexpr int kMaxNameLength = 255;

bool existsIn(const QString &folder, const QString &name)
{
    const QFileInfo info(QDir(folder).filePath(name));
    // A broken link or shortcut still takes the name (QFileInfo follows a .lnk on Windows).
    return info.exists() || info.isSymbolicLink() || info.isShortcut();
}

bool isWindowsReserved(const QString &name)
{
    // The part before the first dot counts: "con.txt" is reserved too.
    const QString base = name.section(QLatin1Char('.'), 0, 0).trimmed().toUpper();
    static const QStringList reserved{QStringLiteral("CON"), QStringLiteral("PRN"),
                                      QStringLiteral("AUX"), QStringLiteral("NUL")};
    if (reserved.contains(base))
        return true;
    if (base.size() == 4 && (base.startsWith(QLatin1String("COM")) || base.startsWith(QLatin1String("LPT")))
        && base[3] >= QLatin1Char('1') && base[3] <= QLatin1Char('9'))
        return true;
    return name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' '));
}

} // namespace

NameProblem checkNewName(const QString &folder, const QString &name)
{
    if (name.isEmpty())
        return NameProblem::Empty;
    const bool windows = platform::currentOs() == platform::PlatformOs::Windows;
    for (const QChar c : name) {
        if (c == QLatin1Char('/') || c == QChar(0))
            return NameProblem::InvalidCharacters;
        if (windows
            && (c.unicode() < 32 || QStringLiteral("\\:*?\"<>|").contains(c)))
            return NameProblem::InvalidCharacters;
    }
    if (name == QLatin1String(".") || name == QLatin1String(".."))
        return NameProblem::ReservedName;
    if (windows && isWindowsReserved(name))
        return NameProblem::ReservedName;
    if (name.size() > kMaxNameLength)
        return NameProblem::TooLong;
    if (existsIn(folder, name))
        return NameProblem::Exists;
    return NameProblem::None;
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
