#pragma once

#include "duo/core/model/workspace.h"

#include <QObject>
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

    const Workspace &workspace() const { return m_workspace; }
    const PaneState &pane(PaneSide side) const;
    // The active tab of the active tab set of a pane, or nullptr when there is none.
    const Tab *activeTab(PaneSide side) const;

    // The chosen layout. Kept while "One pane" is on and shown again when it is turned off.
    PaneLayout layout() const { return m_layout; }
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

    // The folder tree of a pane (shared by all its tabs).
    const TreeState &treeState(PaneSide side) const { return pane(side).tree; }
    // Emits treeStateChanged(side) once for a real change, nothing for an equal state.
    // Does not emit changed().
    void setTreeState(PaneSide side, const TreeState &tree);

signals:
    void changed();
    void tabViewChanged(duo::core::PaneSide side);
    void treeStateChanged(duo::core::PaneSide side);

private:
    Workspace m_workspace;
    PaneLayout m_layout = PaneLayout::SideBySide;
    bool m_onePane = false;
    PaneSide m_activePane = PaneSide::Left;
    ThemeChoice m_theme = ThemeChoice::System;
};

} // namespace duo::core
