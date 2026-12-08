#pragma once

#include <QString>

#include <utility>

namespace duo::core {

// What is wrong with a name typed for "Other name…" (task 020).
enum class NameProblem {
    None,
    Empty,
    InvalidCharacters, // "/" anywhere; on Windows also \ : * ? " < > | and control characters
    ReservedName,      // "." or ".."; on Windows CON, PRN, AUX, NUL, COM1-9, LPT1-9, or a
                       // name ending in a dot or a space
    TooLong,           // more than 255 characters
    Exists,            // an object with that name is in the folder
};

// Checks `name` as a new name in the existing folder `folder`.
NameProblem checkNewName(const QString &folder, const QString &name);

// "Keep both": the first free name "<base> (2)<.ext>", "<base> (3)<.ext>"... in `folder`.
// A file keeps its last extension at the end ("photo (2).jpg"); a folder and a name that
// only starts with a dot (".profile") get the number at the end.
QString keepBothName(const QString &folder, const QString &name, bool isFolder);

// The name with number `n` ("photo.jpg", 2 -> "photo (2).jpg").
QString numberedName(const QString &name, int n, bool isFolder);

// The short "from" and "to" of a task line (020-fix-6): the last folder name of each, with
// native separators; a drive root is "C:\" (or "/"). When the two are the same, one more
// parent folder is added on each side until they differ: "A\Photos" and "B\Photos".
std::pair<QString, QString> shortFolderNames(const QString &from, const QString &to);

} // namespace duo::core
