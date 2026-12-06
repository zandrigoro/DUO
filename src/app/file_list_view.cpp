#include "file_list_view.h"

#include <QApplication>
#include <QDateTime>
#include <QHeaderView>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>

namespace duo::app {

namespace {

using core::FileListColumn;
using core::FileListModel;

// The generic folder and file icons, looked up once for all views. On Windows each style
// icon is a shell lookup (folder ~30 ms, file ~12 ms on a test PC). The first view's
// constructor does it, before the window is shown: done in the first paint of the rows, it
// was a UI stall of ~60 ms while a big folder was being read.
struct ListIcons
{
    QIcon folder;
    QIcon file;
};

const ListIcons &listIcons()
{
    static const ListIcons icons{QApplication::style()->standardIcon(QStyle::SP_DirIcon),
                                 QApplication::style()->standardIcon(QStyle::SP_FileIcon)};
    return icons;
}

// Adds the generic folder or file icon to the Name column.
// System file icons come later through the Platform layer.
class FileListDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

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
    model->setTexts({{tr("Name"), tr("Size"), tr("Type"), tr("Modified")},
                     tr("Folder"),
                     tr("File"),
                     [](int bytes) { return tr("%Ln byte(s)", nullptr, bytes); },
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
    setItemDelegate(new FileListDelegate(this));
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
    case FileListColumn::Type:
        return metrics.horizontalAdvance(QStringLiteral("XLSX")) + 2 * padding;
    case FileListColumn::Modified:
        return metrics.horizontalAdvance(QLocale::system().toString(
                   QDateTime(QDate(2000, 12, 28), QTime(23, 59)), QLocale::ShortFormat))
               + padding;
    }
    return 100;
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
