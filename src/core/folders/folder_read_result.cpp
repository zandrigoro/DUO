#include "duo/core/folders/folder_read_result.h"

namespace duo::core {

FolderReadResult FolderReadResult::items(QList<FolderItem> items)
{
    FolderReadResult result;
    result.m_items = std::move(items);
    return result;
}

FolderReadResult FolderReadResult::unavailable(UnavailableReason reason)
{
    FolderReadResult result;
    result.m_reason = reason;
    return result;
}

} // namespace duo::core
