#include "folder_tree_view.h"

#include <QGuiApplication>
#include <QElapsedTimer>
#include <QHeaderView>
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QFontMetricsF>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTimer>

#include "cell_pixmap_cache.h"
#include "selection_look.h"


namespace duo::app {

namespace {

using core::FolderTreeModel;

constexpr int kLinkMarkWidth = 14; // room for the "↪" mark after a link's name
constexpr int kTextPadding = 12;   // the item's own margins around the text

// The background of the nodes on the path to the current folder: a light tint of the
// selection colour over the base colour, readable in light and dark themes.
QColor currentPathColor(const QPalette &palette)
{
    const QColor base = palette.color(QPalette::Base);
    const QColor accent = palette.color(QPalette::Highlight);
    constexpr qreal kTint = 0.16;
    return QColor::fromRgbF(base.redF() + (accent.redF() - base.redF()) * kTint,
                            base.greenF() + (accent.greenF() - base.greenF()) * kTint,
                            base.blueF() + (accent.blueF() - base.blueF()) * kTint);
}

// Rows are drawn through the cell picture cache, as in the list: a window resize repaints
// every visible row in every frame.
class TreeDelegate : public QStyledItemDelegate
{
public:
    TreeDelegate(CellPixmapCache &cache, QObject *parent)
        : QStyledItemDelegate(parent)
        , m_cache(cache)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        if (index.data(FolderTreeModel::IsLinkRole).toBool())
            size.rwidth() += kLinkMarkWidth;
        return size;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        m_cache.paint(painter, option, index, [&](QPainter *target) {
            QStyledItemDelegate::paint(target, option, index);
            if (index.data(FolderTreeModel::IsLinkRole).toBool())
                paintLinkMark(target, option, index);
        });
    }

private:
    void paintLinkMark(QPainter *painter, const QStyleOptionViewItem &option,
                       const QModelIndex &index) const
    {
        // The link mark "↪", drawn (the GDI font engine has no fallback font for it).
        QStyleOptionViewItem item = option;
        initStyleOption(&item, index);
        const int textWidth = item.fontMetrics.horizontalAdvance(item.text);
        const qreal side = qMin(10.0, item.rect.height() - 6.0);
        const qreal x = item.rect.left() + kTextPadding / 2.0 + textWidth + 4;
        const qreal y = item.rect.center().y() - side / 2.0 + 0.5;
        QPainterPath mark;
        mark.moveTo(x + 1, y);
        mark.lineTo(x + 1, y + side * 0.45);
        mark.quadTo(x + 1, y + side * 0.8, x + side * 0.45, y + side * 0.8);
        mark.lineTo(x + side, y + side * 0.8);
        mark.moveTo(x + side * 0.7, y + side * 0.5);
        mark.lineTo(x + side, y + side * 0.8);
        mark.lineTo(x + side * 0.7, y + side * 1.1);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const bool selected = option.state & QStyle::State_Selected;
        painter->setPen(QPen(option.palette.color(selected ? QPalette::HighlightedText
                                                           : QPalette::Text),
                             1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->drawPath(mark);
        painter->restore();
    }

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        option->textElideMode = Qt::ElideNone;
        if (index.data(FolderTreeModel::OnCurrentPathRole).toBool())
            option->backgroundBrush = currentPathColor(option->palette);
        if (index.data(FolderTreeModel::IsPlaceholderRole).toBool())
            option->palette.setColor(QPalette::Text, option->palette.color(QPalette::PlaceholderText));
    }

private:
    CellPixmapCache &m_cache;
};

} // namespace

FolderTreeView::FolderTreeView(core::PaneTree &tree, QWidget *parent)
    : QTreeView(parent)
    , m_tree(tree)
    , m_model(tree.model())
{
    setObjectName(QStringLiteral("folderTree"));
    m_model->setTexts({tr("Home"), tr("Desktop"), tr("Documents"), tr("Downloads"),
                       tr("…", "folder tree: a folder is being read")});
    setModel(m_model);
    m_cellCache = new CellPixmapCache(*this);
    setItemDelegate(new TreeDelegate(*m_cellCache, this));
    setHeaderHidden(true);
    setUniformRowHeights(true);
    setAnimated(false);
    setExpandsOnDoubleClick(false); // a click opens the folder; the arrow and keys expand
    setEditTriggers(NoEditTriggers);
    setSelectionMode(SingleSelection);
    setTextElideMode(Qt::ElideNone);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    header()->setStretchLastSection(false);
    header()->setSectionResizeMode(QHeaderView::Fixed);
    updateIndentation();

    m_measureTimer = new QTimer(this);
    m_measureTimer->setSingleShot(true);
    m_measureTimer->setInterval(0);
    connect(m_measureTimer, &QTimer::timeout, this, &FolderTreeView::measure);

    // The user's actions go to Core.
    connect(this, &QTreeView::expanded, this, [this](const QModelIndex &index) {
        if (!m_syncing)
            m_model->expand(index);
        scheduleMeasure();
    });
    connect(this, &QTreeView::collapsed, this, [this](const QModelIndex &index) {
        if (!m_syncing)
            m_model->collapse(index);
        scheduleMeasure();
    });
    connect(this, &QAbstractItemView::clicked, this, [this](const QModelIndex &index) {
        // Ctrl+click opens a new tab (the pane handles the press); never the current tab.
        if (QGuiApplication::keyboardModifiers() & Qt::ControlModifier)
            return;
        m_tree.open(index);
    });
    connect(selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex &current) {
                if (!m_syncing)
                    m_tree.select(current);
            });

