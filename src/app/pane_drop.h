#pragma once

#include <QMimeData>
#include <QObject>
#include <QPointer>

#include "duo/core/actions/file_drag.h"
#include "duo/core/list/pane_list.h"

class QAbstractItemView;
class QDropEvent;
class QPixmap;

namespace duo::app {

class DropHint;
class FileListView;
class IconListView;

// Files dragged over the list of a pane (task 031), from DUO or another program: over a folder they
// would go into it (its row or tile is highlighted), anywhere else into the folder the pane shows. The
// hint at the mouse says what a drop does. What is allowed is decided in Core (FileDrag).
class PaneDrop : public QObject
{
    Q_OBJECT

public:
    PaneDrop(core::PaneList &list, core::FileDrag &drag, FileListView &table, IconListView &icons,
             QObject *parent);

signals:
    // Files were dropped; the result is not Started when there was nothing to start.
    void dropped(const core::PasteResult &result);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Place
    {
        QString folder;
        int row = -1;      // of the folder, when it is one in the list
        core::DropEffect effect = core::DropEffect::None;
    };
    Place placeFor(const QDropEvent &event);
    void show(const QDropEvent &event, const Place &place);
    void end();
    QAbstractItemView *view() const;
    void setDropRow(int row);

    core::PaneList &m_list;
    core::FileDrag &m_drag;
    FileListView &m_table;
    IconListView &m_icons;
    QPointer<DropHint> m_hint;
    QPointer<const QMimeData> m_data; // of the drag over the list
};

// The picture at the mouse: the icon of the item it seized and, for several, their number.
QPixmap dragPicture(bool isFolder, qsizetype count, const QWidget &widget);

} // namespace duo::app
