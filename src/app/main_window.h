#pragma once

#include <QMainWindow>
#include <QPointer>

#include <optional>

#include "duo/core/actions/file_actions.h"
#include "duo/core/history/history_store.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/state/saved_state.h"
#include "duo/core/transfers/transfer_queue.h"
#include "duo/core/tree/pane_tree.h"
#include "delete_question.h"
#include "navigation_keys.h"

class QAction;
class QBoxLayout;
class QLabel;
class QMenu;
class QPushButton;

namespace duo::app {

class PaneWidget;
class StatusMessage;
class TransfersPanel;

// Main window shell: top bar, action bar, two panes, status bar (SPEC section 5).
// It shows the Core window layout state and calls its operations; it keeps no copy of it.
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(core::WindowLayoutState &state, core::ListSettings &listSettings,
               core::PaneList &leftList, core::PaneList &rightList, core::PaneTree &leftTree,
               core::PaneTree &rightTree, core::HistoryStore &history,
               core::TransferQueue &transfers, core::FileActions &actions, QWidget *parent = nullptr);

    PaneWidget *pane(core::PaneSide side) const
    {
        return side == core::PaneSide::Left ? m_left : m_right;
    }

    // Where the window is now, for the saved state: the normal frame (also while maximized),
    // maximized or not, the screen.
    core::WindowGeometry currentGeometry() const;
    // Puts the window where it was (call before the first show): the saved frame when it fits
    // on a screen connected now, else the default size centred (core::fitWindowGeometry), and
    // maximized when it was. Nothing given: the window keeps its default size and place.
    void applyGeometry(const std::optional<core::WindowGeometry> &saved);

    // A message in the window status bar for `ms` milliseconds; `bad`: in red.
    void showNotice(const QString &text, int ms = 15000, bool bad = false);

    // F5 / F6 (task 020): the selection of the active pane (or its focused item) into the
    // folder of the other pane, as a task of the transfer queue. Nothing, with a short message,
    // in one-pane mode or when both panes show the same folder.
    void runTransfer(TransferAction action);
    // Delete, rename, new folder (task 022) in the active pane.
    void runFileAction(FileAction action);
    // The open question before deleting for good, or nullptr.
    DeleteQuestion *deleteQuestion() const { return m_deleteQuestion; }
    StatusMessage *statusMessage() const { return m_message; }
    TransfersPanel *transfersPanel() const { return m_transfersPanel; }

signals:
    // The window was moved, resized, maximized or restored.
    void geometryChanged();
    // The window is about to close (still shown): the last chance to read its geometry.
    void closing();

protected:
    // The tab keys (Ctrl+N, Ctrl+W, Ctrl+Shift+T, Ctrl+Tab, Ctrl+1...9) for the active pane,
    // wherever the keyboard focus is in this window (not in a popup or a dialog).
    bool eventFilter(QObject *watched, QEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void deleteSelected(bool forGood);
    void startDelete(const core::DeleteRequest &request, bool doNotAskAgain);

    QWidget *createTopBar();
    QWidget *createActionBar();
    QWidget *createPanes();
    QMenu *createSettingsMenu(QWidget *parent);
    void createStatusBar();

    // Shows the current Core state.
    void refresh();
    void applyTheme();
    void syncSettingsMenu();
    void onTransfersChanged();
    void onTransferFinished(quint64 id);
    // The list opens by itself for a new decision and closes by itself, when the program
    // opened it, once nothing in it needs attention (020-fix-5).
    void followTransferAttention();
    // `task`: the row to bring into view.
    void showTransfersPanel(bool byProgram, quint64 task);
    // The user hid the list: what it showed has been seen, so finished tasks leave it.
    void transfersPanelHiddenByUser();
    // The exit question while transfers run; true when the window may close.
    bool confirmCloseWithTransfers();

    core::WindowLayoutState &m_state;
    core::ListSettings &m_listSettings;
    core::PaneList &m_leftList;
    core::PaneList &m_rightList;
    core::PaneTree &m_leftTree;
    core::PaneTree &m_rightTree;
    core::HistoryStore &m_history;
    core::TransferQueue &m_transfers;
    core::FileActions &m_actions;
    QPointer<DeleteQuestion> m_deleteQuestion;
    TransfersPanel *m_transfersPanel = nullptr;
    bool m_panelOpenedByProgram = false;
    QString m_decisionOpenedFor; // the decision the list already opened for (or was hidden on)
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
    QAction *m_saveHistory = nullptr;
    QAction *m_askBeforeDelete = nullptr;
    StatusMessage *m_message = nullptr;
    // The theme last handed to Qt, so Qt is only told about real changes.
    // Not a copy of the choice: that lives in Core.
    std::optional<core::ThemeChoice> m_appliedTheme;
};

} // namespace duo::app
