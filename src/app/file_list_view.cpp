#include "file_list_view.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QScrollBar>
#include <QStyleOptionHeader>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolTip>

#include <algorithm>
#include <functional>
#include <limits>

#include "cell_pixmap_cache.h"
#include "column_menu.h"
#include "duo/core/list/file_list_columns.h"
#include "duo/core/platform/platform_os.h"
#include "list_icons.h"
#include "selection_look.h"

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
        // Over the picture, so the cache keeps one for both looks.
        const qreal opacity = painter->opacity();
        if (static_cast<const FileListModel *>(index.model())->isRowCut(index.row()))
            painter->setOpacity(opacity * kCutOpacity);
        const auto *model = static_cast<const FileListModel *>(index.model());
        const std::optional<QPair<qsizetype, qsizetype>> marked = markedPart(*model, index);
        if (marked) {
            paintMarked(painter, option, index, *marked);
            painter->setOpacity(opacity);
            return;
        }
        m_cache.paint(painter, option, index, [&](QPainter *target) {
            QStyleOptionViewItem cell = option;
            initStyleOption(&cell, index);
            const QWidget *widget = option.widget;
            QStyle *style = widget ? widget->style() : QApplication::style();
            style->drawControl(QStyle::CE_ItemViewItem, &cell, target, widget);
        });
        painter->setOpacity(opacity);
    }

private:
    // The part of the cell's text the search text was found in (task 035): the whole name is
    // shown in two columns, the name without the extension and the extension.
    static std::optional<QPair<qsizetype, qsizetype>> markedPart(const FileListModel &model, const QModelIndex &index)
    {
        const int column = index.column();
        if (column != static_cast<int>(FileListColumn::Name) && column != static_cast<int>(FileListColumn::Ext))
            return std::nullopt;
        const std::optional<core::NameMatcher::Part> part = model.matchedPart(index.row());
        if (!part)
            return std::nullopt;
        const qsizetype baseLength = index.siblingAtColumn(static_cast<int>(FileListColumn::Name)).data().toString().size();
        qsizetype start = part->start;
        qsizetype end = part->start + part->length;
        if (column == static_cast<int>(FileListColumn::Ext)) {
            start -= baseLength + 1; // after the dot
            end -= baseLength + 1;
        }
        const qsizetype size = index.data().toString().size();
        start = std::max<qsizetype>(start, 0);
        end = std::min(end, size);
        if (start >= end)
            return std::nullopt;
        return QPair<qsizetype, qsizetype>{start, end - start};
    }

    // The cell as the style draws it, without its text; then the text with the marked part in
    // the accent colour, underlined (not cached: it changes with every key).
    void paintMarked(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index,
                     QPair<qsizetype, qsizetype> marked) const
    {
        QStyleOptionViewItem cell = option;
        initStyleOption(&cell, index);
        const QString text = cell.text;
        cell.text.clear();
        const QWidget *widget = option.widget;
        QStyle *style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &cell, painter, widget);

        cell.text = text;
        QRect area = style->subElementRect(QStyle::SE_ItemViewItemText, &cell, widget);
        const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &cell, widget) + 1;
        area.adjust(margin, 0, -margin, 0);
        const QFontMetrics &metrics = cell.fontMetrics;
        const QString shown = metrics.elidedText(text, Qt::ElideRight, area.width());
        const bool selected = cell.state.testFlag(QStyle::State_Selected);
        const QPalette::ColorGroup group = cell.state.testFlag(QStyle::State_Enabled) ? QPalette::Normal : QPalette::Disabled;
        const QColor plain = cell.palette.color(group, selected ? QPalette::HighlightedText : QPalette::Text);
        const QColor accent = selected ? plain : cell.palette.color(group, QPalette::Accent);
        painter->save();
        painter->setClipRect(area);
        painter->setFont(cell.font);
        int x = area.left();
        const auto run = [&](qsizetype from, qsizetype to, bool mark) {
            from = std::min(from, shown.size());
            to = std::min(to, shown.size());
            if (from >= to)
                return;
            const QString piece = shown.mid(from, to - from);
            QFont font = cell.font;
            font.setUnderline(mark);
            painter->setFont(font);
            painter->setPen(mark ? accent : plain);
            const int width = QFontMetrics(font).horizontalAdvance(piece);
            painter->drawText(QRect(x, area.top(), width + 1, area.height()), Qt::AlignLeft | Qt::AlignVCenter, piece);
            x += width;
        };
        run(0, marked.first, false);
        run(marked.first, marked.first + marked.second, true);
        run(marked.first + marked.second, shown.size(), false);
        painter->restore();
    }

