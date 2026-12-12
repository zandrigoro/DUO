#pragma once

#include <QMainWindow>
#include <QPointer>

#include <functional>
#include <optional>

#include "duo/core/actions/file_actions.h"
#include "duo/core/actions/file_clipboard.h"
#include "duo/core/actions/file_drag.h"
#include "duo/core/actions/file_opener.h"
#include "duo/core/history/history_store.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/state/saved_state.h"
#include "duo/core/transfers/transfer_queue.h"
#include "transfer_texts.h"
#include "duo/core/tree/pane_tree.h"
#include "delete_question.h"
#include "navigation_keys.h"
#include "quit_question.h"
#include "transfer_windows.h"

class QAction;
class QBoxLayout;
class QLabel;
class QMenu;
class QPushButton;

namespace duo::app {

class Viewer;
class PaneWidget;
class ReasonsWindow;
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
               core::TransferQueue &transfers, core::FileActions &actions, core::FileClipboard &clipboard,
               core::FileOpener &opener, core::FileDrag &drag,
               QWidget *parent = nullptr);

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

    // A message in the status bar for `ms` milliseconds: Idle without a dot, Done, or Failed (red).
    // `step`: the step of the history it tells of, with the link "Скасувати".
    void showNotice(const QString &text, int ms = 15000,
                    TransferTexts::State state = TransferTexts::State::Idle, quint64 step = 0);

    // F5 / F6 (task 020): the selection of the active pane (or its focused item) into the
    // folder of the other pane, as a task of the transfer queue. Nothing, with a short message,
    // in one-pane mode. Both panes show the same folder (task 024): a copy goes next to the
    // original, one object under a name asked for in the pane; a move is refused.
    void runTransfer(TransferAction action);
    // Delete, rename, new folder (task 022), new file (task 027) in the active pane.
    void runFileAction(FileAction action);
    // Ctrl+Z, Ctrl+Y (task 025): the next step of the history of file actions. Asks first when
    // copies would be deleted for good; says so when there is nothing to do or one still runs.
    void runHistoryAction(HistoryAction action);
    // Ctrl+C, Ctrl+X, Ctrl+V, Ctrl+Shift+C (task 026) in the active pane.
    void runClipboardAction(ClipboardAction action);
    // "Копіювати як…": the selection of the active pane as text.
    void copyAs(core::CopyAs as);
    QMenu *mainMenu() const { return m_mainMenu; }
    // The open question before deleting for good, or nullptr.
    DeleteQuestion *deleteQuestion() const { return m_deleteQuestion; }
    // The open question before DUO closes while transfers run (task 034), or nullptr.
    QuitQuestion *quitQuestion() const { return m_quitQuestion; }
    StatusMessage *statusMessage() const { return m_message; }
    TransfersPanel *transfersPanel() const { return m_transfersPanel; }
    // "Подробиці" of the last files that were not all opened; nullptr when not open.
    ReasonsWindow *notOpenedDetails() const { return m_notOpenedDetails; }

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
    void putFiles(bool cut);
    void paste();
    void showPasteResult(const core::PasteResult &result);
    void showAlreadyQueued(bool move);
    // An open rename ends, as with a click elsewhere.
    void finishRename();
    // The key belongs to a text field or the tree, or it is done; true: nobody else gets it.
    bool handleClipboardKey(ClipboardAction action, QWidget *watched, bool autoRepeat);

    QWidget *createTopBar();
    QWidget *createActionBar();
    QWidget *createPanes();
    void syncViewer();
    Viewer *m_viewer = nullptr;
    QPushButton *m_viewButton = nullptr;
    QMenu *createMainMenu(QWidget *parent);
    QMenu *createSettingsMenu(QWidget *parent);

    // Shows the current Core state.
    void refresh();
    void applyTheme();
    void syncSettingsMenu();
    void syncMainMenu();
    // What can be copied and pasted, read when the menu opens.
    void syncClipboardMenu();
    void onTransfersChanged();
    // Opens m_deleteQuestion; `agreed` is called with "do not ask again", `refused` otherwise.
    void askBeforeDelete(const core::DeleteRequest &request, const std::function<void(bool)> &agreed,
                         const std::function<void()> &refused = {});
    // The question of a Delete that found something too large for the Trash.
    void syncTrashQuestion();
    void onTransferFinished(quint64 id);
    // What was not opened, and why.
    void onOpenFinished(const core::OpenReport &report);
    // The exit question while transfers run; true when the window may close.
    bool confirmCloseWithTransfers();
    QPointer<QuitQuestion> m_quitQuestion;
    core::OpenReport m_notOpened; // the last report with something not opened
    QPointer<ReasonsWindow> m_notOpenedDetails;

    core::WindowLayoutState &m_state;
    core::ListSettings &m_listSettings;
    core::PaneList &m_leftList;
    core::PaneList &m_rightList;
    core::PaneTree &m_leftTree;
    core::PaneTree &m_rightTree;
    core::HistoryStore &m_history;
    core::TransferQueue &m_transfers;
    core::FileActions &m_actions;
    core::FileClipboard &m_clipboard;
    core::FileOpener &m_opener;
    core::FileDrag &m_drag;
    QPointer<DeleteQuestion> m_deleteQuestion;
    quint64 m_trashTask = 0; // the task m_deleteQuestion asks for; 0: none runs yet
    TransfersPanel *m_transfersPanel = nullptr;
    QPushButton *m_workspaceButton = nullptr;
    QPushButton *m_layoutButton = nullptr;
    QPushButton *m_onePaneButton = nullptr;
    QBoxLayout *m_panesLayout = nullptr;
    PaneWidget *m_left = nullptr;
    PaneWidget *m_right = nullptr;
    QMenu *m_mainMenu = nullptr;
    QAction *m_undo = nullptr;
    QAction *m_redo = nullptr;
    QAction *m_copy = nullptr;
    QAction *m_cut = nullptr;
    QAction *m_paste = nullptr;
    QMenu *m_copyAs = nullptr;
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
