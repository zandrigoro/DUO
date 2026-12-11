#pragma once

#include "duo/core/list/file_list_model.h"
#include "duo/core/model/view_state.h"

#include <QList>

namespace duo::core {

// The columns a tab shows by default: Name, Ext, Size, Modified.
bool isDefaultFileListColumn(FileListColumn column);

// The tab's column layout made complete: every known column once, in the tab's order, with its
// visibility and width (0 = not set, the view's default). Name is always first and visible;
// Folder (search results, task 035) is always second and not visible here.
// Unknown or repeated ids are dropped; columns the tab does not mention are added at the end
// with their default visibility. An empty list gives the default layout.
// Two layouts with the same meaning give the same result, so the result can be compared to
// see whether a change is real.
QList<ColumnState> completeFileListColumns(const QList<ColumnState> &stored);

// Position of the column in a complete layout; -1 if not there.
int fileListColumnPosition(const QList<ColumnState> &columns, FileListColumn column);

} // namespace duo::core