public:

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

// The column header.
// - Our own sort mark: Qt 6.12's windows11 style draws no sort indicator, and other styles
//   draw it in different places. A small chevron at the top centre of the sorted column (as
//   in Windows Explorer), pointing up for ascending and down for descending, in the header's
//   text colour, so it follows Light and Dark on every OS.
// - The column button: a small self-drawn icon at the left end of the Name header, above the
//   row icons (the style leaves room for it as for a header icon). A click on it, or a
//   right-click anywhere on the header, asks for the column menu (onColumnMenu).
class FileListHeader : public QHeaderView
{
public:
    std::function<void(const QPoint &globalPos)> onColumnMenu;

    explicit FileListHeader(QWidget *parent)
        : QHeaderView(Qt::Horizontal, parent)
    {
        setSortIndicatorShown(false); // the style's own indicator, where it has one
        QPixmap room(kButtonSize, kButtonSize);
        room.fill(Qt::transparent);
        m_buttonRoom = QIcon(room);
    }

protected:
    static constexpr int kButtonSize = 16;
    static constexpr int kName = static_cast<int>(FileListColumn::Name);

    void initStyleOptionForIndex(QStyleOptionHeader *option, int logicalIndex) const override
    {
        QHeaderView::initStyleOptionForIndex(option, logicalIndex);
        if (logicalIndex == kName) {
            // An empty icon: the style puts the text after it; the button is drawn there.
            option->icon = m_buttonRoom;
            option->iconAlignment = Qt::AlignLeft | Qt::AlignVCenter;
        }
    }

    // Where the button is inside the Name section `sectionRect` (as the style places an icon).
    QRect buttonRect(const QRect &sectionRect) const
    {
        QStyleOptionHeader option;
        initStyleOption(&option);
        initStyleOptionForIndex(&option, kName);
        option.rect = sectionRect;
        const QRect label = style()->subElementRect(QStyle::SE_HeaderLabel, &option, this);
        return QStyle::alignedRect(layoutDirection(), Qt::AlignLeft | Qt::AlignVCenter,
                                   QSize(kButtonSize, kButtonSize), label);
    }

    QRect buttonRect() const
    {
        if (isSectionHidden(kName))
            return {};
        return buttonRect(QRect(sectionViewportPosition(kName), 0, sectionSize(kName), height()));
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && buttonRect().contains(event->position().toPoint())) {
            const QRect button = buttonRect();
            if (onColumnMenu)
                onColumnMenu(viewport()->mapToGlobal(QPoint(button.left(), height())));
            event->accept();
            return; // not a sort click
        }
        QHeaderView::mousePressEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (onColumnMenu)
            onColumnMenu(event->globalPos());
        event->accept();
    }

    bool viewportEvent(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            const auto *help = static_cast<QHelpEvent *>(event);
            const QRect button = buttonRect();
            if (button.contains(help->pos())) {
                QToolTip::showText(help->globalPos(), FileListView::tr("Columns"), viewport(),
                                   button);
                return true;
            }
        }
        return QHeaderView::viewportEvent(event);
    }

    void paintSection(QPainter *painter, const QRect &rect, int logicalIndex) const override
    {
        QHeaderView::paintSection(painter, rect, logicalIndex);
        if (logicalIndex == kName)
            paintButton(painter, buttonRect(rect));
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

private:
    // Three columns under a title bar, in the header's text colour.
    void paintButton(QPainter *painter, const QRect &box) const
    {
        const QRectF frame = QRectF(box).adjusted(2.5, 3.5, -2.5, -3.5);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(palette().color(QPalette::ButtonText), 1.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(frame, 1.5, 1.5);
        const qreal top = frame.top() + 2.5;
        painter->drawLine(QPointF(frame.left(), top), QPointF(frame.right(), top));
        for (const qreal part : {1.0 / 3.0, 2.0 / 3.0}) {
            const qreal x = frame.left() + frame.width() * part;
            painter->drawLine(QPointF(x, top), QPointF(x, frame.bottom()));
        }
        painter->restore();
    }

    QIcon m_buttonRoom;
};

} // namespace

