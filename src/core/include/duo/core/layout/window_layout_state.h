#pragma once

#include "duo/core/model/workspace.h"

#include <QMap>
#include <QObject>
#include <QSize>
#include <QString>

namespace duo::core {

// How the two panes are arranged when both are shown (SPEC section 5). Only the user changes
// it: the window size never does (author decision 2026-12-06).
enum class PaneLayout {
    SideBySide,
    Stacked, // one above the other
};

// What the window shows: the layout, or only the active pane when "One pane" is on.
enum class PaneLayoutMode {
    SideBySide,
    Stacked, // one above the other
    One,     // only the active pane
};

enum class ThemeChoice {
    System, // as in the operating system
    Light,
    Dark,
};

enum class PaneSide {
    Left,
    Right,
};

// The window layout choices kept between runs with the workspace (task 017).
struct LayoutChoices
{
    PaneLayout layout = PaneLayout::SideBySide;
    bool onePane = false;
    PaneSide activePane = PaneSide::Left;
    ThemeChoice theme = ThemeChoice::System;
    QMap<QString, QSize> windowSizes = {}; // of the small windows (task 021), by their key

    bool viewer = false;

    bool operator==(const LayoutChoices &) const = default;
};

// The folder path of the active tab of the active tab set of a pane, or an empty string when
// the pane has no tab or the active tab does not show a folder.
QString activeFolderPath(const PaneState &pane);

// The active tab of the active tab set of a pane, or nullptr when the pane has none.
const Tab *activeTab(const PaneState &pane);

// The window layout state: workspace, chosen layout, "One pane" switch, active pane, theme.
// The window only shows it and calls the operations below. `changed()` is emitted once after
// every operation that really changes something and never for a call that changes nothing.
class WindowLayoutState : public QObject
{
    Q_OBJECT

public:
    explicit WindowLayoutState(Workspace workspace, QObject *parent = nullptr);
    // Starts with saved choices (a restored state).
    WindowLayoutState(Workspace workspace, const LayoutChoices &choices,
                      QObject *parent = nullptr);

    // The layout, "One pane", the active pane and the theme, as they are now.
    LayoutChoices layoutChoices() const;

    const Workspace &workspace() const { return m_workspace; }
    const PaneState &pane(PaneSide side) const;
    // The active tab of the active tab set of a pane, or nullptr when there is none.
    const Tab *activeTab(PaneSide side) const;

    // The chosen layout. Kept while "One pane" is on and shown again when it is turned off.
    PaneLayout layout() const { return m_layout; }
    bool viewer() const { return m_viewer; }
    void setViewer(bool on);
    bool onePane() const { return m_onePane; }
    // The single answer to "what is shown": One when "One pane" is on, else the layout.
    PaneLayoutMode shownMode() const;
    PaneSide activePane() const { return m_activePane; }
    ThemeChoice theme() const { return m_theme; }

    // Side by side <-> stacked. Also works while "One pane" is on (changes the remembered layout).
    void toggleLayout();
    void setOnePane(bool on);
    void toggleOnePane();

    // The top bar layout button (SPEC section 5 item 1, decision 2026-12-06 "Layout button").
    // With "One pane" off it switches the layout; with "One pane" on it turns one pane off and
    // shows the remembered layout. One `changed()` per press.
    void pressLayoutButton();
    // The layout a press of the layout button gives; the button shows it as its text.
    PaneLayout layoutButtonTarget() const;

    // Exchanges the content of the two panes (tab sets and their view state).
    // The active pane stays at the same position (left stays left).
    void swapPanes();

    void setActivePane(PaneSide side);
    void setTheme(ThemeChoice theme);

    // Replaces the view state (sort, columns, ...) of the active tab of a pane.
    // Emits tabViewChanged(side) once when it really changes, nothing for an equal view or when
    // the pane has no active tab. Does not emit changed(): the window layout is not affected.
    void setActiveTabView(PaneSide side, const ViewState &view);

    // Table or icons: the view mode of the active tab of a pane (Table when it has no tab).
    // Each tab has its own mode; swapping the panes moves it with the tab.
    ViewMode activeTabViewMode(PaneSide side) const;
    // Sets it through setActiveTabView(): one tabViewChanged(side) for a real change, nothing
    // for the same mode or a pane without an active tab.
    void setActiveTabViewMode(PaneSide side, ViewMode mode);
    // Table <-> icons (the view mode button of the pane status bar).
    void toggleActiveTabViewMode(PaneSide side);

