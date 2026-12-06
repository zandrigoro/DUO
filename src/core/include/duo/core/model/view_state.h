#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace duo::core {

enum class ViewMode {
    Table,
    Icons,
};

enum class SortDirection {
    Ascending,
    Descending,
};

struct SortState
{
    QString column = QStringLiteral("name");
    SortDirection direction = SortDirection::Ascending;

    bool operator==(const SortState &) const = default;
};

struct ColumnState
{
    QString id;
    int width = 0;
    bool visible = true;

    bool operator==(const ColumnState &) const = default;
};

struct TreeState
{
    bool visible = false;
    int width = 0;
    QStringList expandedPaths;

    bool operator==(const TreeState &) const = default;
};

// How a tab shows its target. Plain data. Navigation does not change it (that rule is C4's).
// operator== is plain data equality (same stored values), used to check that state is kept;
// it is not a "same folder" decision.
struct ViewState
{
    ViewMode mode = ViewMode::Table;
    SortState sort;
    QList<ColumnState> columns;
    int scrollOffset = 0;
    QStringList selectedNames;
    QString focusedName;
    TreeState tree;

    bool operator==(const ViewState &) const = default;
};

} // namespace duo::core
