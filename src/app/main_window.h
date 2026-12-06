#pragma once

#include <QMainWindow>

#include <optional>

#include "duo/core/layout/window_layout_state.h"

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
    explicit MainWindow(core::WindowLayoutState &state, QWidget *parent = nullptr);

private:
    QWidget *createTopBar();
    QWidget *createActionBar();
    QWidget *createPanes();
    QMenu *createThemeMenu(QWidget *parent);
    void createStatusBar();

    // Shows the current Core state.
    void refresh();
    void applyTheme();
    void syncThemeMenu();

    core::WindowLayoutState &m_state;
    QPushButton *m_workspaceButton = nullptr;
    QPushButton *m_layoutButton = nullptr;
    QPushButton *m_onePaneButton = nullptr;
    QBoxLayout *m_panesLayout = nullptr;
    PaneWidget *m_left = nullptr;
    PaneWidget *m_right = nullptr;
    QAction *m_themeSystem = nullptr;
    QAction *m_themeLight = nullptr;
    QAction *m_themeDark = nullptr;
    // The theme last handed to Qt, so Qt is only told about real changes.
    // Not a copy of the choice: that lives in Core.
    std::optional<core::ThemeChoice> m_appliedTheme;
};

} // namespace duo::app
