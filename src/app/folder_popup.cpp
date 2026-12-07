#include "folder_popup.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include "popup_replay.h"

#include <algorithm>
#include <vector>

namespace duo::app {

namespace {

constexpr int kMaxRows = 20;
constexpr int kMinimumWidth = 160; // logical pixels
constexpr int kMeasuredNames = 64; // the longest names (by characters) that are measured
constexpr int kOpenedMarkRoom = 12; // logical pixels at the right edge for the dot of a row
                                    // opened in a tab behind

// The marked folder (the next segment of the current path) in bold; a folder already opened
// in a tab behind from this open of the list: a small dot at the right edge, painted (no
// font glyph: a character missing in the UI font costs the full font scan).
class MarkedDelegate : public QStyledItemDelegate
{
public:
    MarkedDelegate(const QSet<QString> *openedBehind, QObject *parent)
        : QStyledItemDelegate(parent)
        , m_openedBehind(openedBehind)
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        const QString path = index.data(core::FolderDropDown::PathRole).toString();
        if (!m_openedBehind->contains(path)) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        // The row's panel over the full width, the name left of the dot.
        QStyleOptionViewItem panel(option);
        initStyleOption(&panel, index);
        panel.text.clear();
        panel.icon = {};
        const QWidget *widget = option.widget;
        QStyle *style = widget ? widget->style() : QApplication::style();
        style->drawPrimitive(QStyle::PE_PanelItemViewItem, &panel, painter, widget);
        QStyleOptionViewItem name(option);
        name.rect.adjust(0, 0, -kOpenedMarkRoom, 0);
        QStyledItemDelegate::paint(painter, name, index);

        const bool selected = option.state & QStyle::State_Selected;
        QColor color = option.palette.color(selected ? QPalette::HighlightedText
                                                     : QPalette::PlaceholderText);
        if (selected)
            color.setAlphaF(0.7f);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        const qreal radius = 2.5;
        painter->drawEllipse(QPointF(option.rect.right() - kOpenedMarkRoom / 2.0 + 1,
                                     QRectF(option.rect).center().y()),
                             radius, radius);
        painter->restore();
    }

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (index.data(core::FolderDropDown::IsMarkedRole).toBool())
            option->font.setBold(true);
    }

private:
    const QSet<QString> *m_openedBehind;
};

} // namespace

FolderPopup::FolderPopup(std::unique_ptr<core::FolderDropDown> dropDown, QWidget *parent)
    : QFrame(parent, Qt::Popup)
    , m_dropDown(std::move(dropDown))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFrameShape(QFrame::StyledPanel);
    setObjectName(QStringLiteral("folderPopup"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(1);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Start typing a name…"));
    m_search->setAccessibleName(tr("Search folders"));
    m_search->setClearButtonEnabled(false);
    m_search->hide();
    m_message = new QLabel(this);
    m_message->setMargin(4);
    m_list = new QListView(this);
    m_list->setModel(m_dropDown.get());
    m_list->setItemDelegate(new MarkedDelegate(&m_openedBehind, m_list));
    m_list->setUniformItemSizes(true);
    m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setTextElideMode(Qt::ElideRight);
    m_list->setMouseTracking(true);
    // The search field has the keyboard focus, the list shows the selection: draw it as in a
    // focused list.
    QPalette listPalette = m_list->palette();
    for (const QPalette::ColorRole role : {QPalette::Highlight, QPalette::HighlightedText})
        listPalette.setColor(QPalette::Inactive, role, listPalette.color(QPalette::Active, role));
    m_list->setPalette(listPalette);
    layout->addWidget(m_search);
    layout->addWidget(m_message);
    layout->addWidget(m_list, 1);

    m_search->installEventFilter(this);
    m_list->installEventFilter(this);
    // The clicks on the rows (and their button and modifiers) come to the viewport.
    m_list->viewport()->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_dropDown->setFilter(text);
        updateSize(); // as high as the matching rows
    });
    connect(m_dropDown.get(), &core::FolderDropDown::statusChanged, this, &FolderPopup::onStatus);
    connect(m_dropDown.get(), &core::FolderDropDown::selectionChanged, this,
            &FolderPopup::onSelection);
    onStatus();
}

