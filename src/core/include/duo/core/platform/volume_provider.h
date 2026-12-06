#pragma once

#include <QList>
#include <QString>

#include <optional>

namespace duo::core::platform {

// One drive or mounted volume. Sizes are empty when the volume is not ready.
struct VolumeInfo
{
    QString rootPath;
    QString label;
    QString fileSystem;
    QString device;
    bool isReady = false;
    bool isReadOnly = false;
    std::optional<qint64> totalBytes;
    std::optional<qint64> freeBytes; // available to the current user
};

// List of drives and mounted volumes.
class VolumeProvider
{
public:
    virtual ~VolumeProvider() = default;

    virtual QList<VolumeInfo> volumes() = 0;
};

} // namespace duo::core::platform
