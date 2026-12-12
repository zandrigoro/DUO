#include "duo/core/layout/window_layout_state.h"

#include "duo/core/targets/target_comparer.h"

#include <algorithm>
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

WindowLayoutState::WindowLayoutState(Workspace workspace, const LayoutChoices &choices,
                                     QObject *parent)
    : QObject(parent)
    , m_workspace(std::move(workspace))
    , m_windowSizes(choices.windowSizes)
    , m_layout(choices.layout)
    , m_viewer(choices.viewer)
    , m_onePane(choices.onePane)
    , m_activePane(choices.activePane)
    , m_theme(choices.theme)
{
}

LayoutChoices WindowLayoutState::layoutChoices() const
{
    return {m_layout, m_onePane, m_activePane, m_theme, m_windowSizes, m_viewer};
}

void WindowLayoutState::setWindowSize(const QString &key, const QSize &size)
{
    if (!size.isValid() || m_windowSizes.value(key) == size)
        return;
    m_windowSizes.insert(key, size);
    emit windowSizesChanged();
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

void WindowLayoutState::setViewer(bool on)
{
    if (m_viewer == on)
        return;
    m_viewer = on;
    emit changed();
}

void WindowLayoutState::setActivePane(PaneSide side)
{
    if (m_activePane == side)
        return;
    m_viewer = false;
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

namespace duo::core {

namespace {

PaneState &paneOf(Workspace &workspace, PaneSide side)
{
    return side == PaneSide::Left ? workspace.left : workspace.right;
}

TabSet *activeSet(PaneState &pane)
{
    const int setIndex = pane.activeTabSetIndex;
    if (setIndex < 0 || setIndex >= static_cast<int>(pane.tabSets.size()))
        return nullptr;
    return &pane.tabSets[static_cast<std::size_t>(setIndex)];
}

int tabCount(const TabSet &set)
{
    return static_cast<int>(set.tabs.size());
}

bool validIndex(const TabSet &set, int index)
{
    return index >= 0 && index < tabCount(set);
}

// The view state a new tab takes from the active one: how it shows things, not where it was.
ViewState viewForNewTab(const TabSet &set)
{
    if (!validIndex(set, set.activeTabIndex))
        return {};
    ViewState view = set.tabs[static_cast<std::size_t>(set.activeTabIndex)].view();
    view.scrollOffset = 0;
    view.selectedNames.clear();
    view.focusedName.clear();
    return view;
}

// Inserts `tab` right after the active tab; returns its index.
int insertAfterActive(TabSet &set, Tab tab)
{
    const int at = std::clamp(set.activeTabIndex + 1, 0, tabCount(set));
    set.tabs.insert(set.tabs.begin() + at, std::move(tab));
    if (at <= set.activeTabIndex)
        ++set.activeTabIndex;
    return at;
}

void pushClosed(PaneState &pane, Tab tab, int index)
{
    pane.closedTabs.push_back(ClosedTab{std::move(tab), index});
    const auto limit = static_cast<std::size_t>(WindowLayoutState::kClosedTabLimit);
    if (pane.closedTabs.size() > limit)
        pane.closedTabs.erase(pane.closedTabs.begin(),
                              pane.closedTabs.begin()
                                  + static_cast<std::ptrdiff_t>(pane.closedTabs.size() - limit));
}

} // namespace

const std::vector<Tab> &WindowLayoutState::tabs(PaneSide side) const
{
    static const std::vector<Tab> none;
    const TabSet *set = activeSet(const_cast<PaneState &>(pane(side)));
    return set ? set->tabs : none;
}

int WindowLayoutState::activeTabIndex(PaneSide side) const
{
    const TabSet *set = activeSet(const_cast<PaneState &>(pane(side)));
    return set && validIndex(*set, set->activeTabIndex) ? set->activeTabIndex : -1;
}

void WindowLayoutState::newTab(PaneSide side)
{
    TabSet *set = activeSet(paneOf(m_workspace, side));
    if (!set || !validIndex(*set, set->activeTabIndex))
        return;
    const Tab &active = set->tabs[static_cast<std::size_t>(set->activeTabIndex)];
    Tab tab(active.target(), viewForNewTab(*set));
    set->activeTabIndex = insertAfterActive(*set, std::move(tab));
    emit changed();
}

bool WindowLayoutState::openInNewTab(PaneSide side, const Target &target, bool activate)
{
    if (target.isExternal())
        return false;
    TabSet *set = activeSet(paneOf(m_workspace, side));
    if (!set)
        return false;
    const int at = insertAfterActive(*set, Tab(target, viewForNewTab(*set)));
    if (activate || !validIndex(*set, set->activeTabIndex))
        set->activeTabIndex = at;
    emit changed();
    return true;
}

void WindowLayoutState::closeTab(PaneSide side, int index)
{
    PaneState &pane = paneOf(m_workspace, side);
    TabSet *set = activeSet(pane);
    if (!set || !validIndex(*set, index) || tabCount(*set) <= 1)
        return;
    Tab closed = std::move(set->tabs[static_cast<std::size_t>(index)]);
    set->tabs.erase(set->tabs.begin() + index);
    if (index < set->activeTabIndex)
        --set->activeTabIndex;
    else if (index == set->activeTabIndex)
        set->activeTabIndex = std::min(index, tabCount(*set) - 1);
    pushClosed(pane, std::move(closed), index);
    emit changed();
}

void WindowLayoutState::closeOtherTabs(PaneSide side, int index)
{
    PaneState &pane = paneOf(m_workspace, side);
    TabSet *set = activeSet(pane);
    if (!set || !validIndex(*set, index) || tabCount(*set) <= 1)
        return;
    // From the right end to the left, so reopening (last closed first) brings back the left
    // ones first, each at its old place.
    for (int i = tabCount(*set) - 1; i >= 0; --i) {
        if (i == index)
            continue;
        Tab closed = std::move(set->tabs[static_cast<std::size_t>(i)]);
        set->tabs.erase(set->tabs.begin() + i);
        pushClosed(pane, std::move(closed), i);
    }
    set->activeTabIndex = 0;
    emit changed();
}

void WindowLayoutState::moveTab(PaneSide side, int from, int to)
{
    TabSet *set = activeSet(paneOf(m_workspace, side));
    if (!set || !validIndex(*set, from))
        return;
    to = std::clamp(to, 0, tabCount(*set) - 1);
    if (to == from)
        return;
    const QUuid activeId = validIndex(*set, set->activeTabIndex)
                               ? set->tabs[static_cast<std::size_t>(set->activeTabIndex)].id()
                               : QUuid();
    Tab moved = std::move(set->tabs[static_cast<std::size_t>(from)]);
    set->tabs.erase(set->tabs.begin() + from);
    set->tabs.insert(set->tabs.begin() + to, std::move(moved));
    for (int i = 0; i < tabCount(*set); ++i) {
        if (set->tabs[static_cast<std::size_t>(i)].id() == activeId)
            set->activeTabIndex = i;
    }
    emit changed();
}

void WindowLayoutState::duplicateToOtherPane(PaneSide side, int index)
{
    TabSet *set = activeSet(paneOf(m_workspace, side));
    const PaneSide otherSide = side == PaneSide::Left ? PaneSide::Right : PaneSide::Left;
    TabSet *other = activeSet(paneOf(m_workspace, otherSide));
    if (!set || !other || !validIndex(*set, index))
        return;
    Tab copy = set->tabs[static_cast<std::size_t>(index)].duplicated();
    other->activeTabIndex = insertAfterActive(*other, std::move(copy));
    m_viewer = false;
    m_activePane = otherSide;
    emit changed();
}

bool WindowLayoutState::reopenClosedTab(PaneSide side)
{
    PaneState &pane = paneOf(m_workspace, side);
    TabSet *set = activeSet(pane);
    if (!set || pane.closedTabs.empty())
        return false;
    ClosedTab closed = std::move(pane.closedTabs.back());
    pane.closedTabs.pop_back();
    const int at = std::clamp(closed.index, 0, tabCount(*set));
    set->tabs.insert(set->tabs.begin() + at, std::move(closed.tab));
    set->activeTabIndex = at;
    emit changed();
    return true;
}

void WindowLayoutState::rememberTabPlace(const QUuid &tabId, const QString &focusedName,
                                         int scrollOffset)
{
    const auto remember = [&](Tab &tab) {
        if (tab.id() != tabId)
            return false;
        ViewState view = tab.view();
        view.focusedName = focusedName;
        view.scrollOffset = scrollOffset;
        tab.setView(std::move(view));
        return true;
    };
    for (PaneState *pane : {&m_workspace.left, &m_workspace.right}) {
        for (TabSet &set : pane->tabSets) {
            for (Tab &tab : set.tabs) {
                if (remember(tab))
                    return;
            }
        }
        for (ClosedTab &closed : pane->closedTabs) {
            if (remember(closed.tab))
                return;
        }
    }
}

void WindowLayoutState::renameFolder(const QString &from, const QString &to)
{
    bool any = false;
    const auto follow = [&](QString &path) {
        const QString renamed = TargetComparer::standard().renamedPath(path, from, to);
        if (renamed.isEmpty() || renamed == path)
            return;
        path = renamed;
        any = true;
    };
    for (PaneState *pane : {&m_workspace.left, &m_workspace.right}) {
        for (TabSet &set : pane->tabSets) {
            for (Tab &tab : set.tabs)
                any = tab.renameFolder(from, to) || any;
        }
        for (ClosedTab &closed : pane->closedTabs)
            any = closed.tab.renameFolder(from, to) || any;
        for (QString &path : pane->tree.expandedPaths)
            follow(path);
        follow(pane->tree.selectedPath);
    }
    if (any)
        emit changed();
}

} // namespace duo::core
