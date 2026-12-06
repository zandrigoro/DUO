#pragma once

#include <QWidget>

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"

class QAbstractItemView;
class QLabel;
class QStackedWidget;

namespace duo::app {

class FileListView;
class IconListView;
class ViewModeButton;

// One pane: labelled placeholder parts ("Places | Mine", tab row, navigation row, tree),
// the file list of the active tab (table or icons, one model) and the pane status bar with
// the view mode button.
// Shows the Core state of its side; holds no copy.
// A mouse press anywhere in the pane, or focus in its list, makes it the active pane.
class PaneWidget : public QWidget
{
    Q_OBJECT

public:
    PaneWidget(core::WindowLayoutState &state, core::PaneList &list, QWidget *parent = nullptr);

    FileListView *listView() const { return m_listView; }
    IconListView *iconView() const { return m_iconView; }
    // The view of the active tab's mode (table or icons).
    QAbstractItemView *currentView() const;
    ViewModeButton *viewModeButton() const { return m_viewModeButton; }

    // Reads the state again and updates the texts and the active border.
    void refresh();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void refreshList();
    void showView(QAbstractItemView *view);
    QLabel *addPart(QLayout *layout, int stretch = 0);
    bool isActive() const;
    QString sideName() const;

    core::WindowLayoutState &m_state;
    core::PaneList &m_list;
    core::PaneSide m_side;
    QLabel *m_places = nullptr;
    QLabel *m_tabs = nullptr;
    QLabel *m_navigation = nullptr;
    QLabel *m_tree = nullptr;
    QStackedWidget *m_listArea = nullptr;
    FileListView *m_listView = nullptr;
    IconListView *m_iconView = nullptr;
    QLabel *m_listMessage = nullptr;
    QLabel *m_status = nullptr;
    ViewModeButton *m_viewModeButton = nullptr;
};

} // namespace duo::app
