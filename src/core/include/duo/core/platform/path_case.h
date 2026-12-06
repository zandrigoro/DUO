#pragma once

#include <QString>

namespace duo::core::platform {

// Case sensitivity of a path by the OS default: insensitive on Windows and macOS,
// sensitive on Linux. Asking the disk (case-sensitive APFS, per-folder NTFS rule,
// case-insensitive mounts on Linux) is a later task; the signature takes the path for that.
Qt::CaseSensitivity defaultPathCaseSensitivity(const QString &path);

} // namespace duo::core::platform
