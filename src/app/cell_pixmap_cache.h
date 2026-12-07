#pragma once

#include <QCache>
#include <QObject>
#include <QPixmap>

#include <functional>

class QAbstractItemModel;
class QAbstractItemView;
class QModelIndex;
class QPainter;
class QStyleOptionViewItem;

namespace duo::app {

// Pictures of list cells (table cells and tiles), drawn once and reused while the view
// changes size.
//
// During a window resize Qt repaints every visible cell in every frame, but a cell does not
// change: the table's columns keep their width and a tile only moves. Drawing a cell through
// the style lays its text out twice each time; copying a picture of it is many times cheaper.
//
// The key is the cell (row, column, and the model's internal id: a node of a tree) and what the view adds to its look (size, state,
// position in the row, screen scale, palette). The pictures are dropped when the model's rows or
// texts change and when the view's font, style or palette changes, so an entry is never
// out of date; a cached cell is drawn without asking the model for its data. Only plain
// cells are kept: a selected, focused or hovered cell is always drawn directly. Drawing a new cell into the cache costs about as much as drawing
// it directly (measured), so the cache is always on; it holds at most twice the pixels of the
// view's visible area (least recently used cells go first) and is emptied while the view is
// hidden.
class CellPixmapCache : public QObject
{
public:
    explicit CellPixmapCache(QAbstractItemView &view);

    // Sets the size limit for the view's new size (call from the view's resizeEvent() and
    // when the width of its content changes).
    void viewResized();

    // Draws the cell `index` with the view's `option` (before the delegate adds the cell's
    // data): from the cache when it is there, else with draw(), which paints the cell on the
    // painter it gets, as the delegate would. A cell that is not plain is always drawn.
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index,
               const std::function<void(QPainter *)> &draw);

    struct Key
    {
        int row = 0;
        int column = 0;
        quintptr id = 0; // QModelIndex::internalId(): tells apart rows of different parents
        int width = 0;
        int height = 0;
        int state = 0;
        int position = 0;
        qreal ratio = 1;
        qint64 palette = 0; // QPalette::cacheKey()
        bool operator==(const Key &) const = default;
    };

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void watchModel(const QAbstractItemModel *model);

    QAbstractItemView &m_view;
    const QAbstractItemModel *m_model = nullptr;
    QCache<Key, QPixmap> m_pixmaps; // cost: kilobytes
};

size_t qHash(const CellPixmapCache::Key &key, size_t seed = 0) noexcept;

} // namespace duo::app
