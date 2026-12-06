#pragma once

#include <QString>

namespace duo::core::platform {

// State of a file in a synced cloud folder.
enum class CloudFileState {
    NotInCloud,
    OnlineOnly,
    AvailableLocally,
    AlwaysKeptLocally,
    Syncing,
    Unknown,
};

// Cloud file state (OneDrive, iCloud, Dropbox and similar placeholders).
class CloudFileStateProvider
{
public:
    virtual ~CloudFileStateProvider() = default;

    virtual CloudFileState state(const QString &path) = 0;
};

} // namespace duo::core::platform
