#pragma once

#include <QString>

namespace duo::core::platform {

// The root of the volume (drive, mounted file system, network share) that holds the existing
// `path`: "C:/", "/", "/media/usb", "//server/share/". Empty when it cannot be found.
// May take a while on a network share: call it off the UI thread.
QString volumeRootOf(const QString &path);

// True while a volume is mounted and ready at `rootPath` (as volumeRootOf gives it):
// false for a removed drive, an ejected disk, a mount point whose volume was unmounted.
// May take a while on a network share: call it off the UI thread.
bool isVolumeReady(const QString &rootPath);

} // namespace duo::core::platform
