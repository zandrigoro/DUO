#include "duo/core/layout/window_layout_state.h"

#include <utility>

namespace duo::core {

PaneLayoutMode nextPaneLayoutMode(PaneLayoutMode mode)
{
    switch (mode) {
    case PaneLayoutMode::SideBySide:
        return PaneLayoutMode::Stacked;
    case PaneLayoutMode::Stacked:
        return PaneLayoutMode::One;
    case PaneLayoutMode::One:
        return PaneLayoutMode::SideBySide;
    }
    return PaneLayoutMode::SideBySide;
}

QString activeFolderPath(const PaneState &pane)
{
    const int setIndex = pane.activeTabSetIndex;
    if (setIndex < 0 || setIndex >= static_cast<int>(pane.tabSets.size()))
        return {};
    const TabSet &set = pane.tabSets[static_cast<std::size_t>(setIndex)];
    const int tabIndex = set.activeTabIndex;
    if (tabIndex < 0 || tabIndex >= static_cast<int>(set.tabs.size()))
        return {};
    const FolderTarget *folder =
        set.tabs[static_cast<std::size_t>(tabIndex)].target().as<FolderTarget>();
    return folder ? folder->path : QString();
}

WindowLayoutState::WindowLayoutState(Workspace workspace, QObject *parent)
    : QObject(parent)
    , m_workspace(std::move(workspace))
{
}

const PaneState &WindowLayoutState::pane(PaneSide side) const
{
    return side == PaneSide::Left ? m_workspace.left : m_workspace.right;
}

void WindowLayoutState::cycleMode()
{
    m_mode = nextPaneLayoutMode(m_mode);
    emit changed();
}

void WindowLayoutState::swapPanes()
{
    // Always a real change: the panes exchange places even when their content looks alike.
    std::swap(m_workspace.left, m_workspace.right);
    emit changed();
}

void WindowLayoutState::setActivePane(PaneSide side)
{
    if (m_activePane == side)
        return;
    m_activePane = side;
    emit changed();
}

void WindowLayoutState::setTheme(ThemeChoice theme)
{
    if (m_theme == theme)
        return;
    m_theme = theme;
    emit changed();
}

} // namespace duo::core
