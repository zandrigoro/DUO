#include "duo/core/list/file_list_columns.h"

#include <array>

namespace duo::core {

bool isDefaultFileListColumn(FileListColumn column)
{
    switch (column) {
    case FileListColumn::Name:
    case FileListColumn::Ext:
    case FileListColumn::Size:
    case FileListColumn::Modified:
        return true;
    case FileListColumn::Created:
    case FileListColumn::Accessed:
    case FileListColumn::Attributes:
        break;
    }
    return false;
}

QList<ColumnState> completeFileListColumns(const QList<ColumnState> &stored)
{
    QList<ColumnState> columns;
    columns.reserve(kFileListColumnCount);
    std::array<bool, kFileListColumnCount> seen{};
    const QString nameId = fileListColumnId(FileListColumn::Name);

    // Name first, with its stored width.
    ColumnState name{nameId, 0, true};
    for (const ColumnState &state : stored) {
        if (state.id == nameId) {
            name.width = qMax(0, state.width);
            break;
        }
    }
    columns.append(name);
    seen[static_cast<std::size_t>(FileListColumn::Name)] = true;

    for (const ColumnState &state : stored) {
        const std::optional<FileListColumn> column = fileListColumnFromId(state.id);
        if (!column || seen[static_cast<std::size_t>(*column)])
            continue;
        seen[static_cast<std::size_t>(*column)] = true;
        columns.append(ColumnState{state.id, qMax(0, state.width), state.visible});
    }
    for (int c = 0; c < kFileListColumnCount; ++c) {
        if (seen[static_cast<std::size_t>(c)])
            continue;
        const auto column = static_cast<FileListColumn>(c);
        columns.append(ColumnState{fileListColumnId(column), 0, isDefaultFileListColumn(column)});
    }
    return columns;
}

int fileListColumnPosition(const QList<ColumnState> &columns, FileListColumn column)
{
    const QString id = fileListColumnId(column);
    for (int i = 0; i < columns.size(); ++i) {
        if (columns[i].id == id)
            return i;
    }
    return -1;
}

} // namespace duo::core
