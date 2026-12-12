#pragma once

#include <QElapsedTimer>
#include <QPersistentModelIndex>
#include <QPoint>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <optional>

#include "duo/core/actions/file_actions.h"
#include "duo/core/actions/file_drag.h"
#include "duo/core/actions/file_opener.h"
#include "duo/core/history/history_store.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/navigation/pane_navigator.h"
#include "duo/core/tree/pane_tree.h"
#include "navigation_keys.h"
#include "rename_editor.h"
#include "open_mode.h"

class QAbstractItemView;
class QLabel;
class QMenu;
class QToolButton;
class QSplitter;
class QStackedWidget;

namespace duo::app {

class AddressField;
class CopyNameBox;
class FileListView;
class FolderPopup;
class NavigationButton;
class FolderTreeView;
class HistoryPopup;
class IconListView;
class RefreshButton;
class RenameEditor;
class SearchButton;
class SearchRow;
class FilterPopup;
class Spinner;
class TabBar;
class TabListPopup;
class TreeButton;
class ViewModeButton;

// One pane: the labelled placeholder part "Places | Mine", the tab row (TabBar and the ▾
// "All tabs" button), the navigation row (tree
// toggle ☷, back ←, forward →, up ↑, the address field and ▾ "History"), the folder tree (when shown) and the file list of the active tab
// (table or icons, one model) side by side in a splitter, and the pane status bar with the
// refresh button (■ Stop during a long read) and the view mode button. Above the list, a thin
// bar says when the shown folder vanished and its parent was opened.
// Shows the Core state of its side; holds no copy.
// A mouse press anywhere in the pane, or focus in its list, makes it the active pane.
class PaneWidget : public QWidget
{
    Q_OBJECT

public:
    PaneWidget(core::WindowLayoutState &state, core::PaneList &list, core::PaneTree &tree,
               core::HistoryStore &history, core::FileActions &actions, core::FileOpener &opener,
               core::FileDrag &drag, QWidget *parent = nullptr);

    FileListView *listView() const { return m_listView; }
    IconListView *iconView() const { return m_iconView; }
    // The view of the active tab's mode (table or icons).
    QAbstractItemView *currentView() const;
    ViewModeButton *viewModeButton() const { return m_viewModeButton; }
    RefreshButton *refreshButton() const { return m_refreshButton; }
    // The vanished-folder bar (hidden when there is no message).
    QWidget *noticeBar() const { return m_noticeBar; }
    FolderTreeView *treeView() const { return m_treeView; }
    TreeButton *treeButton() const { return m_treeButton; }
    NavigationButton *backButton() const { return m_backButton; }
    NavigationButton *forwardButton() const { return m_forwardButton; }
    NavigationButton *upButton() const { return m_upButton; }
    AddressField *addressField() const { return m_address; }
    // The open drop-down of an address segment, or nullptr.
    FolderPopup *folderPopup() const;
    core::PaneNavigator &navigator() { return m_navigator; }
    TabBar *tabBar() const { return m_tabBar; }
    QToolButton *allTabsButton() const { return m_allTabsButton; }
    // The open "All tabs" list, or nullptr.
    TabListPopup *tabListPopup() const;
    // ▾ at the right edge of the address field, and the history journal it opens (or nullptr).
    QToolButton *historyButton() const { return m_historyButton; }
    HistoryPopup *historyPopup() const;
    // The history list under the address field while a path is typed in it, or nullptr.
    HistoryPopup *typingList() const;
    // The lens button at the right end of the address row and the search row (task 035).
    SearchButton *searchButton() const { return m_searchButton; }
    SearchRow *searchRow() const { return m_searchRow; }

    // The tab shows search results (task 035).
    bool showsResults() const { return m_list.showsResults(); }
    // Ctrl+F: shows the search row and puts the cursor in its field (all of the text selected).
    void showSearch();
    // The Filters menu under its button (task 036), with the options of `column` open.
    void showFilters(std::optional<core::FileListColumn> column = std::nullopt);
    FilterPopup *filterPopup() const;

    // A tab key (Ctrl+N, Ctrl+W, ...) for this pane.
    void runTabAction(TabAction action);
    // The context menu of tab `index` (-1: the empty part of the row) at `globalPosition`.
    // Returns the menu (it deletes itself when closed).
    QMenu *showTabMenu(int index, const QPoint &globalPosition);
    // The "All tabs" list under the ▾ button.
    void showAllTabs();
    // The history journal under the address field (the ▾ button at its right edge).
    void showHistory();

