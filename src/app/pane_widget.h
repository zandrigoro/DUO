#pragma once

#include <QWidget>

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/tree/pane_tree.h"

class QAbstractItemView;
class QLabel;
class QSplitter;
class QStackedWidget;

namespace duo::app {

class FileListView;
class FolderTreeView;
class IconListView;
class TreeButton;
class ViewModeButton;

// One pane: labelled placeholder parts ("Places | Mine", tab row, the rest of the navigation
// row), the tree toggle ☷, the folder tree (when shown) and the file list of the active tab
// (table or icons, one model) side by side in a splitter, and the pane status bar with the
// view mode button.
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
    FolderTreeView *treeView() const { return m_treeView; }
    TreeButton *treeButton() const { return m_treeButton; }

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
    QLabel *m_places = nullptr;
    QLabel *m_tabs = nullptr;
    QLabel *m_navigation = nullptr;
    TreeButton *m_treeButton = nullptr;
    QSplitter *m_body = nullptr;
    FolderTreeView *m_treeView = nullptr;
    QStackedWidget *m_listArea = nullptr;
    FileListView *m_listView = nullptr;
    IconListView *m_iconView = nullptr;
    QLabel *m_listMessage = nullptr;
    QLabel *m_status = nullptr;
    ViewModeButton *m_viewModeButton = nullptr;
};

} // namespace duo::app
