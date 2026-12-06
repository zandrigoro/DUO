#pragma once

#include <QDateTime>
#include <QString>

#include <optional>

namespace duo::core {

// The attributes of a listed object, as the file system gives them with the listing.
// Windows: read-only, hidden, system, archive. Linux and macOS: the access permissions.
struct ItemAttributes
{
    enum class Kind : quint8 {
        Unknown, // the source does not know (shown empty)
        Windows,
        Unix,
    };
    // Windows bits, valued so that a bigger number sorts after a smaller one exactly as the
    // shown text "RHSA" does ("-" before a letter, first letter first).
    enum WindowsBit : quint16 {
        ReadOnly = 8,
        Hidden = 4,
        System = 2,
        Archive = 1,
    };

    Kind kind = Kind::Unknown;
    // Windows: WindowsBit flags. Unix: permission bits as in a mode, 0777 at most
    // (owner read = 0400 ... others execute = 0001); same order as the text "rwxrwxrwx".
    quint16 bits = 0;

    bool operator==(const ItemAttributes &) const = default;
};

// One object in a folder listing. Plain data from any folder source.
struct FolderItem
{
    QString name;
    bool isFolder = false;
    bool isHidden = false;
    bool isSymbolicLink = false;
    std::optional<qint64> size; // bytes; empty for folders or when the source does not know
    QDateTime lastModifiedUtc;  // invalid when the source does not know
    QDateTime createdUtc;       // invalid when the source or the file system does not know
    QDateTime lastAccessUtc;    // invalid when the source does not know
    ItemAttributes attributes;
};

} // namespace duo::core
