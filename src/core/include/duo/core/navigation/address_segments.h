#pragma once

#include "duo/core/platform/platform_os.h"

#include <QList>
#include <QString>

namespace duo::core {

// One clickable piece of the address: the shown name and the folder it leads to.
struct AddressSegment
{
    QString name; // NFC, as written on disk (a drive "C:", a share "\\server\share", "/")
    QString path; // the folder ('/' separators, as Core keeps paths): "C:/", "C:/Users", "/home"

    bool operator==(const AddressSegment &) const = default;
};

// The segments of `path` (a clean absolute folder path), from the root to the folder itself:
// - Windows: the drive first ("C:" -> "C:/"); a network share is one first segment
//   ("\\server\share" -> "//server/share"); '\' is a separator too;
// - macOS and Linux: "/" first.
// Pure string work (no disk access); `os` is an argument so every OS can be tested anywhere.
// An empty or relative path gives no segments.
QList<AddressSegment> addressSegments(const QString &path, platform::PlatformOs os);

} // namespace duo::core
