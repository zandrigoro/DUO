#pragma once

#include "duo/core/folders/folder_item.h"
#include "duo/core/model/target_availability.h"

#include <QList>

#include <optional>

namespace duo::core {

// Result of reading a folder source: the items, or "unavailable" with a reason.
// A missing folder is a result, not an exception.
class FolderReadResult
{
public:
    FolderReadResult() = default; // available, no items

    static FolderReadResult items(QList<FolderItem> items);
    static FolderReadResult unavailable(UnavailableReason reason);

    bool isAvailable() const { return !m_reason.has_value(); }
    std::optional<UnavailableReason> reason() const { return m_reason; }
    const QList<FolderItem> &itemList() const { return m_items; }

private:
    QList<FolderItem> m_items;
    std::optional<UnavailableReason> m_reason;
};

} // namespace duo::core
