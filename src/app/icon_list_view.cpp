#include "icon_list_view.h"

#include <QApplication>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextLayout>

#include "cell_pixmap_cache.h"
#include "list_icons.h"
#include "selection_look.h"

#include <algorithm>

namespace duo::app {

namespace {

using core::FileListModel;

constexpr int kIconSize = 48;   // logical pixels; Qt scales them with the screen
constexpr int kTilePadding = 4; // around the icon and the text, inside the tile
constexpr int kTileSpacing = 4; // between tiles

// The width of the name under the icon, from the font: about 13 average characters.
int tileTextWidth(const QFontMetrics &metrics)
{
    return std::max(kIconSize + 32, metrics.horizontalAdvance(QLatin1Char('x')) * 13);
}

QSize tileSize(const QFontMetrics &metrics)
{
    // Room for the style's text margins on both sides.
    const int width = tileTextWidth(metrics) + 4 * kTilePadding;
    const int height = kTilePadding + kIconSize + kTilePadding + 2 * metrics.lineSpacing()
                       + 2 * kTilePadding;
    return {width, height};
}

void setUpTile(QStyleOptionViewItem &tile, const QModelIndex &index)
{
    const bool folder = index.data(FileListModel::IsFolderRole).toBool();
    tile.icon = folder ? listIcons().folder : listIcons().file;
    tile.features |= QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasDecoration
                     | QStyleOptionViewItem::WrapText;
    tile.decorationSize = QSize(kIconSize, kIconSize);
    tile.decorationPosition = QStyleOptionViewItem::Top;
    tile.decorationAlignment = Qt::AlignHCenter | Qt::AlignTop;
    tile.displayAlignment = Qt::AlignHCenter | Qt::AlignTop;
    tile.textElideMode = Qt::ElideNone; // tileText() has elided already
    tile.viewItemPosition = QStyleOptionViewItem::OnlyOne;
    // A tile has no Ext column: the whole name with its extension.
    tile.text = tileText(index.data(FileListModel::FullNameRole).toString(), tile.font,
                         tileTextWidth(tile.fontMetrics));
}

// Draws a tile through the style, as the table draws its rows (selection and hover look the
// same in both views, in Light and Dark): the icon on top, the two-line name under it.
// Through the cell picture cache (a window resize repaints all tiles in every frame).
class TileDelegate : public QStyledItemDelegate
{
public:
    TileDelegate(CellPixmapCache &cache, QObject *parent)
        : QStyledItemDelegate(parent)
        , m_cache(cache)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return tileSize(option.fontMetrics);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &given,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem option = given;
        const auto *model = static_cast<const FileListModel *>(index.model());
        const bool selected = model->isRowSelected(index.row());
        option.state.setFlag(QStyle::State_Selected, selected);
        if (selected)
            paintSelectedBack(painter, option.rect, option.palette);
        // Over the picture, so the cache keeps one for both looks.
        const qreal opacity = painter->opacity();
        if (model->isRowCut(index.row()))
            painter->setOpacity(opacity * kCutOpacity);
        if (const std::optional<core::NameMatcher::Part> part = model->matchedPart(index.row())) {
            paintMarked(painter, option, index, *part); // not cached: it changes with every key
        } else {
            m_cache.paint(painter, option, index, [&](QPainter *target) {
                QStyleOptionViewItem tile = option;
                initStyleOption(&tile, index);
                setUpTile(tile, index);
                const QWidget *widget = option.widget;
                QStyle *style = widget ? widget->style() : QApplication::style();
                style->drawControl(QStyle::CE_ItemViewItem, &tile, target, widget);
            });
        }
        painter->setOpacity(opacity);
        if (option.state & QStyle::State_HasFocus)
            paintFocusFrame(painter, option.rect, option.palette);
        const auto *view = static_cast<const IconListView *>(option.widget);
        if (view && index.row() == view->dropRow())
            paintDropTarget(painter, option.rect, option.palette);
    }

private:
    // The tile as the style draws it, without its text; then the two lines of the name with the
    // part the search text was found in drawn in the accent colour and underlined, as the table
    // does (task 036).
    void paintMarked(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index,
                     core::NameMatcher::Part part) const
    {
        QStyleOptionViewItem tile = option;
        initStyleOption(&tile, index);
        setUpTile(tile, index);
        const QString text = tile.text;
        tile.text.clear();
        const QWidget *widget = option.widget;
        QStyle *style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &tile, painter, widget);
        tile.text = text;
        const QRect area = style->subElementRect(QStyle::SE_ItemViewItemText, &tile, widget);

