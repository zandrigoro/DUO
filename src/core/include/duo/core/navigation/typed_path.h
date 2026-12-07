#pragma once

#include <QString>

namespace duo::core {

// Turns what the user typed into the address field into a clean absolute path ('/'
// separators, "." and ".." resolved), without touching the disk:
// - spaces around it and one pair of surrounding quotes ("..." or '...') are removed;
// - '\' and '/' are both separators;
// - "~" alone or at the start ("~/Music") is the home folder;
// - "C:" alone is the root of that drive; a path starting with one separator ("\Temp") is
//   on the drive of the current folder when the current folder has a drive letter;
// - other relative paths are taken from `currentFolder`.
// Environment variables (%TEMP%, $HOME) are not expanded: Qt has no function for that.
// Returns an empty string for empty input, or for a relative path without a current folder.
QString resolveTypedPath(const QString &text, const QString &currentFolder, const QString &home);

} // namespace duo::core