FileListView::FileListView(core::PaneList &list, QWidget *parent)
    : SelectingView(list, core::ViewMode::Table, 0, parent)
{
    QFont tableFont = font();
    tableFont.setFeature(QFont::Tag("tnum"), 1);
    setFont(tableFont);
    FileListModel *model = m_list.model();
    model->setTexts({{tr("Name"), tr("Ext", "column: file name extension"), tr("Size"),
                      tr("Modified"), tr("Created", "column: creation time"),
                      tr("Accessed", "column: last access time"),
                      tr("Attributes", "column: file attributes or permissions"),
                      tr("Folder", "column of search results: where the item is")},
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
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    listIcons(); // see listIcons()
    m_cellCache = new CellPixmapCache(*this);
    setItemDelegate(new FileListDelegate(*m_cellCache, this));
    auto *fileHeader = new FileListHeader(this);
    fileHeader->onColumnMenu = [this](const QPoint &globalPos) { openColumnMenu(globalPos); };
    setHeader(fileHeader);
    setModel(model);

    QHeaderView *columns = header();
    columns->setStretchLastSection(false); // a stretched column would change with the window
    columns->setSectionsClickable(true);
    columns->setSectionsMovable(true); // dragging a header moves the column (through Core)
    columns->setFirstSectionMovable(false); // Name stays first
    columns->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    updateMinimumWidths();

    // Queued: the sort resets the model; the header first finishes handling the mouse release.
    connect(columns, &QHeaderView::sectionClicked, this, &FileListView::sortByHeaderSection,
            Qt::QueuedConnection);
    connect(columns, &QHeaderView::sectionResized, this, [this](int section, int, int size) {
        if (m_applyingView)
            return;
        m_list.setColumnWidth(static_cast<FileListColumn>(section), size);
        applyView(); // below the minimum: Core kept the minimum, the header goes back to it
    });
    // Queued: the header first finishes the drag. Core may refuse the place (Name stays
    // first); the header then shows Core's order again.
    connect(
        columns, &QHeaderView::sectionMoved, this,
        [this](int section, int, int newVisual) {
            if (m_applyingView)
                return;
            QTimer::singleShot(0, this, [this, section, newVisual] {
                m_list.moveColumn(static_cast<FileListColumn>(section), newVisual);
                applyView();
            });
        });
    connectSelection();
    connect(model, &QAbstractItemModel::modelReset, this, &FileListView::restoreFocus);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        if (m_list.viewMode() == core::ViewMode::Table)
            m_list.setScrollOffset(value);
    });
    connect(m_list.model(), &core::FileListModel::refreshed, this, &FileListView::followRefresh);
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
        return metrics.horizontalAdvance(QLocale().toString(Q_INT64_C(999999999))) + padding;
    case FileListColumn::Ext:
        return metrics.horizontalAdvance(QStringLiteral("xxxxx")) + padding; // about 5 characters
    case FileListColumn::Modified:
    case FileListColumn::Created:
    case FileListColumn::Accessed:
        return metrics.horizontalAdvance(QLocale().toString(
                   QDateTime(QDate(2000, 12, 28), QTime(23, 59)), QLocale::ShortFormat))
               + padding;
    case FileListColumn::Attributes:
        return metrics.horizontalAdvance(QStringLiteral("rwxr-xr-x")) + padding;
    case FileListColumn::Folder:
        return metrics.horizontalAdvance(QLatin1Char('x')) * 20 + padding;
    }
    return 100;
}

