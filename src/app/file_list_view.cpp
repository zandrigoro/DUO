#include "file_list_view.h"

#include <QApplication>
#include <QDateTime>
#include <QHeaderView>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>

#include "cell_pixmap_cache.h"
#include "list_icons.h"

namespace duo::app {

namespace {

using core::FileListColumn;
using core::FileListModel;

// Adds the generic folder or file icon to the Name column.
// System file icons come later through the Platform layer.
// Cells are drawn through the style as QStyledItemDelegate does, through the cell picture
// cache (a window resize repaints all of them in every frame).
class FileListDelegate : public QStyledItemDelegate
{
public:
    FileListDelegate(CellPixmapCache &cache, QObject *parent)
        : QStyledItemDelegate(parent)
        , m_cache(cache)
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        m_cache.paint(painter, option, index, [&](QPainter *target) {
            QStyleOptionViewItem cell = option;
            initStyleOption(&cell, index);
            const QWidget *widget = option.widget;
            QStyle *style = widget ? widget->style() : QApplication::style();
            style->drawControl(QStyle::CE_ItemViewItem, &cell, target, widget);
        });
    }

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (index.column() != static_cast<int>(FileListColumn::Name))
            return;
        const bool folder = index.data(FileListModel::IsFolderRole).toBool();
        option->icon = folder ? listIcons().folder : listIcons().file;
        option->features |= QStyleOptionViewItem::HasDecoration;
        option->decorationSize = QSize(16, 16);
    }

private:
    CellPixmapCache &m_cache;
};

// The column header with our own sort mark: Qt 6.12's windows11 style draws no sort
// indicator, and other styles draw it in different places. A small chevron at the top
// centre of the sorted column (as in Windows Explorer), pointing up for ascending and down
// for descending, in the header's text colour, so it follows Light and Dark on every OS.
class FileListHeader : public QHeaderView
{
public:
    explicit FileListHeader(QWidget *parent)
        : QHeaderView(Qt::Horizontal, parent)
    {
        setSortIndicatorShown(false); // the style's own indicator, where it has one
    }

protected:
    void paintSection(QPainter *painter, const QRect &rect, int logicalIndex) const override
    {
        QHeaderView::paintSection(painter, rect, logicalIndex);
        if (logicalIndex != sortIndicatorSection() || rect.width() < 12)
            return;
        const qreal halfWidth = 3.5;
        const qreal height = 3.5;
        const qreal centreX = rect.center().x() + 0.5;
        const qreal top = rect.top() + 2.5;
        const bool up = sortIndicatorOrder() == Qt::AscendingOrder;
        QPainterPath chevron;
        chevron.moveTo(centreX - halfWidth, up ? top + height : top);
        chevron.lineTo(centreX, up ? top : top + height);
        chevron.lineTo(centreX + halfWidth, up ? top + height : top);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(palette().color(QPalette::ButtonText), 1.2, Qt::SolidLine,
                             Qt::RoundCap, Qt::RoundJoin));
        painter->drawPath(chevron);
        painter->restore();
    }
};

} // namespace

