#pragma once

#include <QString>

#include <optional>

namespace duo::core::platform {

// Identifies a file independent of its name: a volume id and a file id on that volume.
struct FileIdentity
{
    QString volumeId;
    QString fileId;
};

// File identity (survives rename and move inside one volume).
class FileIdentityProvider
{
public:
    virtual ~FileIdentityProvider() = default;

    // Empty if the file does not exist.
    virtual std::optional<FileIdentity> identity(const QString &path) = 0;
};

} // namespace duo::core::platform
