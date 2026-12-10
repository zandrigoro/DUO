#pragma once

#include <QString>

#include <memory>

namespace duo::core::platform {

// What came of opening one file.
enum class OpenStatus {
    Opened,    // the system took it (its own "open with" window counts too)
    NoProgram, // the system has no program for such files
    Missing,   // the file is not there
    NoAccess,
    Cancelled, // the user said no to a question of the system
    Failed,    // anything else: `detail` has the system's text
};

struct OpenResult
{
    OpenStatus status = OpenStatus::Opened;
    QString detail = {};
};

// Opens a file with the program the OS has for it. Not QDesktopServices: that belongs to Qt Gui
// and to the window's thread, and only says yes or no, never why.
class DefaultAppLauncher
{
public:
    virtual ~DefaultAppLauncher() = default;

    // `path` is absolute. May take long (a network disk, a question of the system), so it is
    // called on a worker thread; several threads may call it at once.
    virtual OpenResult openPath(const QString &path) = 0;
};

// The one of this OS.
std::unique_ptr<DefaultAppLauncher> createDefaultAppLauncher();

} // namespace duo::core::platform