FolderPopup::~FolderPopup() = default;

void FolderPopup::popup(const QPoint &globalPosition)
{
    m_position = globalPosition;
    updateSize();
    show();
    if (m_search->isVisible())
        m_search->setFocus(Qt::PopupFocusReason);
    else
        m_list->setFocus(Qt::PopupFocusReason);
}

void FolderPopup::onStatus()
{
    using Status = core::FolderDropDown::Status;
    switch (m_dropDown->status()) {
    case Status::Reading:
        m_message->setText(QStringLiteral("…"));
        m_message->show();
        m_list->hide();
        break;
    case Status::Unavailable:
        m_message->setText(tr("No access"));
        m_message->show();
        m_list->hide();
        break;
    case Status::Ready:
        m_message->setVisible(m_dropDown->totalCount() == 0);
        m_message->setText(tr("No folders"));
        m_list->setVisible(m_dropDown->totalCount() > 0);
        m_search->setVisible(m_dropDown->showsSearchField());
        break;
    }
    if (isVisible()) {
        updateSize();
        if (m_search->isVisible())
            m_search->setFocus(Qt::PopupFocusReason);
        else if (m_list->isVisible())
            m_list->setFocus(Qt::PopupFocusReason);
    }
    onSelection(m_dropDown->selectedRow());
    // When the list opens, the marked folder is in the middle, not at an edge.
    if (m_dropDown->status() == Status::Ready && m_dropDown->selectedRow() >= 0)
        m_list->scrollTo(m_dropDown->index(m_dropDown->selectedRow()),
                         QAbstractItemView::PositionAtCenter);
}

void FolderPopup::onSelection(int row)
{
    const QModelIndex index = m_dropDown->index(row);
    if (!index.isValid()) {
        m_list->clearSelection();
        return;
    }
    m_list->setCurrentIndex(index);
    m_list->scrollTo(index, QAbstractItemView::EnsureVisible);
}

void FolderPopup::activate(int row, OpenIn openIn)
{
    const QString path = m_dropDown->pathAt(row);
    if (path.isEmpty() || m_activated)
        return;
    if (openIn == OpenIn::NewTabBehind) {
        // The list stays open for the next folder; the row gets its dot.
        m_openedBehind.insert(path);
        m_list->viewport()->update();
        emit activated(path, openIn);
        return;
    }
    m_activated = true;
    close();
    emit activated(path, openIn);
}