    // Reads the state again and updates the texts and the active border.
    void refresh();

    // Opens `path` in the current tab ("Show" of a finished transfer).
    void openFolder(const QString &path) { openPath(path, OpenIn::CurrentTab); }
    // The folder shown in this pane (empty when it shows no folder that is ready).
    QString shownFolder() const;
    void setViewerStatus(const QString &text) { m_viewerStatus = text; refreshStatus(); }
    QLabel *statusLabel() const { return m_status; }
    // The full names of the selected items, or of the focused one when nothing is selected
    // (task 020). Empty when the list is not ready.
    QStringList selectedNames() const;
    // How many of them are folders; empty when only the focused item is meant.
    std::optional<qint64> selectedFolders() const;
    // Selects the items called `names` (the first one focused) once the list shows them: the
    // folder is read again; names that appear within a few seconds are selected.
    void selectNamesWhenShown(const QStringList &names);

    // F2, or a slow second click on the name (task 022): the editor over the name of the
    // focused item. Shift+F2, or a slow click on the extension (task 034): the same, with the
    // extension selected.
    void startRename(RenameEditor::Select select = RenameEditor::Select::Base);
    // F7, Ctrl+Shift+N and the menu: "New folder" in the shown folder, selected, with the editor open.
    void createItem(FileAction action);
    // Shift+F7, Shift+F4 and the menu (task 034): the editor in a placeholder row above the rows,
    // with "New file.txt" and the part before ".txt" selected. The file is created only on Enter,
    // by the name as it is typed; Escape or leaving the editor creates nothing.
    void startNewFile();
    // The open editor, or nullptr.
    RenameEditor *renameEditor() const;
    // F5 with the same folder in both panes (task 024): asks over the list for the name of the
    // copy of `source`.
    void askCopyName(const QString &source);
    // The open question, or nullptr.
    CopyNameBox *copyNameBox() const;
    // Ends an open edit as a click elsewhere does (before another command).
    void finishRename();

signals:
    // Files were dragged into this pane and dropped (task 031).
    void dropped(const core::PasteResult &result);
    // What was done or not (`bad`), for the window status bar.
    void notice(const QString &text, bool bad);
    // The name for the copy of `source` was given.
    void copyNamed(const QString &source, const QString &name);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void refreshList();
    void closeCopyName();
    void selectWaitingNames();
    QString m_viewerStatus;
    void refreshStatus();
    // At most ten times a second, however fast the selection changes (a rubber band).
    void refreshStatusSoon();
    void startRenameAt(const QModelIndex &index, RenameEditor::Select select = RenameEditor::Select::Base);
    // Enter in the editor of a new file.
    void createNamedFile(const QString &name);
    // The new name was given with Enter, or the edit was left (`leaving`).
    void renameTo(const QString &name, bool leaving);
    // A press, release or key in the list views, for the slow second click.
    void followSlowClick(QObject *watched, QEvent *event);
    // The mouse drags the selected items out of the list, seized at `row` (task 031).
    void startDrag(int row);
    // The mouse drags the folder of a tree node out of the tree (task 032).
    void startTreeDrag(const QModelIndex &index);
    void refreshTree();
    void refreshNavigation();
    void refreshNotice();
    void refreshRefreshButton();
    void refreshSearch();
    // The text of the pane status bar for search results; empty when the tab shows its folder.
    QString searchStatus() const;
    // The text shown in place of the empty list when the filter or the search found nothing.
    QString nothingFoundText() const;
    // A double click on the Folder cell of a search result: its folder in a new tab next to this
    // one, the item selected.
    void openResultFolder(int row);
    void runNavigationAction(int action);
    void showHistoryMenu();
    // The drop-down of address segment `index`, under its arrow.
    void showSegmentDropDown(int index);
    // The list of the segments hidden behind «.
    void showHiddenSegmentsMenu();
    // The global point under the address field at `segmentBarX` of the segment bar.
    QPoint belowAddress(int segmentBarX) const;
    // A press that closed a popup is sent again to the widget under it: a press on the arrow
    // (or «) of the popup that has just closed must not open it again.
    bool isReplayOfClosingPress(int which) const;
    void notePopupClosed(int which);
    void submitAddress(const QString &text);
    // Mouse presses on the list and tree viewports: see the comment in the .cpp file.
    bool filterViewportPress(QWidget *viewport, QMouseEvent *event);
    // The tree's width: the user's, or automatic (the names, at most a third of the pane).
    void applyTreeWidth();
    void showView(QAbstractItemView *view);
    void refreshTabs();
    // Opens a folder where `openIn` says.
    void openPath(const QString &path, OpenIn openIn);
    // Opens a place of the history journal where `openIn` says (a vanished folder: its parent).
    void openHistoryPlace(const QString &path, OpenIn openIn);
    // The standard Yes / No question, then the journal and its file are cleared.
    void askClearHistory();
    // The list under the address field follows the typed text.
    void updateTypingList(const QString &text);
    void closeTypingList();
    QLabel *addPart(QLayout *layout, int stretch = 0);
    bool isActive() const;
    QString sideName() const;

