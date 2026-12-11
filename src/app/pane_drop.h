#pragma once

#include <QString>

#include "drop_target.h"
#include "duo/core/actions/file_drag.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/navigation/pane_navigator.h"
#include "duo/core/tree/pane_tree.h"
#include "duo/core/platform/clipboard_files.h"

class QAbstractItemView;
class QPixmap;

namespace duo::app {

class FileListView;
class FolderTreeView;
class IconListView;
class SegmentBar;
class TabBar;

// Files dragged over the list of a pane (task 031), from DUO or another program: over a folder they
// would go into it (its row or tile is highlighted), anywhere else into the folder the pane shows. The
// hint at the mouse says what a drop does. What is allowed is decided in Core (FileDrag).
class PaneDrop : public DropTarget
{
    Q_OBJECT

public:
    PaneDrop(core::PaneList &list, core::FileDrag &drag, FileListView &table, IconListView &icons,
             QObject *parent);

protected:
    Spot spotAt(QWidget &surface, const QPoint &position) override;
    void mark(const QVariant &key) override;

private:
    QAbstractItemView *view() const;

    core::PaneList &m_list;
    core::FileDrag &m_drag;
    FileListView &m_table;
    IconListView &m_icons;
};

// Files dragged over the tabs of a pane (task 032): a drop puts them into the tab's folder; held over
// a tab that is not the active one, the tab becomes the active one.
class TabDrop : public DropTarget
{
    Q_OBJECT

public:
    TabDrop(core::WindowLayoutState &state, core::PaneSide side, core::FileDrag &drag, TabBar &tabs,
            QObject *parent);

protected:
    Spot spotAt(QWidget &surface, const QPoint &position) override;
    void mark(const QVariant &key) override;
    void spring(const QVariant &key) override;

private:
    core::WindowLayoutState &m_state;
    core::PaneSide m_side;
    TabBar &m_tabs;
};

// Files dragged over the folder tree of a pane (task 032): a drop puts them into the folder of the
// node; held over a closed node, it opens.
class TreeDrop : public DropTarget
{
    Q_OBJECT

public:
    TreeDrop(core::PaneTree &tree, core::FileDrag &drag, FolderTreeView &view, QObject *parent);

protected:
    Spot spotAt(QWidget &surface, const QPoint &position) override;
    void mark(const QVariant &key) override;
    void spring(const QVariant &key) override;

private:
    core::PaneTree &m_tree;
    FolderTreeView &m_view;
};

// Files dragged over the address segments of a pane (task 032): a drop puts them into the folder of
// the segment. Its drop-down does not open.
class SegmentDrop : public DropTarget
{
    Q_OBJECT

public:
    SegmentDrop(core::PaneNavigator &navigator, core::FileDrag &drag, SegmentBar &segments, QObject *parent);

protected:
    Spot spotAt(QWidget &surface, const QPoint &position) override;
    void mark(const QVariant &key) override;

private:
    core::PaneNavigator &m_navigator;
    SegmentBar &m_segments;
};

// The picture at the mouse: the icon of the item it seized and, for several, their number.
QPixmap dragPicture(bool isFolder, qsizetype count, const QWidget &widget);

// Drags `files` out of `source` until the drag is over. The one who takes them moves them itself:
// DUO deletes nothing after a drag.
void dragFiles(QWidget &source, const core::platform::ClipboardFiles &files, bool seizedFolder);

} // namespace duo::app