void FolderPopup::updateSize()
{
    const QFontMetrics metrics = m_list->fontMetrics();
    const int rowHeight = std::max(metrics.height() + 4, m_list->sizeHintForRow(0));
    const int total = m_dropDown->totalCount();
    int width = std::max(kMinimumWidth, m_listWidth);
    int height = 0;
    if (m_list->isVisible() && m_listWidth == 0) {
        // The longest names by characters are measured (bold, the widest case); measuring all
        // of 10,000 names would stall the UI thread.
        std::vector<int> rows(static_cast<std::size_t>(m_dropDown->rowCount()));
        for (std::size_t i = 0; i < rows.size(); ++i)
            rows[i] = static_cast<int>(i);
        const auto longer = [this](int a, int b) {
            return m_dropDown->nameAt(a).size() > m_dropDown->nameAt(b).size();
        };
        const std::size_t measured = std::min<std::size_t>(rows.size(), kMeasuredNames);
        std::partial_sort(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(measured),
                          rows.end(), longer);
        QFont bold = m_list->font();
        bold.setBold(true);
        const QFontMetrics boldMetrics(bold);
        int longest = 0;
        for (std::size_t i = 0; i < measured; ++i)
            longest = std::max(longest, boldMetrics.horizontalAdvance(m_dropDown->nameAt(rows[i])));
        const int scrollBar = total > kMaxRows ? m_list->verticalScrollBar()->sizeHint().width() : 0;
        // Measured once, with all the names; room for the dot of a folder opened behind.
        m_listWidth = longest + 24 + kOpenedMarkRoom + scrollBar;
        width = std::max(width, m_listWidth);
    }
    if (m_list->isVisible())
        height += rowHeight * std::clamp(m_dropDown->rowCount(), 1, kMaxRows) + 2;
    if (m_message->isVisible())
        height += m_message->sizeHint().height();
    if (m_search->isVisible())
        height += m_search->sizeHint().height() + 1;
    height += 2 + 2; // margins and frame
    if (QWidget *window = parentWidget() ? parentWidget()->window() : nullptr)
        width = std::min(width, std::max(kMinimumWidth, window->width() / 2));

    QPoint position = m_position;
    if (const QScreen *screen = QApplication::screenAt(m_position)) {
        const QRect area = screen->availableGeometry();
        position.setX(std::max(area.left(), std::min(position.x(), area.right() - width + 1)));
        if (position.y() + height > area.bottom() + 1)
            height = std::max(rowHeight * 3, area.bottom() + 1 - position.y());
    }
    setGeometry(QRect(position, QSize(width, height)));
}

bool FolderPopup::handleKey(QKeyEvent *event)
{
    const int page = std::max(1, m_list->viewport()->height()
                                     / std::max(1, m_list->sizeHintForRow(0)) - 1);
    switch (event->key()) {
    case Qt::Key_Up:
        m_dropDown->moveSelection(-1);
        return true;
    case Qt::Key_Down:
        m_dropDown->moveSelection(1);
        return true;
    case Qt::Key_PageUp:
        m_dropDown->moveSelection(-page);
        return true;
    case Qt::Key_PageDown:
        m_dropDown->moveSelection(page);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        activate(m_dropDown->selectedRow());
        return true;
    case Qt::Key_Escape:
        close();
        return true;
    default:
        return false;
    }
}

bool FolderPopup::eventFilter(QObject *watched, QEvent *event)
{
    // Clicks on the rows: a release over the row pressed (left or middle button).
    if (watched == m_list->viewport()
        && (event->type() == QEvent::MouseButtonPress
            || event->type() == QEvent::MouseButtonRelease)) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const Qt::MouseButton button = mouse->button();
        if (button == Qt::LeftButton || button == Qt::MiddleButton) {
            const QModelIndex index = m_list->indexAt(mouse->position().toPoint());
            if (event->type() == QEvent::MouseButtonPress) {
                m_pressedRow = index.isValid() ? index.row() : -1;
                // A press that opens a tab behind keeps the selection (the list stays open).
                if (index.isValid()
                    && openInFor(button, mouse->modifiers()) != OpenIn::NewTabBehind)
                    m_dropDown->setSelectedRow(index.row());
            } else if (index.isValid() && index.row() == m_pressedRow) {
                activate(index.row(), openInFor(button, mouse->modifiers()));
            }
            return true;
        }
    }
    if ((watched == m_search || watched == m_list) && event->type() == QEvent::KeyPress
        && handleKey(static_cast<QKeyEvent *>(event)))
        return true;
    return QFrame::eventFilter(watched, event);
}

void FolderPopup::mousePressEvent(QMouseEvent *event)
{
    // A click outside closes the list and does nothing else (not also a tab switch or a row
    // selection under it): the list may have opened tabs behind by then.
    if (!rect().contains(event->position().toPoint()))
        dropReplayOf(*event);
    QFrame::mousePressEvent(event); // closes the popup on a press outside
}

void FolderPopup::hideEvent(QHideEvent *event)
{
    QFrame::hideEvent(event);
    emit closed();
}

} // namespace duo::app
