#pragma once

#include <QDateTime>
#include <QString>

#include <optional>

namespace duo::core {

// One object in a folder listing. Plain data from any folder source.
struct FolderItem
{
    QString name;
    bool isFolder = false;
    bool isHidden = false;
    bool isSymbolicLink = false;
    std::optional<qint64> size; // bytes; empty for folders or when the source does not know
    QDateTime lastModifiedUtc;  // invalid when the source does not know
};

} // namespace duo::core
