#pragma once

#include "duo/core/platform/transfer_file_system.h"

#include <QChar>
#include <QString>

namespace duo::core {

// Why a file or folder cannot get a name (task 022). The app words it.
enum class NameProblem {
    None,
    Empty,         // nothing, or only spaces
    BadCharacter,  // NameCheck::character is not allowed on this disk
    Reserved,      // Windows keeps it for devices (CON, NUL, COM1...), or it is "." or ".."
    EndsWithDotOrSpace, // Windows would drop it silently
    TooLong,       // more than 255 characters; on Linux more than 255 bytes of UTF-8
    Taken,         // another object in the folder has it
    PathSeparator, // "/" or "\\" in the name of a new file: no folders are made from there (task 034)
};

struct NameCheck
{
    NameProblem problem = NameProblem::None;
    QChar character = {}; // BadCharacter

    bool ok() const { return problem == NameProblem::None; }
    bool operator==(const NameCheck &) const = default;
};

// The name itself against the rules of a disk; does not touch the disk (never gives Taken).
NameCheck checkItemName(const QString &name, platform::NameRules rules);

// A disk with `rules` takes the name of an object that exists somewhere. Unlike a typed name, it
// may be only spaces on Linux and macOS.
bool isNameAllowed(const QString &name, platform::NameRules rules);

} // namespace duo::core
