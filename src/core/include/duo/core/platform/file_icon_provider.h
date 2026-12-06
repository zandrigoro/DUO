#pragma once

#include <QByteArray>
#include <QString>

namespace duo::core::platform {

// File and folder icons as the OS shows them. Core has no image types (Qt Core only),
// so the icon is PNG bytes; the window turns them into an image.
class FileIconProvider
{
public:
    virtual ~FileIconProvider() = default;

    // Empty when the OS has no icon for the path.
    virtual QByteArray iconPng(const QString &path, int sizePx) = 0;
};

} // namespace duo::core::platform
