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

// A tab that was closed, kept so it can be reopened (Ctrl+Shift+T) at its old place with its
// history and view state.
struct ClosedTab
{
    Tab tab;
    int index = 0; // its place in its tab set when it was closed
};

// The tab sets of one pane, which of them is active, the pane's folder tree, and the tabs
// closed in this pane (newest last). All of it is saved with the workspace (task 017); the
// back / forward history of the tabs is not.
struct PaneState
{
    std::vector<TabSet> tabSets;
    int activeTabSetIndex = 0;
    TreeState tree;
    std::vector<ClosedTab> closedTabs;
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
