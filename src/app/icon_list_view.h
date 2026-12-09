#pragma once

#include <QListView>

#include "duo/core/list/pane_list.h"
#include "selecting_view.h"

namespace duo::app {

class CellPixmapCache;

// The icon view (tiles) of one pane's list over the same Core FileListModel as the table:
// the same rows, sort and "Show hidden". Tiles in a grid, left to right, then down: a generic
// folder or file icon of 48 px (logical, scaled with the screen) and the name under it, up to
// two lines, elided in the middle when longer. One tile size for all, no per-item widgets.
// The selection and the focused object are kept in Core (SelectingView).
class IconListView : public SelectingView<QListView>
{
    Q_OBJECT

public:
    explicit IconListView(core::PaneList &list, QWidget *parent = nullptr);

    // Shows the model's selection and focused row and keeps that row in view. Does nothing while
    // the view is hidden (the table is shown): the pane calls it when it shows the icons.
    void restoreFocus();
    // The place of the drawn name of tile `index` in the viewport (task 022).
    QRect nameTextRect(const QModelIndex &index) const;
    // After a refresh by difference: the selection and the current row follow the model, without
    // scrolling (the rows above may have changed; the view keeps its place).
    void followRefresh();

    void doItemsLayout() override;

protected:
    void resizeEvent(QResizeEvent *event) override;
    QList<core::FileListModel::RowRun> rowsIn(const QRect &area) const override;

private:
    int layoutWidth() const;
    int tilesPerRow(int layoutWidth) const;

    CellPixmapCache *m_cellCache = nullptr; // see CellPixmapCache
    int m_laidOutWidth = -1; // layout width of the last full layout of the tiles
};

// The name of a tile in at most two lines of `width` (separated by '\n'): the first line as
// the text wraps, the rest on the second line, elided in the middle when it does not fit (so
// the end of the name, with its extension, stays visible).
QString tileText(const QString &name, const QFont &font, int width);

} // namespace duo::app
