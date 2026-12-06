#pragma once

#include <QPoint>
#include <QStringList>

namespace duo::core::platform {

// Integration with the OS shell, for example the native context menu of files.
class ShellIntegration
{
public:
    virtual ~ShellIntegration() = default;

    // Shows the OS context menu for the paths at a screen position in pixels.
    virtual void showContextMenu(const QStringList &paths, QPoint screenPosition) = 0;
};

} // namespace duo::core::platform
