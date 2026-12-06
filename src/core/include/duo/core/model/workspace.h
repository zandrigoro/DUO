#pragma once

#include "duo/core/model/tab.h"

#include <QString>
#include <QStringList>
#include <QUuid>

#include <vector>

namespace duo::core {

// A named group of tabs of one pane.
struct TabSet
{
    QUuid id = QUuid::createUuid();
    QString name;
    std::vector<Tab> tabs;
    int activeTabIndex = 0;
};

// The folder tree of one pane. Per pane, not per tab: all tabs of the pane share it, and
// switching tabs keeps it.
struct TreeState
{
    bool visible = false;
    int width = 0; // pixels; 0 = automatic
    QStringList expandedPaths;
    QString selectedPath;

    bool operator==(const TreeState &) const = default;
};

// The tab sets of one pane, which of them is active, and the pane's folder tree.
struct PaneState
{
    std::vector<TabSet> tabSets;
    int activeTabSetIndex = 0;
    TreeState tree;
};

// Top of the hierarchy: workspace -> pane (left, right) -> tab set -> tab -> target.
struct Workspace
{
    QUuid id = QUuid::createUuid();
    QString name;
    PaneState left;
    PaneState right;
};

} // namespace duo::core
