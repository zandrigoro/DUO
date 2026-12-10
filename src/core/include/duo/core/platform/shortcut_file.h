#pragma once

#include <QDateTime>
#include <QString>

#include <optional>

namespace duo::core::platform {

// A Windows shortcut (".lnk") as the ordinary file it is.
struct ShortcutFile
{
    qint64 size = 0;
    QDateTime modifiedUtc;
};

// Empty when `path` is none, and always on Linux and macOS. It is not opened: QFileInfo reads a
// shortcut to tell about its target, which would download one that is only in the cloud (task 029).
std::optional<ShortcutFile> shortcutFile(const QString &path);

} // namespace duo::core::platform
