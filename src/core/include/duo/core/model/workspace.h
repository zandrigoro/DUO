#pragma once

#include "duo/core/model/tab.h"

#include <QString>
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

// The tab sets of one pane and which of them is active.
struct PaneState
{
    std::vector<TabSet> tabSets;
    int activeTabSetIndex = 0;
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
