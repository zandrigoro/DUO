#pragma once

#include <QString>

#include <utility>

namespace duo::core {

// The key under which two names are the same name on a disk with `sensitivity`: NFC, and
// case-folded where case does not count ("Photo.JPG" and "photo.jpg" on Windows).
QString nameKey(const QString &name, Qt::CaseSensitivity sensitivity);

// "Keep both": the first free name "<base> (2)<.ext>", "<base> (3)<.ext>"... in `folder`.
// A file keeps its last extension at the end ("photo (2).jpg"); a folder and a name that
// only starts with a dot (".profile") get the number at the end.
QString keepBothName(const QString &folder, const QString &name, bool isFolder);

// The name of a copy next to the original (task 024): keepBothName(), but the copy of a copy
// counts on: "a (2).txt" next to "a.txt" gives "a (3).txt", not "a (2) (2).txt".
QString copyName(const QString &folder, const QString &name, bool isFolder);

// The name with number `n` ("photo.jpg", 2 -> "photo (2).jpg").
QString numberedName(const QString &name, int n, bool isFolder);

// The short "from" and "to" of a task line (020-fix-6): the last folder name of each, with
// native separators; a drive root is "C:\" (or "/"). When the two are the same, one more
// parent folder is added on each side until they differ: "A\Photos" and "B\Photos".
std::pair<QString, QString> shortFolderNames(const QString &from, const QString &to);

// The last name of `path`; a drive or the root as it is written ("C:/", "/").
QString folderName(const QString &path);
// "E:" for a path on a drive with a letter, else empty.
QString driveName(const QString &path);

} // namespace duo::core
