#pragma once

#include <QMainWindow>

#include <optional>

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/tree/pane_tree.h"

class QAction;
class QBoxLayout;
class QMenu;
class QPushButton;

namespace duo::app {

class PaneWidget;

// Main window shell: top bar, action bar, two panes, status bar (SPEC section 5).
// It shows the Core window layout state and calls its operations; it keeps no copy of it.
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(core::WindowLayoutState &state, core::ListSettings &listSettings,
               core::PaneList &leftList, core::PaneList &rightList, core::PaneTree &leftTree,
               core::PaneTree &rightTree, QWidget *parent = nullptr);

    PaneWidget *pane(core::PaneSide side) const
    {
        return side == core::PaneSide::Left ? m_left : m_right;
    }

protected:
    // The tab keys (Ctrl+N, Ctrl+W, Ctrl+Shift+T, Ctrl+Tab, Ctrl+1...9) for the active pane,
    // wherever the keyboard focus is in this window (not in a popup or a dialog).
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *createTopBar();
    QWidget *createActionBar();
    QWidget *createPanes();
    QMenu *createSettingsMenu(QWidget *parent);
    void createStatusBar();

    // Shows the current Core state.
    void refresh();
    void applyTheme();
    void syncSettingsMenu();

    core::WindowLayoutState &m_state;
    core::ListSettings &m_listSettings;
    core::PaneList &m_leftList;
    core::PaneList &m_rightList;
    core::PaneTree &m_leftTree;
    core::PaneTree &m_rightTree;
    QPushButton *m_workspaceButton = nullptr;
    QPushButton *m_layoutButton = nullptr;
    QPushButton *m_onePaneButton = nullptr;
    QBoxLayout *m_panesLayout = nullptr;
    PaneWidget *m_left = nullptr;
    PaneWidget *m_right = nullptr;
    QAction *m_themeSystem = nullptr;
    QAction *m_themeLight = nullptr;
    QAction *m_themeDark = nullptr;
    QAction *m_showHidden = nullptr;
    // The theme last handed to Qt, so Qt is only told about real changes.
    // Not a copy of the choice: that lives in Core.
    std::optional<core::ThemeChoice> m_appliedTheme;
};

} // namespace duo::app
