#pragma once

#include <QString>

namespace duo::core::platform {

// The user's standard folders. A path is empty when the OS does not define the folder.
// The folders may not exist on disk.
struct KnownFolders
{
    QString home;
    QString desktop;
    QString documents;
    QString downloads;
};

class KnownFoldersProvider
{
public:
    virtual ~KnownFoldersProvider() = default;

    virtual KnownFolders knownFolders() = 0;
};

} // namespace duo::core::platform
