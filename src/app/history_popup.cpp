#include "history_popup.h"

#include <QApplication>
#include <QCloseEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QScreen>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

#include "name_path_delegate.h"
#include "popup_replay.h"

namespace duo::app {

namespace {

constexpr int kMaxRows = 12; // two-line rows (018-fix-2): not taller than 20 one-line rows
constexpr int kMinimumWidth = 220; // logical pixels, as the "All tabs" list

} // namespace

HistoryPopup::HistoryPopup(std::unique_ptr<core::HistoryListModel> model, Mode mode,
                           QWidget *parent)
    : QFrame(parent, mode == Mode::Journal ? Qt::Popup : Qt::Widget)
    , m_model(std::move(model))
    , m_mode(mode)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFrameShape(QFrame::StyledPanel);
    setObjectName(mode == Mode::Journal ? QStringLiteral("historyPopup")
                                        : QStringLiteral("historyTypingList"));
    if (mode == Mode::Typing) {
        // Over the panes, never taking the focus from the address field.
        setFocusPolicy(Qt::NoFocus);
        setAutoFillBackground(true);
        setBackgroundRole(QPalette::Base);
    }

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(1);
    if (mode == Mode::Journal) {
        m_search = new QLineEdit(this);
        m_search->setPlaceholderText(tr("Search history"));
        m_search->setAccessibleName(tr("Search history"));
        layout->addWidget(m_search);
        m_message = new QLabel(this);
        m_message->setMargin(4);
        m_message->setForegroundRole(QPalette::PlaceholderText);
        layout->addWidget(m_message);
    }
    m_list = new QListView(this);
    m_list->setModel(m_model.get());
    m_list->setItemDelegate(new NamePathDelegate(core::HistoryListModel::PathRole, 0,
                                                 &m_openedBehind, m_list));
    m_list->setUniformItemSizes(true);
    m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setMouseTracking(true);
    if (mode == Mode::Typing)
        m_list->setFocusPolicy(Qt::NoFocus);
    // The keyboard focus is in a text field, the list shows the selection: draw it as in a
    // focused list.
    QPalette listPalette = m_list->palette();
    for (const QPalette::ColorRole role : {QPalette::Highlight, QPalette::HighlightedText})
        listPalette.setColor(QPalette::Inactive, role, listPalette.color(QPalette::Active, role));
    m_list->setPalette(listPalette);
    layout->addWidget(m_list, 1);
    if (mode == Mode::Journal) {
        m_line = new QFrame(this);
        m_line->setFrameShape(QFrame::HLine);
        m_line->setFrameShadow(QFrame::Sunken);
        layout->addWidget(m_line);
        m_clear = new QToolButton(this);
        m_clear->setText(tr("Clear history…"));
        m_clear->setAutoRaise(true);
        m_clear->setFocusPolicy(Qt::NoFocus);
        m_clear->setToolButtonStyle(Qt::ToolButtonTextOnly);
        m_clear->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_clear->setStyleSheet(QStringLiteral("QToolButton { text-align: left; padding: 3px 4px; }"));
        layout->addWidget(m_clear);
        connect(m_clear, &QToolButton::clicked, this, [this] {
            close();
            emit clearRequested();
        });
        m_search->installEventFilter(this);
        connect(m_search, &QLineEdit::textChanged, this, [this](const QString &text) {
            m_model->setFilter(text);
            updateContent();
        });
    }

    m_list->installEventFilter(this);
    // The clicks on the rows (and their button and modifiers) come to the viewport.
    m_list->viewport()->installEventFilter(this);
    connect(m_model.get(), &core::HistoryListModel::selectionChanged, this,
            &HistoryPopup::onSelection);
    updateContent();
}

HistoryPopup::~HistoryPopup() = default;

void HistoryPopup::showAt(const QPoint &globalTopLeft, int width)
{
    m_position = globalTopLeft;
    m_width = std::max(kMinimumWidth, width);
    updateContent();
    if (m_mode == Mode::Typing && m_model->rowCount() == 0)
        return; // nothing to show yet
    show();
    raise();
    onSelection(m_model->selectedRow());
    if (m_mode == Mode::Journal)
        m_search->setFocus(Qt::PopupFocusReason);
}

void HistoryPopup::setTypedText(const QString &text)
{
    m_model->setFilter(text);
    updateContent();
    if (m_mode != Mode::Typing)
        return;
    if (m_model->rowCount() == 0) {
        hide(); // no "Nothing found" while typing; shown again when something matches
        return;
    }
    if (!isVisible()) {
        show();
        raise();
    }
}

void HistoryPopup::updateContent()
{
    const bool rows = m_model->rowCount() > 0;
    if (m_message) {
        m_message->setText(m_model->totalCount() == 0 ? tr("No history yet") : tr("Nothing found"));
        m_message->setVisible(!rows);
    }
    m_list->setVisible(rows);
    updateSize();
}

void HistoryPopup::onSelection(int row)
{
    const QModelIndex index = m_model->index(row);
    if (!index.isValid()) {
        m_list->clearSelection();
        m_list->setCurrentIndex({});
        m_list->scrollToTop();
        return;
    }
    m_list->setCurrentIndex(index);
    m_list->scrollTo(index, QAbstractItemView::EnsureVisible);
}

