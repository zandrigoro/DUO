#include "duo/core/layout/window_layout_state.h"

#include <utility>

namespace duo::core {

namespace {

Tab *mutableActiveTab(PaneState &pane)
{
    const int setIndex = pane.activeTabSetIndex;
    if (setIndex < 0 || setIndex >= static_cast<int>(pane.tabSets.size()))
        return nullptr;
    TabSet &set = pane.tabSets[static_cast<std::size_t>(setIndex)];
    const int tabIndex = set.activeTabIndex;
    if (tabIndex < 0 || tabIndex >= static_cast<int>(set.tabs.size()))
        return nullptr;
    return &set.tabs[static_cast<std::size_t>(tabIndex)];
}

} // namespace

const Tab *activeTab(const PaneState &pane)
{
    return mutableActiveTab(const_cast<PaneState &>(pane));
}

QString activeFolderPath(const PaneState &pane)
{
    const Tab *tab = activeTab(pane);
    const FolderTarget *folder = tab ? tab->target().as<FolderTarget>() : nullptr;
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

const Tab *WindowLayoutState::activeTab(PaneSide side) const
{
    return core::activeTab(pane(side));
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

namespace duo::core {

void WindowLayoutState::setActiveTabView(PaneSide side, const ViewState &view)
{
    Tab *tab = mutableActiveTab(side == PaneSide::Left ? m_workspace.left : m_workspace.right);
    if (!tab || tab->view() == view)
        return;
    tab->setView(view);
    emit tabViewChanged(side);
}

NavigationResult WindowLayoutState::navigateActiveTab(PaneSide side, const Target &target)
{
    Tab *tab = mutableActiveTab(side == PaneSide::Left ? m_workspace.left : m_workspace.right);
    if (!tab)
        return NavigationResult::SameTarget;
    const NavigationResult result = tab->navigate(target);
    if (result == NavigationResult::Navigated)
        emit changed();
    return result;
}

bool WindowLayoutState::goBackInActiveTab(PaneSide side, qsizetype steps)
{
    Tab *tab = mutableActiveTab(side == PaneSide::Left ? m_workspace.left : m_workspace.right);
    if (!tab || !tab->goBack(steps))
        return false;
    emit changed();
    return true;
}

bool WindowLayoutState::goForwardInActiveTab(PaneSide side)
{
    Tab *tab = mutableActiveTab(side == PaneSide::Left ? m_workspace.left : m_workspace.right);
    if (!tab || !tab->goForward())
        return false;
    emit changed();
    return true;
}

void WindowLayoutState::setActiveTabIndex(PaneSide side, int index)
{
    PaneState &pane = side == PaneSide::Left ? m_workspace.left : m_workspace.right;
    const int setIndex = pane.activeTabSetIndex;
    if (setIndex < 0 || setIndex >= static_cast<int>(pane.tabSets.size()))
        return;
    TabSet &set = pane.tabSets[static_cast<std::size_t>(setIndex)];
    if (index < 0 || index >= static_cast<int>(set.tabs.size()) || index == set.activeTabIndex)
        return;
    set.activeTabIndex = index;
    emit changed();
}

void WindowLayoutState::setTreeState(PaneSide side, const TreeState &tree)
{
    PaneState &pane = side == PaneSide::Left ? m_workspace.left : m_workspace.right;
    if (pane.tree == tree)
        return;
    pane.tree = tree;
    emit treeStateChanged(side);
}

ViewMode WindowLayoutState::activeTabViewMode(PaneSide side) const
{
    const Tab *tab = activeTab(side);
    return tab ? tab->view().mode : ViewMode::Table;
}

void WindowLayoutState::setActiveTabViewMode(PaneSide side, ViewMode mode)
{
    const Tab *tab = activeTab(side);
    if (!tab)
        return;
    ViewState view = tab->view();
    view.mode = mode;
    setActiveTabView(side, view); // emits nothing for the same mode
}

void WindowLayoutState::toggleActiveTabViewMode(PaneSide side)
{
    setActiveTabViewMode(side, activeTabViewMode(side) == ViewMode::Table ? ViewMode::Icons
                                                                          : ViewMode::Table);
}

} // namespace duo::core