        const QString name = index.data(FileListModel::FullNameRole).toString();
        const bool selected = tile.state.testFlag(QStyle::State_Selected);
        const QColor plain = tile.palette.color(QPalette::Normal, selected ? QPalette::HighlightedText : QPalette::Text);
        const QColor accent = selected ? plain : tile.palette.color(QPalette::Normal, QPalette::Accent);
        const QStringList lines = text.split(QLatin1Char('\n'));
        // Where each shown character comes from in the name (-1 for the … of an elided line).
        qsizetype lineStart = 0;
        painter->save();
        painter->setClipRect(area);
        const QFontMetrics metrics(tile.font);
        for (int l = 0; l < lines.size(); ++l) {
            const QString &line = lines[l];
            if (l > 0) {
                lineStart = lines[0].size();
                while (lineStart < name.size() && name[lineStart].isSpace())
                    ++lineStart; // the space the line broke at
            }
            const qsizetype restSize = name.size() - lineStart;
            const qsizetype ellipsis = l > 0 ? line.indexOf(QChar(0x2026)) : -1;
            const bool elided = l > 0 && ellipsis >= 0 && line.size() != restSize;
            const auto source = [&](qsizetype p) -> qsizetype {
                if (!elided || p < ellipsis)
                    return lineStart + p;
                if (p == ellipsis)
                    return -1;
                return lineStart + restSize - (line.size() - p);
            };
            const auto marked = [&](qsizetype p) {
                const qsizetype at = source(p);
                return at >= part.start && at < part.start + part.length;
            };
            int x = area.left() + (area.width() - metrics.horizontalAdvance(line)) / 2;
            const int y = area.top() + l * metrics.lineSpacing();
            qsizetype from = 0;
            while (from < line.size()) {
                const bool mark = marked(from);
                qsizetype to = from + 1;
                while (to < line.size() && marked(to) == mark)
                    ++to;
                const QString piece = line.mid(from, to - from);
                QFont font = tile.font;
                font.setUnderline(mark);
                painter->setFont(font);
                painter->setPen(mark ? accent : plain);
                const int width = QFontMetrics(font).horizontalAdvance(piece);
                painter->drawText(QRect(x, y, width + 1, metrics.lineSpacing()), Qt::AlignLeft | Qt::AlignTop, piece);
                x += width;
                from = to;
            }
        }
        painter->restore();
    }

    CellPixmapCache &m_cache;
};

} // namespace

