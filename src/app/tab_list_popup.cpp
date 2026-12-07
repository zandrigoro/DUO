#include "tab_list_popup.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>

namespace duo::app {

namespace {

constexpr int kMaxRows = 20;
constexpr int kMinimumWidth = 220;  // logical pixels
constexpr int kPathGap = 16;        // between the name and the path

// The name drawn by the style as in the address drop-down (bold for the active tab), then the
// path in a quieter colour, elided in the middle.
class TabDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (index.data(core::TabListModel::IsActiveRole).toBool())
            option->font.setBold(true);
    }

public:
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem item = option;
        initStyleOption(&item, index);
        const QFontMetrics nameMetrics(item.font);
        const int nameWidth = std::min(nameMetrics.horizontalAdvance(item.text) + 2,
                                       option.rect.width() / 2);
        const QString name = item.text;
        // The style draws the row (hover, selection) and the name in its own colours.
        item.text = nameMetrics.elidedText(name, Qt::ElideMiddle, nameWidth);
        const QWidget *widget = option.widget;
        QStyle *style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &item, painter, widget);

        const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &item, widget);
        const QRect pathRect(textRect.left() + nameWidth + kPathGap, textRect.top(),
                             std::max(0, textRect.right() - textRect.left() - nameWidth - kPathGap),
                             textRect.height());
        const QString path = index.data(core::TabListModel::PathRole).toString();
        painter->save();
        painter->setFont(option.font);
        painter->setPen(option.palette.color(QPalette::PlaceholderText));
        painter->drawText(pathRect, Qt::AlignLeft | Qt::AlignVCenter,
                          option.fontMetrics.elidedText(path, Qt::ElideMiddle, pathRect.width()));
        painter->restore();
    }
};

} // namespace

TabListPopup::TabListPopup(std::unique_ptr<core::TabListModel> tabs, QWidget *parent)
    : QFrame(parent, Qt::Popup)
    , m_tabs(std::move(tabs))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFrameShape(QFrame::StyledPanel);
    setObjectName(QStringLiteral("tabListPopup"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(1);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Start typing a name…"));
    m_search->setAccessibleName(tr("Search tabs"));
    m_search->setVisible(m_tabs->showsSearchField());
    m_list = new QListView(this);
    m_list->setModel(m_tabs.get());
    m_list->setItemDelegate(new TabDelegate(m_list));
    m_list->setUniformItemSizes(true);
    m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setMouseTracking(true);
    QPalette listPalette = m_list->palette();
    for (const QPalette::ColorRole role : {QPalette::Highlight, QPalette::HighlightedText})
        listPalette.setColor(QPalette::Inactive, role, listPalette.color(QPalette::Active, role));
    m_list->setPalette(listPalette);
    layout->addWidget(m_search);
    layout->addWidget(m_list, 1);

    m_search->installEventFilter(this);
    m_list->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_tabs->setFilter(text);
        updateSize();
    });
    connect(m_tabs.get(), &core::TabListModel::selectionChanged, this, &TabListPopup::onSelection);
    connect(m_list, &QAbstractItemView::clicked, this,
            [this](const QModelIndex &index) { activate(index.row()); });
}

TabListPopup::~TabListPopup() = default;

void TabListPopup::popup(const QPoint &globalTopRight)
{
    m_topRight = globalTopRight;
    updateSize();
    show();
    onSelection(m_tabs->selectedRow());
    if (m_tabs->selectedRow() >= 0)
        m_list->scrollTo(m_tabs->index(m_tabs->selectedRow()), QAbstractItemView::PositionAtCenter);
    if (m_search->isVisible())
        m_search->setFocus(Qt::PopupFocusReason);
    else
        m_list->setFocus(Qt::PopupFocusReason);
}

void TabListPopup::onSelection(int row)
{
    const QModelIndex index = m_tabs->index(row);
    if (!index.isValid()) {
        m_list->clearSelection();
        return;
    }
    m_list->setCurrentIndex(index);
    m_list->scrollTo(index, QAbstractItemView::EnsureVisible);
}

void TabListPopup::activate(int row)
{
    const int tab = m_tabs->tabIndexAt(row);
    if (tab < 0 || m_activated)
        return;
    m_activated = true;
    close();
    emit activated(tab);
}

void TabListPopup::updateSize()
{
    const QFontMetrics metrics = m_list->fontMetrics();
    const int rowHeight = std::max(metrics.height() + 4, m_list->sizeHintForRow(0));
    if (m_listWidth == 0) {
        QFont bold = m_list->font();
        bold.setBold(true);
        const QFontMetrics boldMetrics(bold);
        int longest = 0;
        for (int row = 0; row < m_tabs->rowCount(); ++row) {
            const QModelIndex index = m_tabs->index(row);
            longest = std::max(longest,
                               boldMetrics.horizontalAdvance(index.data().toString()) + kPathGap
                                   + metrics.horizontalAdvance(
                                       index.data(core::TabListModel::PathRole).toString()));
        }
        const int scrollBar = m_tabs->totalCount() > kMaxRows
                                  ? m_list->verticalScrollBar()->sizeHint().width()
                                  : 0;
        m_listWidth = longest + 32 + scrollBar;
    }
    int width = std::max(kMinimumWidth, m_listWidth);
    int height = rowHeight * std::clamp(m_tabs->rowCount(), 1, kMaxRows) + 2;
    if (m_search->isVisible())
        height += m_search->sizeHint().height() + 1;
    height += 2 + 2;
    if (QWidget *window = parentWidget() ? parentWidget()->window() : nullptr)
        width = std::min(width, std::max(kMinimumWidth, window->width() / 2));

    QPoint position(m_topRight.x() - width + 1, m_topRight.y());
    if (const QScreen *screen = QApplication::screenAt(m_topRight)) {
        const QRect area = screen->availableGeometry();
        position.setX(std::max(area.left(), std::min(position.x(), area.right() - width + 1)));
        if (position.y() + height > area.bottom() + 1)
            height = std::max(rowHeight * 3, area.bottom() + 1 - position.y());
    }
    setGeometry(QRect(position, QSize(width, height)));
}

bool TabListPopup::handleKey(QKeyEvent *event)
{
    const int page = std::max(1, m_list->viewport()->height()
                                     / std::max(1, m_list->sizeHintForRow(0)) - 1);
    switch (event->key()) {
    case Qt::Key_Up:
        m_tabs->moveSelection(-1);
        return true;
    case Qt::Key_Down:
        m_tabs->moveSelection(1);
        return true;
    case Qt::Key_PageUp:
        m_tabs->moveSelection(-page);
        return true;
    case Qt::Key_PageDown:
        m_tabs->moveSelection(page);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        activate(m_tabs->selectedRow());
        return true;
    case Qt::Key_Escape:
        close();
        return true;
    default:
        return false;
    }
}

bool TabListPopup::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_search || watched == m_list) && event->type() == QEvent::KeyPress
        && handleKey(static_cast<QKeyEvent *>(event)))
        return true;
    return QFrame::eventFilter(watched, event);
}

void TabListPopup::hideEvent(QHideEvent *event)
{
    QFrame::hideEvent(event);
    emit closed();
}

} // namespace duo::app
