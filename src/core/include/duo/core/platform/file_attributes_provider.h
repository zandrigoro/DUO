#pragma once

#include <QFileDevice>
#include <QString>

#include <optional>

namespace duo::core::platform {

// File attributes. isSystem and isArchive are Windows attributes (always false elsewhere);
// unixPermissions is set on Linux and macOS only.
struct FileAttributes
{
    bool isDirectory = false;
    bool isHidden = false;
    bool isReadOnly = false;
    bool isSymbolicLink = false; // a symbolic link, or a junction on Windows
    bool isSystem = false;
    bool isArchive = false;
    std::optional<QFileDevice::Permissions> unixPermissions;
};

// Reads file attributes.
class FileAttributesProvider
{
public:
    virtual ~FileAttributesProvider() = default;

    // Empty if nothing exists at the path (a broken symbolic link still exists).
    virtual std::optional<FileAttributes> attributes(const QString &path) = 0;
};

} // namespace duo::core::platform