int FileListView::measuredMinimumWidth(FileListColumn column) const
{
    const QFontMetrics metrics = fontMetrics();
    const QFontMetrics headerMetrics = header()->fontMetrics();
    const QLocale locale = QLocale();
    // Text margins of a cell and of a header section (style margins, a little room).
    const int cellPadding = 2 * (style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, this) + 1) + 10;
    const int headerPadding = 2 * style()->pixelMetric(QStyle::PM_HeaderMargin, nullptr, header()) + 10;
    const auto widest = [&](const QStringList &texts) {
        int width = 0;
        for (const QString &text : texts)
            width = std::max(width, metrics.horizontalAdvance(text));
        return width;
    };

    int content = 0;
    switch (column) {
    case FileListColumn::Name:
        // About 12 average characters after the row icon (16 px and its gap).
        content = metrics.averageCharWidth() * 12 + iconSize().width() + 4;
        break;
    case FileListColumn::Ext:
        content = metrics.horizontalAdvance(QStringLiteral("xxxxx"));
        break;
    case FileListColumn::Size: {
        // The longest compact size text of the locale: 1023 of each unit, and 9.9 of each.
        const core::FileListTexts texts{{}, tr("%1 B", "file size under 1 KB, short unit as in KB and MB"), {}};
        QStringList samples;
        qint64 unit = 1;
        for (int power = 0; power <= 4; ++power, unit *= 1024) {
            samples << core::formatFileSize(1023 * unit, locale, texts);
            if (power > 0)
                samples << core::formatFileSize(unit * 99 / 10, locale, texts);
        }
        content = widest(samples);
        break;
    }
    case FileListColumn::Modified:
    case FileListColumn::Created:
    case FileListColumn::Accessed:
        content = widest({locale.toString(QDateTime(QDate(2000, 12, 28), QTime(23, 59)),
                                          QLocale::ShortFormat),
                          locale.toString(QDateTime(QDate(2000, 10, 30), QTime(20, 48)),
                                          QLocale::ShortFormat)});
        break;
    case FileListColumn::Attributes:
        content = widest({QStringLiteral("rwxr-xr-x"), QStringLiteral("RHSA")});
        break;
    case FileListColumn::Folder:
        content = metrics.averageCharWidth() * 8;
        break;
    }

    // The header text must be readable too (in Name after the column button).
    const QString title =
        model()->headerData(static_cast<int>(column), Qt::Horizontal).toString();
    int headerWidth = headerMetrics.horizontalAdvance(title) + headerPadding;
    if (column == FileListColumn::Name)
        headerWidth += 16 + 4;
    return std::max(content + cellPadding, headerWidth);
}

void FileListView::updateMinimumWidths()
{
    int smallest = std::numeric_limits<int>::max();
    for (int c = 0; c < core::kFileListColumnCount; ++c) {
        const auto column = static_cast<FileListColumn>(c);
        const int width = measuredMinimumWidth(column);
        m_list.setColumnMinimumWidth(column, width);
        smallest = std::min(smallest, width);
    }
    // The header's own limit (one for all sections): the smallest of them; Core holds each.
    header()->setMinimumSectionSize(smallest);
}

ColumnMenu *FileListView::openColumnMenu(const QPoint &globalPos)
{
    auto *menu = new ColumnMenu(m_list, this);
    menu->popup(globalPos);
    return menu;
}

void FileListView::resizeEvent(QResizeEvent *event)
{
    QTreeView::resizeEvent(event);
    m_cellCache->viewResized();
}

void FileListView::drawRow(QPainter *painter, const QStyleOptionViewItem &option,
                           const QModelIndex &index) const
{
    QStyleOptionViewItem row = option;
    const bool selected = m_list.model()->isRowSelected(index.row());
    row.state.setFlag(QStyle::State_Selected, selected);
    const QRect cells(-horizontalOffset(), option.rect.top(), header()->length(), option.rect.height());
    if (selected)
        paintSelectedBack(painter, cells, palette());
    QTreeView::drawRow(painter, row, index);
    if (core::platform::currentOs() == core::platform::PlatformOs::MacOS && hasFocus()
        && index.row() == currentIndex().row())
        paintFocusFrame(painter, cells, palette());
    if (index.row() == dropRow())
        paintDropTarget(painter, cells.intersected(viewport()->rect()), palette());
}

QList<FileListModel::RowRun> FileListView::rowsIn(const QRect &area) const
{
    const int rows = m_list.model()->rowCount();
    const int height = rows > 0 ? rowHeight(model()->index(0, 0)) : 0;
    if (height <= 0 || area.left() >= header()->length() || area.right() < 0 || area.bottom() < 0)
        return {};
    const int first = std::max(area.top(), 0) / height;
    const int last = std::min(area.bottom() / height, rows - 1);
    if (first > last)
        return {};
    return {{first, last}};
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
    const QList<core::ColumnState> states = m_list.columns();
    for (int position = 0; position < states.size(); ++position) {
        const core::ColumnState &state = states[position];
        const auto column = core::fileListColumnFromId(state.id);
        if (!column)
            continue;
        const int section = static_cast<int>(*column);
        if (columns->visualIndex(section) != position)
            columns->moveSection(columns->visualIndex(section), position);
        if (columns->isSectionHidden(section) == state.visible)
            columns->setSectionHidden(section, !state.visible);
        const int wanted = std::max(m_list.columnMinimumWidth(*column),
                                    state.width > 0 ? state.width : defaultColumnWidth(*column));
        if (state.visible && columns->sectionSize(section) != wanted)
            columns->resizeSection(section, wanted);
    }
    const core::SortState sort = m_list.model()->sortState();
    const auto sortColumn = core::fileListColumnFromId(sort.column).value_or(FileListColumn::Name);
    columns->setSortIndicator(static_cast<int>(sortColumn),
                              sort.direction == core::SortDirection::Ascending
                                  ? Qt::AscendingOrder
                                  : Qt::DescendingOrder);
    m_applyingView = false;
}

