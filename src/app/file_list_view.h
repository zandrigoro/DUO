#pragma once

#include <QTreeView>

#include "duo/core/list/pane_list.h"
#include "selecting_view.h"

namespace duo::app {

class CellPixmapCache;
class ColumnMenu;

// The table view of one pane's list over the Core FileListModel. A flat QTreeView: uniform
// row heights, no per-row widgets, no word wrap, whole rows selected (SelectingView). It shows the
// columns of the active tab (which, in which order, how wide) from Core; a header click sorts
// through Core; resizing and moving columns and the column menu go to Core.
//
// QTreeView, not QTableView: QTableView was a little faster in the list probe (sort 13 ms
// instead of 17 ms, scroll frames 6 ms instead of 7 ms, both far under the limits), but the
// windows11 style draws a QTableView selection cell by cell, and QTableView moves by cells.
// See reports/008.md.
class FileListView : public SelectingView<QTreeView>
{
    Q_OBJECT

public:
    explicit FileListView(core::PaneList &list, QWidget *parent = nullptr);

    // The column widths used while the tab has none of its own.
    int defaultColumnWidth(core::FileListColumn column) const;
    // The narrowest each column may be: measured from the font, the locale and the header
    // texts; given to Core (PaneList::setColumnMinimumWidth), which enforces it.
    int measuredMinimumWidth(core::FileListColumn column) const;

    // Opens the column menu at `globalPos` (the header's column button, a right-click on
    // the header). Returns the menu (it deletes itself when closed).
    ColumnMenu *openColumnMenu(const QPoint &globalPos);

    // What a click on a column header does: sort by it, or reverse it (through Core).
    void sortByHeaderSection(int section);

    // Shows the model's selection and focused row and keeps that row in view. Does nothing while
    // the view is hidden (the icon view is shown): the pane calls it when it shows the table.
    void restoreFocus();
    // The place of the drawn name of row `index` in the viewport (task 022).
    QRect nameTextRect(const QModelIndex &index) const;
    // The place of the drawn extension of row `index` in the "Ext" column; empty when the column is
    // hidden or the item has none (task 034: a slow click there changes the extension).
    QRect extTextRect(const QModelIndex &index) const;
    // Where the name goes in a placeholder row of `height` above the rows (task 034), in that row.
    QRect placeholderNameRect(int height) const;
    // The height of one row.
    int oneRowHeight() const;
    // After a refresh by difference: the selection and the current row follow the model, without
    // scrolling (the rows above may have changed; the view keeps its place).
    void followRefresh();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void drawRow(QPainter *painter, const QStyleOptionViewItem &option,
                 const QModelIndex &index) const override;
    QList<core::FileListModel::RowRun> rowsIn(const QRect &area) const override;

private:
    void applyView();
    void updateMinimumWidths();

    CellPixmapCache *m_cellCache = nullptr; // see CellPixmapCache
    bool m_applyingView = false;
};

} // namespace duo::app