void HistoryPopup::activate(int row, OpenIn openIn)
{
    const core::HistoryEntry *entry = m_model->entryAt(row);
    const core::FolderTarget *folder = entry ? entry->target.as<core::FolderTarget>() : nullptr;
    if (!folder || m_activated)
        return;
    const QString path = folder->path;
    if (openIn == OpenIn::NewTabBehind) {
        // The list stays open for the next place; the row gets its dot.
        m_openedBehind.insert(entry->displayPath);
        m_list->viewport()->update();
        emit activated(path, openIn);
        return;
    }
    m_activated = true;
    close();
    emit activated(path, openIn);
}

void HistoryPopup::updateSize()
{
    if (m_width == 0)
        return; // not placed yet
    const QFontMetrics metrics = m_list->fontMetrics();
    const int rowHeight = std::max(metrics.height() + 4, m_list->sizeHintForRow(0));
    int height = 2 + 2; // margins and frame
    if (m_list->isVisibleTo(this))
        height += rowHeight * std::clamp(m_model->rowCount(), 1, kMaxRows) + 2;
    if (m_search)
        height += m_search->sizeHint().height() + 1;
    if (m_message && m_message->isVisibleTo(this))
        height += m_message->sizeHint().height() + 1;
    if (m_clear)
        height += m_line->sizeHint().height() + m_clear->sizeHint().height() + 2;
    int width = m_width;

    if (m_mode == Mode::Journal) {
        QPoint position = m_position;
        if (const QScreen *screen = QApplication::screenAt(m_position)) {
            const QRect area = screen->availableGeometry();
            width = std::min(width, area.width());
            position.setX(std::max(area.left(), std::min(position.x(), area.right() - width + 1)));
            if (position.y() + height > area.bottom() + 1)
                height = std::max(rowHeight * 3, area.bottom() + 1 - position.y());
        }
        setGeometry(QRect(position, QSize(width, height)));
        return;
    }
    // Typing: over the window, inside it.
    QWidget *host = parentWidget();
    QPoint position = host ? host->mapFromGlobal(m_position) : m_position;
    if (host) {
        width = std::min(width, host->width() - position.x());
        if (position.y() + height > host->height())
            height = std::max(rowHeight * 3, host->height() - position.y());
    }
    setGeometry(QRect(position, QSize(width, height)));
}

bool HistoryPopup::handleKey(QKeyEvent *event)
{
    const int page = std::max(1, m_list->viewport()->height()
                                     / std::max(1, m_list->sizeHintForRow(0)) - 1);
    const bool typing = m_mode == Mode::Typing;
    const int selected = m_model->selectedRow();
    switch (event->key()) {
    case Qt::Key_Up:
        if (typing && selected <= 0)
            m_model->setSelectedRow(-1); // back to the field
        else
            m_model->moveSelection(-1);
        return true;
    case Qt::Key_Down:
        m_model->moveSelection(1);
        return true;
    case Qt::Key_PageUp:
        if (typing && selected < 0)
            return false;
        m_model->moveSelection(-page);
        return true;
    case Qt::Key_PageDown:
        if (typing && selected < 0)
            return false;
        m_model->moveSelection(page);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (typing && selected < 0)
            return false; // the typed path, as before
        activate(selected);
        return true;
    case Qt::Key_Escape:
        close();
        return true;
    default:
        return false;
    }
}

bool HistoryPopup::eventFilter(QObject *watched, QEvent *event)
{
    // Clicks on the rows: a release over the row pressed (left or middle button).
    if (watched == m_list->viewport()
        && (event->type() == QEvent::MouseButtonPress
            || event->type() == QEvent::MouseButtonRelease
            || event->type() == QEvent::MouseButtonDblClick)) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const Qt::MouseButton button = mouse->button();
        if (button == Qt::LeftButton || button == Qt::MiddleButton) {
            if (event->type() == QEvent::MouseButtonDblClick)
                return true; // the second press of a quick double click opens nothing more
            const QModelIndex index = m_list->indexAt(mouse->position().toPoint());
            if (event->type() == QEvent::MouseButtonPress) {
                m_pressedRow = index.isValid() ? index.row() : -1;
                // A press that opens a tab behind keeps the selection (the list stays open).
                if (index.isValid()
                    && openInFor(button, mouse->modifiers()) != OpenIn::NewTabBehind)
                    m_model->setSelectedRow(index.row());
            } else if (index.isValid() && index.row() == m_pressedRow) {
                m_pressedRow = -1;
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

void HistoryPopup::mousePressEvent(QMouseEvent *event)
{
    // A click outside closes the list and does nothing else (see popup_replay.h).
    if (m_mode == Mode::Journal && !rect().contains(event->position().toPoint()))
        dropReplayOf(*event);
    QFrame::mousePressEvent(event); // closes the popup on a press outside
}

void HistoryPopup::hideEvent(QHideEvent *event)
{
    QFrame::hideEvent(event);
    if (m_mode == Mode::Journal)
        emit closed();
}

void HistoryPopup::closeEvent(QCloseEvent *event)
{
    QFrame::closeEvent(event);
    // A typing list also hides while nothing matches: only closing it ends it.
    if (m_mode == Mode::Typing)
        emit closed();
}

} // namespace duo::app