    // Shows `target` in the active tab of a pane (Tab::navigate). Emits changed() once when
    // the tab really shows another target; nothing for the same target, an external target
    // or a pane without an active tab.
    NavigationResult navigateActiveTab(PaneSide side, const Target &target);

    // Back (`steps` places, 1 = the previous one) and forward in the active tab's history.
    // Emit changed() once for a real move; nothing (and false) when the move is not possible.
    bool goBackInActiveTab(PaneSide side, qsizetype steps = 1);
    bool goForwardInActiveTab(PaneSide side);

    // Makes another tab of the active tab set of a pane active. Emits changed() for a real
    // change; an index out of range is ignored.
    void setActiveTabIndex(PaneSide side, int index);

    // --- Tabs (task 016). All of them act on the active tab set of a pane and emit changed()
    // once for a real change, nothing for a call that changes nothing (an index out of range,
    // the last tab, an empty closed-tab stack).

    // How many closed tabs each pane keeps for reopening (the oldest are dropped).
    static constexpr int kClosedTabLimit = 20;

    // The tabs of the active tab set of a pane (empty when it has none) and the active index
    // (-1 when there is no tab).
    const std::vector<Tab> &tabs(PaneSide side) const;
    int activeTabIndex(PaneSide side) const;

    // A new tab right after the active one, showing the active tab's target with a fresh
    // history and the active tab's view state (sort, columns, mode; scroll and focus not
    // copied). It becomes active.
    void newTab(PaneSide side);
    // A new tab right after the active one showing `target` (Ctrl+click, middle click: not
    // active; Ctrl+Shift+click: active). The view state is the active tab's, as for newTab().
    // Several tabs may show the same folder. An external target is refused (false).
    bool openInNewTab(PaneSide side, const Target &target, bool activate);
    // Closes tab `index`. The last tab of a pane cannot be closed (nothing happens). The tab
    // goes on the pane's closed-tab stack. When the active tab is closed, the one to its right
    // becomes active (the one to its left when it was the last).
    void closeTab(PaneSide side, int index);
    // Closes all tabs but `index`, which becomes active. The closed tabs go on the stack,
    // so reopening brings them back one by one.
    void closeOtherTabs(PaneSide side, int index);
    // Moves tab `from` to place `to` (clamped to the row). The active tab stays active.
    void moveTab(PaneSide side, int from, int to);
    // A copy of tab `index` (target, view state, history; a new id) right after the active
    // tab of the other pane, active there; the other pane becomes the active pane.
    void duplicateToOtherPane(PaneSide side, int index);
    // The last closed tab of the pane comes back at its old place (or at the end when the row
    // is shorter now), with its history and view state, and becomes active.
    bool reopenClosedTab(PaneSide side);
    bool canReopenClosedTab(PaneSide side) const { return !pane(side).closedTabs.empty(); }

    // Keeps where a tab was in its list (focused item, scroll position) in its view state,
    // looked up by id in both panes and their closed tabs. Not a view change: emits nothing.
    void rememberTabPlace(const QUuid &tabId, const QString &focusedName, int scrollOffset);

    // The folder `from` was renamed to `to` (task 022): every tab that shows it or something
    // inside follows, with its history; closed tabs and the stored tree branches too. Not a
    // navigation. Emits changed() once when something followed.
    void renameFolder(const QString &from, const QString &to);

    // The folder tree of a pane (shared by all its tabs).
    const TreeState &treeState(PaneSide side) const { return pane(side).tree; }
    // Emits treeStateChanged(side) once for a real change, nothing for an equal state.
    // Does not emit changed().
    void setTreeState(PaneSide side, const TreeState &tree);

    // The size a small window (the lists of a transfer) had last; invalid when never shown.
    QSize windowSize(const QString &key) const { return m_windowSizes.value(key); }
    // Emits windowSizesChanged() once for a real change. Does not emit changed().
    void setWindowSize(const QString &key, const QSize &size);

signals:
    void changed();
    void tabViewChanged(duo::core::PaneSide side);
    void treeStateChanged(duo::core::PaneSide side);
    void windowSizesChanged();

private:
    Workspace m_workspace;
    QMap<QString, QSize> m_windowSizes;
    PaneLayout m_layout = PaneLayout::SideBySide;
    bool m_viewer = false;
    bool m_onePane = false;
    PaneSide m_activePane = PaneSide::Left;
    ThemeChoice m_theme = ThemeChoice::System;
};

} // namespace duo::core