    core::WindowLayoutState &m_state;
    core::PaneList &m_list;
    core::PaneTree &m_tree;
    core::HistoryStore &m_history;
    core::FileActions &m_actions;
    core::FileOpener &m_opener;
    core::PaneSide m_side;
    core::PaneNavigator m_navigator;
    QLabel *m_places = nullptr;
    TabBar *m_tabBar = nullptr;
    QToolButton *m_allTabsButton = nullptr;
    QPointer<TabListPopup> m_tabListPopup;
    // A press the pane used (Ctrl+click, middle click on a folder): its release and
    // double-click are not passed to the view either.
    Qt::MouseButton m_usedPress = Qt::NoButton;
    TreeButton *m_treeButton = nullptr;
    NavigationButton *m_backButton = nullptr;
    NavigationButton *m_forwardButton = nullptr;
    NavigationButton *m_upButton = nullptr;
    AddressField *m_address = nullptr;
    QToolButton *m_historyButton = nullptr;
    SearchButton *m_searchButton = nullptr;
    SearchRow *m_searchRow = nullptr;
    QPointer<FilterPopup> m_filterPopup;
    Spinner *m_spinner = nullptr;
    QPointer<HistoryPopup> m_historyPopup;
    QPointer<HistoryPopup> m_typingList;
    QPointer<FolderPopup> m_folderPopup;
    int m_closedPopup = -1; // segment index, or kOverflowPopup
    QElapsedTimer m_popupClosedClock;
    // The last left press on a list or tree viewport (for the same-time double-click).
    QPointer<QWidget> m_pressViewport;
    quint64 m_pressTimestamp = 0;
    QPoint m_pressPosition;
    QElapsedTimer m_pressClock;
    QSplitter *m_body = nullptr;
    FolderTreeView *m_treeView = nullptr;
    QStackedWidget *m_listArea = nullptr;
    FileListView *m_listView = nullptr;
    IconListView *m_iconView = nullptr;
    QLabel *m_listMessage = nullptr;
    QLabel *m_status = nullptr;
    QTimer m_statusPause; // since the last update for a changed selection
    bool m_statusOutdated = false;
    RefreshButton *m_refreshButton = nullptr;
    ViewModeButton *m_viewModeButton = nullptr;
    QWidget *m_noticeBar = nullptr;
    QLabel *m_noticeText = nullptr;
    // Names to select when the list shows them (selectNamesWhenShown), until the clock runs out.
    QStringList m_namesToSelect;
    QElapsedTimer m_selectClock;
    QPointer<RenameEditor> m_renameEditor;
    QPointer<CopyNameBox> m_copyNameBox;
    QString m_renameFolder; // the folder of the edited item
    QString m_newItem;      // just created: edited once the list shows it
    bool m_renamesNewItem = false;
    QString m_newFileName; // the first name in the editor of a new file: numbered when it is taken
    // The slow second click: the name pressed, and the wait that tells it from a double-click.
    QPersistentModelIndex m_slowClick;
    QPoint m_slowClickPosition;
    RenameEditor::Select m_slowClickSelect = RenameEditor::Select::Base; // on the name or the extension
    QTimer m_slowClickTimer;
    QElapsedTimer m_listFocusClock; // since the keyboard came to the list
};

} // namespace duo::app
