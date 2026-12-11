#pragma once

namespace duo::core {

// The columns of the table view (the model's column numbers). Which of them are shown, in
// which order and how wide, is the tab's ViewState::columns (see file_list_columns.h).
enum class FileListColumn {
    Name = 0,
    Ext,
    Size,
    Modified,
    Created,
    Accessed,
    Attributes,
    // Search results (task 035): the folder of the item, relative to the folder the search
    // started in. Shown only with search results, right after Name.
    Folder,
};
inline constexpr int kFileListColumnCount = 8;

} // namespace duo::core