    // Core's state is shown here.
    connect(m_model, &FolderTreeModel::expandedChanged, this,
            [this](const QModelIndex &index, bool expanded) {
                if (!index.isValid() || isExpanded(index) == expanded)
                    return;
                m_syncing = true;
                setExpanded(index, expanded);
                m_syncing = false;
            });
    connect(m_model, &FolderTreeModel::selectionChanged, this, &FolderTreeView::showSelection);
    connect(m_model, &FolderTreeModel::revealRequested, this, [this](const QModelIndex &index) {
        if (!index.isValid())
            return;
        m_revealAfterMeasure = true; // the width measurement may add a horizontal scroll bar
        reveal(index);
    });
    connect(m_model, &QAbstractItemModel::rowsInserted, this, &FolderTreeView::scheduleMeasure);
    connect(m_model, &QAbstractItemModel::rowsRemoved, this, &FolderTreeView::scheduleMeasure);
    connect(m_model, &QAbstractItemModel::modelReset, this, &FolderTreeView::scheduleMeasure);
    connect(m_model, &QAbstractItemModel::layoutChanged, this, &FolderTreeView::scheduleMeasure);
    scheduleMeasure();
}

void FolderTreeView::reveal(const QModelIndex &index)
{
    // Vertically into view; horizontally only as far as needed: the names stay readable
    // from their start when the row fits.
    const int horizontal = horizontalScrollBar()->value();
    scrollTo(index, EnsureVisible);
    horizontalScrollBar()->setValue(horizontal);
    const QRect item = visualRect(index);
    if (item.left() < 0 || item.left() + indentation() > viewport()->width())
        horizontalScrollBar()->setValue(horizontal + item.left() - indentation());
}

void FolderTreeView::showSelection()
{
    const QModelIndex index = m_model->selectedIndex();
    if (!index.isValid() || index == currentIndex())
        return;
    m_syncing = true;
    selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    m_syncing = false;
}

void FolderTreeView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        m_tree.open(currentIndex());
        event->accept();
        return;
    }
    QTreeView::keyPressEvent(event);
}

void FolderTreeView::mousePressEvent(QMouseEvent *event)
{
    m_dragged = false;
    m_pressed = QPersistentModelIndex();
    const QPoint position = event->position().toPoint();
    const QModelIndex index = indexAt(position);
    // From the name only: a press on the arrow opens or closes the node.
    if (event->button() == Qt::LeftButton && index.isValid() && visualRect(index).contains(position)) {
        m_pressed = index;
        m_pressPosition = position;
    }
    QTreeView::mousePressEvent(event);
}

void FolderTreeView::mouseMoveEvent(QMouseEvent *event)
{
    if (!(event->buttons() & Qt::LeftButton))
        m_pressed = QPersistentModelIndex(); // its release went elsewhere
    if (m_pressed.isValid() && onDrag
        && (event->position().toPoint() - m_pressPosition).manhattanLength() >= QApplication::startDragDistance()) {
        const QModelIndex index = m_pressed;
        m_pressed = QPersistentModelIndex();
        m_dragged = true;
        onDrag(index);
        return;
    }
    if (m_dragged)
        return; // the button is still down after the drag: nothing to select on the way
    QTreeView::mouseMoveEvent(event);
}

void FolderTreeView::mouseReleaseEvent(QMouseEvent *event)
{
    m_pressed = QPersistentModelIndex();
    if (m_dragged && event->button() == Qt::LeftButton) {
        m_dragged = false;
        event->accept(); // not a click: the folder does not open
        return;
    }
    QTreeView::mouseReleaseEvent(event);
}

void FolderTreeView::setDropPath(const QString &path)
{
    if (path == m_dropPath)
        return;
    m_dropPath = path;
    viewport()->update();
}

void FolderTreeView::drawRow(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QTreeView::drawRow(painter, option, index);
    if (!m_dropPath.isEmpty() && index.data(FolderTreeModel::PathRole).toString() == m_dropPath)
        paintDropTarget(painter, visualRect(index).intersected(viewport()->rect()), palette());
}

