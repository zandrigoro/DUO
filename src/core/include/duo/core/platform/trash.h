#pragma once

#include <QString>

namespace duo::core::platform {

// The OS Trash (Recycle Bin).
class Trash
{
public:
    virtual ~Trash() = default;

    virtual void moveToTrash(const QString &path) = 0;
};

} // namespace duo::core::platform
