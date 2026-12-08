#include "duo/core/transfers/transfer_names.h"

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

} // namespace duo::core