void FolderTreeView::drawBranches(QPainter *painter, const QRect &rect,
                                  const QModelIndex &index) const
{
    // The style's branch drawing is not used: on Windows the windows11 style draws its arrows
    // with a glyph of the "Segoe Fluent Icons" font, and DUO's empty placeholder font of that
    // family (titlebar_fonts.h) makes them invisible (task 012); laying out that glyph for
    // every row also cost about 1 ms per frame during a window resize. The arrow is drawn here,
    // the same on every OS: a chevron in the text colour, pointing right when collapsed and
    // down when expanded. The selection shows on the name only (as the windows11 style does).
    if (!m_model->hasChildren(index))
        return;
    const int indent = indentation();
    const QRectF cell(rect.right() - indent + 1, rect.top(), indent, rect.height());
    const qreal half = std::min<qreal>(3.5, cell.width() / 3.0);
    const QPointF c = cell.center();
    QPainterPath chevron;
    if (isExpanded(index)) {
        chevron.moveTo(c.x() - half, c.y() - half / 2);
        chevron.lineTo(c.x(), c.y() + half / 2);
        chevron.lineTo(c.x() + half, c.y() - half / 2);
    } else {
        chevron.moveTo(c.x() - half / 2, c.y() - half);
        chevron.lineTo(c.x() + half / 2, c.y());
        chevron.lineTo(c.x() - half / 2, c.y() + half);
    }
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    QColor color = palette().color(QPalette::Text);
    color.setAlphaF(0.75);
    painter->setPen(QPen(color, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->drawPath(chevron);
    painter->restore();
}

void FolderTreeView::updateIndentation()
{
    // Compact (author request, task 012-fix-1): one level is the drawn arrow plus a small gap,
    // about 12 px at 100 % scale with the default font. It follows the font size; the screen
    // scale is applied by Qt to these logical pixels.
    setIndentation(std::max(10, qRound(QFontMetricsF(font()).height() * 0.75)));
}

void FolderTreeView::changeEvent(QEvent *event)
{
    QTreeView::changeEvent(event);
    if (event->type() == QEvent::FontChange && m_measureTimer) {
        updateIndentation();
        scheduleMeasure();
    }
}

void FolderTreeView::scheduleMeasure()
{
    // Starts again from the top: the rows may have changed.
    m_measureStack.clear();
    m_measureStack.push_back({QModelIndex(), 0, 0});
    m_measureWidest = 0;
    m_measureTimer->start();
}

void FolderTreeView::measure()
{
    // Every shown row (inside expanded nodes), not only those in the viewport, so the width
    // does not change while scrolling. Done in slices of a few milliseconds, so a folder with
    // thousands of subfolders does not stall the window (a structure change starts it again).
    constexpr qint64 kSliceNs = 8'000'000;
    QElapsedTimer slice;
    slice.start();
    const QFontMetrics metrics(font());
    const int indent = indentation();
    int counted = 0;
    while (!m_measureStack.empty()) {
        if (++counted % 256 == 0 && slice.nsecsElapsed() > kSliceNs) {
            m_measureTimer->start(); // the rest in the next slice
            return;
        }
        MeasureStep &step = m_measureStack.back();
        if (step.row >= m_model->rowCount(step.parent)) {
            m_measureStack.pop_back();
            continue;
        }
        const QModelIndex index = m_model->index(step.row++, 0, step.parent);
        const int depth = step.depth;
        int width = (depth + 1) * indent + kTextPadding
                    + metrics.horizontalAdvance(index.data().toString());
        if (index.data(FolderTreeModel::IsLinkRole).toBool())
            width += kLinkMarkWidth;
        m_measureWidest = std::max(m_measureWidest, width);
        if (isExpanded(index))
            m_measureStack.push_back({index, depth + 1, 0}); // invalidates `step`
    }

    // The column is as wide as the widest name, not stretched to the view: its width then does
    // not change while the window is resized, and the row pictures stay valid.
    m_namesWidth = m_measureWidest;
    setColumnWidth(0, m_namesWidth);
    m_cellCache->viewResized();
    if (m_revealAfterMeasure) {
        m_revealAfterMeasure = false;
        updateGeometries(); // the scroll bars for the new width, before scrolling
        const QModelIndex selected = m_model->selectedIndex();
        if (selected.isValid())
            reveal(selected);
    }

    const int scrollBar = verticalScrollBar()->isVisible() ? verticalScrollBar()->sizeHint().width() : 0;
    const int content = m_namesWidth + 2 * frameWidth() + scrollBar;
    if (content != m_contentWidth) {
        m_contentWidth = content;
        emit contentWidthChanged();
    }
}

void FolderTreeView::resizeEvent(QResizeEvent *event)
{
    QTreeView::resizeEvent(event);
    m_cellCache->viewResized();
}

} // namespace duo::app