QRect FileListView::nameTextRect(const QModelIndex &index) const
{
    const QModelIndex name = index.siblingAtColumn(static_cast<int>(FileListColumn::Name));
    const QRect cell = visualRect(name);
    QStyleOptionViewItem option;
    option.initFrom(this);
    option.widget = this;
    option.font = font();
    option.fontMetrics = fontMetrics();
    option.rect = cell;
    option.features = QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasDecoration;
    option.icon = listIcons().file;
    option.decorationSize = QSize(16, 16);
    option.displayAlignment = Qt::AlignLeft | Qt::AlignVCenter;
    option.text = name.data().toString();
    const QRect text = style()->subElementRect(QStyle::SE_ItemViewItemText, &option, this);
    // The style's margin before the text is as wide as its focus frame and one pixel.
    const int margin = style()->pixelMetric(QStyle::PM_FocusFrameHMargin, &option, this) + 1;
    const int left = text.left() + margin;
    const int width = std::min(fontMetrics().horizontalAdvance(option.text), cell.right() - left);
    return {left, cell.top(), std::max(width, 1), cell.height()};
}

QRect FileListView::extTextRect(const QModelIndex &index) const
{
    const QModelIndex ext = index.siblingAtColumn(static_cast<int>(FileListColumn::Ext));
    const QString text = ext.data().toString();
    const QRect cell = visualRect(ext);
    if (text.isEmpty() || cell.isEmpty() || isColumnHidden(ext.column()))
        return {};
    QStyleOptionViewItem option;
    option.initFrom(this);
    option.widget = this;
    option.font = font();
    option.fontMetrics = fontMetrics();
    option.rect = cell;
    option.features = QStyleOptionViewItem::HasDisplay;
    option.displayAlignment = Qt::AlignLeft | Qt::AlignVCenter;
    option.text = text;
    const QRect drawn = style()->subElementRect(QStyle::SE_ItemViewItemText, &option, this);
    const int margin = style()->pixelMetric(QStyle::PM_FocusFrameHMargin, &option, this) + 1;
    const int left = drawn.left() + margin;
    const int width = std::min(fontMetrics().horizontalAdvance(text), cell.right() - left);
    return {left, cell.top(), std::max(width, 1), cell.height()};
}

QRect FileListView::placeholderNameRect(int height) const
{
    const int column = static_cast<int>(FileListColumn::Name);
    const int start = header()->sectionViewportPosition(column);
    QStyleOptionViewItem option;
    option.initFrom(this);
    option.widget = this;
    option.font = font();
    option.fontMetrics = fontMetrics();
    option.rect = QRect(start, 0, header()->sectionSize(column), height);
    option.features = QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasDecoration;
    option.icon = listIcons().file;
    option.decorationSize = QSize(16, 16);
    option.displayAlignment = Qt::AlignLeft | Qt::AlignVCenter;
    const QRect text = style()->subElementRect(QStyle::SE_ItemViewItemText, &option, this);
    const int margin = style()->pixelMetric(QStyle::PM_FocusFrameHMargin, &option, this) + 1;
    return {text.left() + margin, 0, std::max(1, option.rect.right() - text.left() - margin), height};
}

int FileListView::oneRowHeight() const
{
    if (model() && model()->rowCount() > 0)
        return rowHeight(model()->index(0, 0));
    return fontMetrics().height() + 8;
}

void FileListView::followRefresh()
{
    if (m_list.viewMode() != core::ViewMode::Table)
        return;
    withoutScrolling([this] { followSelection(); });
}

void FileListView::restoreFocus()
{
    // While the icons are shown this view is hidden and not laid out: no work for it until
    // it is shown (the pane calls this again then).
    if (m_list.viewMode() != core::ViewMode::Table)
        return;
    const int row = m_list.model()->focusedRow();
    followSelection();
    if (row >= 0) {
        const QModelIndex index = model()->index(row, 0);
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
