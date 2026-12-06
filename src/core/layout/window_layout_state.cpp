#include "duo/core/layout/window_layout_state.h"

#include <utility>

namespace duo::core {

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

PaneLayoutMode WindowLayoutState::shownMode() const
{
    if (m_onePane)
        return PaneLayoutMode::One;
    return m_layout == PaneLayout::SideBySide ? PaneLayoutMode::SideBySide
                                              : PaneLayoutMode::Stacked;
}

void WindowLayoutState::toggleLayout()
{
    m_layout = m_layout == PaneLayout::SideBySide ? PaneLayout::Stacked : PaneLayout::SideBySide;
    emit changed();
}

void WindowLayoutState::setOnePane(bool on)
{
    if (m_onePane == on)
        return;
    m_onePane = on;
    emit changed();
}

void WindowLayoutState::toggleOnePane()
{
    setOnePane(!m_onePane);
}

void WindowLayoutState::pressLayoutButton()
{
    if (m_onePane)
        setOnePane(false);
    else
        toggleLayout();
}

PaneLayout WindowLayoutState::layoutButtonTarget() const
{
    if (m_onePane)
        return m_layout;
    return m_layout == PaneLayout::SideBySide ? PaneLayout::Stacked : PaneLayout::SideBySide;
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