QString tileText(const QString &name, const QFont &font, int width)
{
    QTextLayout layout(name, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    QTextLine first = layout.createLine();
    if (!first.isValid()) {
        layout.endLayout();
        return name;
    }
    first.setLineWidth(width);
    const int firstEnd = first.textStart() + first.textLength();
    layout.endLayout();
    if (firstEnd >= name.size())
        return name;

    QString head = name.left(firstEnd);
    while (head.size() > 1 && head.back().isSpace()) // the space the line broke at
        head.chop(1);
    const QString rest = name.mid(firstEnd);
    return head + QLatin1Char('\n') + QFontMetrics(font).elidedText(rest, Qt::ElideMiddle, width);
}

IconListView::IconListView(core::PaneList &list, QWidget *parent)
    : SelectingView(list, core::ViewMode::Icons, static_cast<int>(core::FileListColumn::Name), parent)
{
    // ListMode with wrapping, not IconMode: the same grid of tiles, left to right, then
    // down, but the layout is a list of flow positions instead of IconMode's per-item
    // rectangles in a BSP tree (see reports/009.md for the measured difference).
    setViewMode(QListView::ListMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setLayoutMode(QListView::SinglePass);
    setUniformItemSizes(true); // one tile size: the view never measures tiles one by one
    setSpacing(kTileSpacing / 2);
    setIconSize(QSize(kIconSize, kIconSize));
    setWordWrap(true);
    setTextElideMode(Qt::ElideMiddle);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setDragEnabled(false);
    listIcons(); // see listIcons()
    m_cellCache = new CellPixmapCache(*this);
    setItemDelegate(new TileDelegate(*m_cellCache, this));
    setModel(m_list.model());
    setModelColumn(static_cast<int>(core::FileListColumn::Name));
    verticalScrollBar()->setSingleStep(tileSize(fontMetrics()).height() / 3);

    connectSelection();
    connect(m_list.model(), &QAbstractItemModel::modelReset, this, &IconListView::restoreFocus);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        if (m_list.viewMode() == core::ViewMode::Icons)
            m_list.setScrollOffset(value);
    });
    connect(m_list.model(), &core::FileListModel::refreshed, this, &IconListView::followRefresh);

    restoreFocus();
}

QRect IconListView::nameTextRect(const QModelIndex &index) const
{
    QStyleOptionViewItem tile;
    tile.initFrom(this);
    tile.widget = this;
    tile.font = font();
    tile.fontMetrics = fontMetrics();
    tile.rect = visualRect(index);
    setUpTile(tile, index);
    const QRect text = style()->subElementRect(QStyle::SE_ItemViewItemText, &tile, this);
    const int lines = static_cast<int>(tile.text.count(QLatin1Char('\n'))) + 1;
    return {tile.rect.left() + kTilePadding, text.top() - 1, tile.rect.width() - 2 * kTilePadding,
            lines * fontMetrics().lineSpacing() + 2};
}

void IconListView::followRefresh()
{
    if (m_list.viewMode() != core::ViewMode::Icons)
        return;
    withoutScrolling([this] { followSelection(); });
}

void IconListView::restoreFocus()
{
    // While the table is shown this view is hidden and not laid out: no work for it until it
    // is shown (the pane calls this again then).
    if (m_list.viewMode() != core::ViewMode::Icons)
        return;
    const int row = m_list.model()->focusedRow();
    followSelection();
    if (row >= 0) {
        const QModelIndex index = model()->index(row, modelColumn());
        // Back on a tab: its own scroll position (once the rows are laid out).
        if (const std::optional<int> offset = m_list.takeScrollToRestore()) {
            executeDelayedItemsLayout();
            verticalScrollBar()->setValue(*offset);
        } else {
            scrollTo(index, row == 0 ? QAbstractItemView::PositionAtTop
                                     : QAbstractItemView::EnsureVisible);
        }
    }
}

} // namespace duo::app

namespace duo::app {

// QListView lays out all tiles again after every change of its width: one pass over all rows
// (about 5 ms for 101,000 tiles), which Qt runs in the next paint of the view, so during a
// window resize in every frame. But in this layout (left to right, wrapping, one tile size)
// a tile's place depends only on the number of tiles per row. While that number stays the
// same, the last layout is still exact and only the contents width follows the view; a new
// layout is made (in the same frame, so the tiles move with the window edge) only when the
// number changes.

// The width QListView lays the tiles out in (QListViewPrivate::prepareItemsLayout, Qt 6):
// the largest viewport width, less room for the vertical scroll bar.
int IconListView::layoutWidth() const
{
    const QScrollBar *bar = verticalScrollBar();
    int margin = 0;
    if (verticalScrollBarPolicy() == Qt::ScrollBarAsNeeded
        && !style()->pixelMetric(QStyle::PM_ScrollView_ScrollBarOverlap, nullptr, bar)) {
        margin = style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, bar);
        if (style()->styleHint(QStyle::SH_ScrollView_FrameOnlyAroundContents, nullptr, this)) {
            QStyleOption option;
            option.initFrom(this);
            margin += style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &option, this) * 2;
        }
    }
    return maximumViewportSize().width() - margin;
}

