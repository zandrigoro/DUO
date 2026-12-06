#pragma once

#include <QListView>

#include "duo/core/list/pane_list.h"

namespace duo::app {

// The icon view (tiles) of one pane's list over the same Core FileListModel as the table:
// the same rows, sort and "Show hidden". Tiles in a grid, left to right, then down: a generic
// folder or file icon of 48 px (logical, scaled with the screen) and the name under it, up to
// two lines, elided in the middle when longer. One tile size for all, no per-item widgets.
// Single selection; the focused object is kept in Core (FileListModel::focusedRow).
class IconListView : public QListView
{
    Q_OBJECT

public:
    explicit IconListView(core::PaneList &list, QWidget *parent = nullptr);

    // Puts the selection on the model's focused row and keeps it in view. Does nothing while
    // the view is hidden (the table is shown): the pane calls it when it shows the icons.
    void restoreFocus();

private:
    core::PaneList &m_list;
    bool m_restoringFocus = false;
};

// The name of a tile in at most two lines of `width` (separated by '\n'): the first line as
// the text wraps, the rest on the second line, elided in the middle when it does not fit (so
// the end of the name, with its extension, stays visible).
QString tileText(const QString &name, const QFont &font, int width);

} // namespace duo::app
