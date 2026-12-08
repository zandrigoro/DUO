#pragma once

// Small helpers shared by the Core tests.

#include "duo/core/platform/platform_os.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QString>

namespace duo::tests {

inline bool isWindows()
{
    return core::platform::currentOs() == core::platform::PlatformOs::Windows;
}

inline bool isMacOS()
{
    return core::platform::currentOs() == core::platform::PlatformOs::MacOS;
}

inline bool isLinux()
{
    return core::platform::currentOs() == core::platform::PlatformOs::Linux;
}

inline bool runWindowsCommand(const QStringList &arguments)
{
    QProcess process;
    process.start(QStringLiteral("cmd.exe"), QStringList{QStringLiteral("/c")} + arguments);
    return process.waitForFinished(10000) && process.exitStatus() == QProcess::NormalExit
           && process.exitCode() == 0;
}

// Creates a symbolic link at `link` pointing to `target` (which may not exist).
// On Windows: a directory symbolic link (needs Developer Mode or admin rights; CI runners
// have them). Returns false when the OS does not let us create it.
inline bool makeSymbolicLink(const QString &target, const QString &link, bool directory = true)
{
    if (isWindows()) {
        QStringList args{QStringLiteral("mklink")};
        if (directory)
            args << QStringLiteral("/D");
        args << QDir::toNativeSeparators(link) << QDir::toNativeSeparators(target);
        return runWindowsCommand(args) && QFileInfo(link).isSymbolicLink();
    }
    return QFile::link(target, link);
}

// Windows only: creates a shell shortcut file (.lnk) at `shortcut` that opens `target`.
// QFile::link makes a real shortcut on Windows (through the shell's IShellLink).
inline bool makeWindowsShortcut(const QString &target, const QString &shortcut)
{
    return isWindows() && QFile::link(target, shortcut) && QFileInfo(shortcut).isShortcut();
}

} // namespace duo::tests