// Tiles per row for a layout width (QListModeViewBase::doStaticLayout, Qt 6): the tile in
// column k starts at s + k * (w + 2s) and a new row starts when its start + w + s reaches
// the layout width (s: spacing, w: tile width). 0 when not even one tile fits.
int IconListView::tilesPerRow(int width) const
{
    const int s = spacing();
    const int w = tileSize(fontMetrics()).width();
    const int room = width - w - 2 * s; // the tile in column k fits while k * (w + 2s) < room
    return room <= 0 ? 0 : (room - 1) / (w + 2 * s) + 1;
}

QList<core::FileListModel::RowRun> IconListView::rowsIn(const QRect &area) const
{
    const int tiles = m_list.model()->rowCount();
    if (tiles == 0)
        return {};
    // The first tile and the steps of the grid (see tilesPerRow).
    const int perRow = std::max(1, tilesPerRow(m_laidOutWidth));
    const QSize tile = tileSize(fontMetrics());
    const int stepX = tile.width() + 2 * spacing();
    const int stepY = tile.height() + 2 * spacing();
    const QPoint origin = visualRect(model()->index(0, modelColumn())).topLeft()
                          + QPoint(horizontalOffset(), verticalOffset());
    const QRect touched = area.translated(-origin);
    if (touched.right() < 0 || touched.bottom() < 0)
        return {};
    // The first column or line whose tile, not only the space after it, is touched.
    const auto firstTouched = [](int from, int step, int size) {
        return from <= 0 ? 0 : from / step + (from % step >= size ? 1 : 0);
    };
    const int firstColumn = firstTouched(touched.left(), stepX, tile.width());
    const int lastColumn = std::min(touched.right() / stepX, perRow - 1);
    const int firstLine = firstTouched(touched.top(), stepY, tile.height());
    const int lastLine = std::min(touched.bottom() / stepY, (tiles - 1) / perRow);
    QList<core::FileListModel::RowRun> runs;
    for (int line = firstLine; line <= lastLine && firstColumn <= lastColumn; ++line) {
        const int first = line * perRow + firstColumn;
        if (first < tiles)
            runs.append({first, std::min(line * perRow + lastColumn, tiles - 1)});
    }
    return runs;
}

void IconListView::doItemsLayout()
{
    QListView::doItemsLayout();
    m_laidOutWidth = layoutWidth();
}

void IconListView::resizeEvent(QResizeEvent *event)
{
    m_cellCache->viewResized();
    if (!isVisible()) {
        QListView::resizeEvent(event); // laid out when shown
        return;
    }
    const int width = layoutWidth();
    const int perRow = tilesPerRow(width);
    const int rows = model() ? model()->rowCount(rootIndex()) : 0;
    // Kept only with more than one row: then the contents are as wide as the layout width;
    // with one row they end at the last tile, which a new layout finds (cheap: few tiles).
    if (m_laidOutWidth >= 0 && perRow > 0 && perRow == tilesPerRow(m_laidOutWidth)
        && rows > perRow) {
        resizeContents(width - 1, contentsSize().height()); // as the layout would set it
        m_laidOutWidth = width;
        QAbstractItemView::resizeEvent(event); // scroll bars, no new layout
        return;
    }
    QListView::resizeEvent(event); // asks for a new layout
    executeDelayedItemsLayout();   // now, so the tiles move in this frame
}

} // namespace duo::app
