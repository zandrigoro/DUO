#pragma once

#include "duo/core/model/workspace.h"

#include <QObject>
#include <QString>

namespace duo::core {

// How the two panes are shown (SPEC section 5). Only the user changes it:
// the window size never does (author decision 2026-12-06).
enum class PaneLayoutMode {
    SideBySide,
    Stacked, // one above the other
    One,     // only the active pane
};

// The next mode of the cycling mode button: side by side -> stacked -> one -> side by side.
PaneLayoutMode nextPaneLayoutMode(PaneLayoutMode mode);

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

// The window layout state: workspace, chosen pane mode, active pane, theme.
// The window only shows it and calls the operations below. `changed()` is emitted once after
// every operation that really changes something and never for a call that changes nothing.
class WindowLayoutState : public QObject
{
    Q_OBJECT

public:
    explicit WindowLayoutState(Workspace workspace, QObject *parent = nullptr);

    const Workspace &workspace() const { return m_workspace; }
    const PaneState &pane(PaneSide side) const;

    PaneLayoutMode mode() const { return m_mode; }
    PaneSide activePane() const { return m_activePane; }
    ThemeChoice theme() const { return m_theme; }

    // Side by side -> stacked -> one -> side by side.
    void cycleMode();

    // Exchanges the content of the two panes (tab sets and their view state).
    // The active pane stays at the same position (left stays left).
    void swapPanes();

    void setActivePane(PaneSide side);
    void setTheme(ThemeChoice theme);

signals:
    void changed();

private:
    Workspace m_workspace;
    PaneLayoutMode m_mode = PaneLayoutMode::SideBySide;
    PaneSide m_activePane = PaneSide::Left;
    ThemeChoice m_theme = ThemeChoice::System;
};

} // namespace duo::core
