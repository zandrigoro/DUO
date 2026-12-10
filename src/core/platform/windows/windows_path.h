#pragma once

#include <QDir>
#include <QString>

#include <string>

namespace duo::core::platform {

// `path` for a Win32 call: "\\?\C:\x" (or "\\?\UNC\server\share\x"), whatever its length, so a path
// over 260 characters works, and a name is taken as it is written: without the prefix Windows reads
// "a." as "a", another file (task 028).
//
// Not the longPathAware manifest: with it the Recycle Bin refuses paths of 300 characters that it
// takes by their 8.3 form from a program without it (tried on Windows 11, report 028). Qt adds it to
// a program by itself; src/app/duo.manifest replaces Qt's.
inline std::wstring windowsPath(const QString &path)
{
    QString native = QDir::toNativeSeparators(QDir::cleanPath(path));
    const bool device = native.startsWith(QLatin1String("\\\\?\\")) || native.startsWith(QLatin1String("\\\\.\\"));
    if (!device && native.startsWith(QLatin1String("\\\\")))
        native = QLatin1String("\\\\?\\UNC\\") + native.mid(2);
    else if (!device && native.size() >= 3 && native.at(1) == QLatin1Char(':') && native.at(2) == QLatin1Char('\\'))
        native = QLatin1String("\\\\?\\") + native;
    return native.toStdWString(); // a relative path stays as it is
}

} // namespace duo::core::platform