FileListView::FileListView(core::PaneList &list, QWidget *parent)
    : QTreeView(parent)
    , m_list(list)
{
    FileListModel *model = m_list.model();
    model->setTexts({{tr("Name"), tr("Ext", "column: file name extension"), tr("Size"),
                      tr("Modified")},
                     tr("%1 B", "file size under 1 KB, short unit as in KB and MB"),
                     tr("Size in bytes: %1")});

    // A flat list: no tree decoration, no expanding, one row height for all rows,
    // so the view never measures rows one by one.
    setIconSize(QSize(16, 16));
    setRootIsDecorated(false);
    setItemsExpandable(false);
    setExpandsOnDoubleClick(false);
    setUniformRowHeights(true);
    setAllColumnsShowFocus(true);
    setWordWrap(false);
    setTextElideMode(Qt::ElideRight);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    listIcons(); // see listIcons()
    m_cellCache = new CellPixmapCache(*this);
    setItemDelegate(new FileListDelegate(*m_cellCache, this));
    setHeader(new FileListHeader(this));
    setModel(model);

    QHeaderView *columns = header();
    columns->setStretchLastSection(false); // a stretched column would change with the window
    columns->setSectionsClickable(true);
    columns->setSectionsMovable(false);
    columns->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    // Queued: the sort resets the model; the header first finishes handling the mouse release.
    connect(columns, &QHeaderView::sectionClicked, this, &FileListView::sortByHeaderSection,
            Qt::QueuedConnection);
    connect(columns, &QHeaderView::sectionResized, this, [this](int section, int, int size) {
        if (!m_applyingView)
            m_list.setColumnWidth(static_cast<FileListColumn>(section), size);
    });
    connect(selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex &current) {
                if (!m_restoringFocus)
                    m_list.model()->setFocusedRow(current.isValid() ? current.row() : -1);
            });
    connect(model, &QAbstractItemModel::modelReset, this, &FileListView::restoreFocus);
    connect(&m_list, &core::PaneList::viewChanged, this, &FileListView::applyView);

    applyView();
    restoreFocus();
}

int FileListView::defaultColumnWidth(FileListColumn column) const
{
    // Wide enough for typical values in the current font and the system date format.
    const QFontMetrics metrics = fontMetrics();
    const int padding = 30; // text margins of the style
    switch (column) {
    case FileListColumn::Name:
        return metrics.horizontalAdvance(QLatin1Char('x')) * 28 + 16 + padding;
    case FileListColumn::Size:
        return metrics.horizontalAdvance(QLocale::system().toString(Q_INT64_C(999999999))) + padding;
    case FileListColumn::Ext:
        return metrics.horizontalAdvance(QStringLiteral("xxxxx")) + padding; // about 5 characters
    case FileListColumn::Modified:
        return metrics.horizontalAdvance(QLocale::system().toString(
                   QDateTime(QDate(2000, 12, 28), QTime(23, 59)), QLocale::ShortFormat))
               + padding;
    }
    return 100;
}

void FileListView::resizeEvent(QResizeEvent *event)
{
    QTreeView::resizeEvent(event);
    m_cellCache->viewResized();
}

void FileListView::sortByHeaderSection(int section)
{
    m_list.sortBy(static_cast<FileListColumn>(section));
    applyView(); // the header may have flipped its indicator on its own
}

void FileListView::applyView()
{
    m_applyingView = true;
    QHeaderView *columns = header();
    for (int c = 0; c < core::kFileListColumnCount; ++c) {
        const auto column = static_cast<FileListColumn>(c);
        const int width = m_list.columnWidth(column);
        const int wanted = width > 0 ? width : defaultColumnWidth(column);
        if (columns->sectionSize(c) != wanted)
            columns->resizeSection(c, wanted);
    }
    const core::SortState sort = m_list.model()->sortState();
    const auto sortColumn = core::fileListColumnFromId(sort.column).value_or(FileListColumn::Name);
    columns->setSortIndicator(static_cast<int>(sortColumn),
                              sort.direction == core::SortDirection::Ascending
                                  ? Qt::AscendingOrder
                                  : Qt::DescendingOrder);
    m_applyingView = false;
}

void FileListView::restoreFocus()
{
    // While the icons are shown this view is hidden and not laid out: no work for it until
    // it is shown (the pane calls this again then).
    if (m_list.viewMode() != core::ViewMode::Table)
        return;
    const int row = m_list.model()->focusedRow();
    m_restoringFocus = true;
    if (row < 0) {
        selectionModel()->clearCurrentIndex();
    } else {
        const QModelIndex index = model()->index(row, 0);
        selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect
                                                     | QItemSelectionModel::Rows);
        scrollTo(index, row == 0 ? QAbstractItemView::PositionAtTop
                                 : QAbstractItemView::EnsureVisible);
    }
    m_restoringFocus = false;
}

} // namespace duo::app
