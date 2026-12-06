#include "folder_tree_view.h"

#include <QGuiApplication>
#include <QHeaderView>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTimer>

#include <functional>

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

class TreeDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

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
        QStyledItemDelegate::paint(painter, option, index);
        if (!index.data(FolderTreeModel::IsLinkRole).toBool())
            return;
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
    setItemDelegate(new TreeDelegate(this));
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
        // Ctrl+click opens a new tab: comes with the tabs (C5).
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
        // Vertically into view; horizontally only as far as needed: the names stay readable
        // from their start when the row fits.
        const int horizontal = horizontalScrollBar()->value();
        scrollTo(index, EnsureVisible);
        horizontalScrollBar()->setValue(horizontal);
        const QRect item = visualRect(index);
        if (item.left() < 0 || item.left() + indentation() > viewport()->width())
            horizontalScrollBar()->setValue(horizontal + item.left() - indentation());
    });
    connect(m_model, &QAbstractItemModel::rowsInserted, this, &FolderTreeView::scheduleMeasure);
    connect(m_model, &QAbstractItemModel::rowsRemoved, this, &FolderTreeView::scheduleMeasure);
    connect(m_model, &QAbstractItemModel::modelReset, this, &FolderTreeView::scheduleMeasure);
    connect(m_model, &QAbstractItemModel::layoutChanged, this, &FolderTreeView::scheduleMeasure);
    scheduleMeasure();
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

void FolderTreeView::drawBranches(QPainter *painter, const QRect &rect,
                                  const QModelIndex &index) const
{
    // The style's own branch drawing (backgrounds). Its arrows are not used: on Windows the
    // windows11 style draws them with a glyph of the "Segoe Fluent Icons" font, and DUO's empty
    // placeholder font of that family (titlebar_fonts.h) makes them invisible (task 012). So
    // the arrow is drawn here, the same on every OS: a chevron in the text colour, pointing
    // right when collapsed and down when expanded.
    QTreeView::drawBranches(painter, rect, index);
    if (!m_model->hasChildren(index))
        return;
    const int indent = indentation();
    const QRectF cell(rect.right() - indent + 1, rect.top(), indent, rect.height());
    const qreal half = std::min<qreal>(3.5, cell.width() / 4.0);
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

void FolderTreeView::scheduleMeasure()
{
    m_measureTimer->start();
}

void FolderTreeView::measure()
{
    // Every shown row (inside expanded nodes), not only those in the viewport, so the width
    // does not change while scrolling.
    const QFontMetrics metrics(font());
    const int indent = indentation();
    int widest = 0;
    const std::function<void(const QModelIndex &, int)> visit = [&](const QModelIndex &parent,
                                                                    int depth) {
        const int rows = m_model->rowCount(parent);
        for (int row = 0; row < rows; ++row) {
            const QModelIndex index = m_model->index(row, 0, parent);
            int width = (depth + 1) * indent + kTextPadding
                        + metrics.horizontalAdvance(index.data().toString());
            if (index.data(FolderTreeModel::IsLinkRole).toBool())
                width += kLinkMarkWidth;
            widest = std::max(widest, width);
            if (isExpanded(index))
                visit(index, depth + 1);
        }
    };
    visit({}, 0);
    m_namesWidth = widest;
    setColumnWidth(0, std::max(m_namesWidth, viewport()->width()));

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
    if (columnWidth(0) != std::max(m_namesWidth, viewport()->width()))
        setColumnWidth(0, std::max(m_namesWidth, viewport()->width()));
}

} // namespace duo::app
