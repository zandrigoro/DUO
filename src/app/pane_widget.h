#pragma once

#include <QElapsedTimer>
#include <QPoint>
#include <QPointer>
#include <QWidget>

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/navigation/pane_navigator.h"
#include "duo/core/tree/pane_tree.h"

class QAbstractItemView;
class QLabel;
class QSplitter;
class QStackedWidget;

namespace duo::app {

class AddressField;
class FileListView;
class FolderPopup;
class NavigationButton;
class FolderTreeView;
class IconListView;
class RefreshButton;
class TreeButton;
class ViewModeButton;

// One pane: labelled placeholder parts ("Places | Mine", tab row), the navigation row (tree
// toggle ☷, back ←, forward →, up ↑, the address field), the folder tree (when shown) and the file list of the active tab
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
               QWidget *parent = nullptr);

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

    // Reads the state again and updates the texts and the active border.
    void refresh();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void refreshList();
    void refreshTree();
    void refreshNavigation();
    void refreshNotice();
    void refreshRefreshButton();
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
    QLabel *addPart(QLayout *layout, int stretch = 0);
    bool isActive() const;
    QString sideName() const;

    core::WindowLayoutState &m_state;
    core::PaneList &m_list;
    core::PaneTree &m_tree;
    core::PaneSide m_side;
    core::PaneNavigator m_navigator;
    QLabel *m_places = nullptr;
    QLabel *m_tabs = nullptr;
    TreeButton *m_treeButton = nullptr;
    NavigationButton *m_backButton = nullptr;
    NavigationButton *m_forwardButton = nullptr;
    NavigationButton *m_upButton = nullptr;
    AddressField *m_address = nullptr;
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
    RefreshButton *m_refreshButton = nullptr;
    ViewModeButton *m_viewModeButton = nullptr;
    QWidget *m_noticeBar = nullptr;
    QLabel *m_noticeText = nullptr;
};

} // namespace duo::app
