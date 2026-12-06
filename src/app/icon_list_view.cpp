#include "icon_list_view.h"

#include <QApplication>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextLayout>

#include "list_icons.h"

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

// Draws a tile through the style, as the table draws its rows (selection and hover look the
// same in both views, in Light and Dark): the icon on top, the two-line name under it.
class TileDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return tileSize(option.fontMetrics);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem tile = option;
        initStyleOption(&tile, index);
        const bool folder = index.data(FileListModel::IsFolderRole).toBool();
        tile.icon = folder ? listIcons().folder : listIcons().file;
        tile.features |= QStyleOptionViewItem::HasDecoration | QStyleOptionViewItem::WrapText;
        tile.decorationSize = QSize(kIconSize, kIconSize);
        tile.decorationPosition = QStyleOptionViewItem::Top;
        tile.decorationAlignment = Qt::AlignHCenter | Qt::AlignTop;
        tile.displayAlignment = Qt::AlignHCenter | Qt::AlignTop;
        tile.textElideMode = Qt::ElideNone; // tileText() has elided already
        tile.viewItemPosition = QStyleOptionViewItem::OnlyOne;
        // A tile has no Ext column: the whole name with its extension.
        tile.text = tileText(index.data(FileListModel::FullNameRole).toString(), tile.font,
                             tileTextWidth(tile.fontMetrics));
        const QWidget *widget = option.widget;
        QStyle *style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &tile, painter, widget);
    }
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
    : QListView(parent)
    , m_list(list)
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
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setDragEnabled(false);
    listIcons(); // see listIcons()
    setItemDelegate(new TileDelegate(this));
    setModel(m_list.model());
    setModelColumn(static_cast<int>(core::FileListColumn::Name));
    verticalScrollBar()->setSingleStep(tileSize(fontMetrics()).height() / 3);

    connect(selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex &current) {
                if (!m_restoringFocus)
                    m_list.model()->setFocusedRow(current.isValid() ? current.row() : -1);
            });
    connect(m_list.model(), &QAbstractItemModel::modelReset, this, &IconListView::restoreFocus);

    restoreFocus();
}

void IconListView::restoreFocus()
{
    // While the table is shown this view is hidden and not laid out: no work for it until it
    // is shown (the pane calls this again then).
    if (m_list.viewMode() != core::ViewMode::Icons)
        return;
    const int row = m_list.model()->focusedRow();
    m_restoringFocus = true;
    if (row < 0) {
        selectionModel()->clearCurrentIndex();
    } else {
        const QModelIndex index = model()->index(row, modelColumn());
        selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
        scrollTo(index, row == 0 ? QAbstractItemView::PositionAtTop
                                 : QAbstractItemView::EnsureVisible);
    }
    m_restoringFocus = false;
}

} // namespace duo::app
