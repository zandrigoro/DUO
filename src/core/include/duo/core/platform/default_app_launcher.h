#pragma once

#include <QString>
#include <QUrl>

namespace duo::core::platform {

// Opens a file, folder or URL with the application the OS has for it.
class DefaultAppLauncher
{
public:
    virtual ~DefaultAppLauncher() = default;

    virtual void openPath(const QString &path) = 0;
    virtual void openUrl(const QUrl &url) = 0;
};

} // namespace duo::core::platform
