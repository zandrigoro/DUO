#include "pane_widget.h"

#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "duo/core/window_metrics.h"
#include "file_list_view.h"
#include "icon_list_view.h"
#include "view_mode_button.h"

namespace duo::app {

namespace {

constexpr int kBorder = 2; // room for the active accent border

} // namespace

PaneWidget::PaneWidget(core::WindowLayoutState &state, core::PaneList &list, QWidget *parent)
    : QWidget(parent)
    , m_state(state)
    , m_list(list)
    , m_side(list.side())
{
    setObjectName(m_side == core::PaneSide::Left ? QStringLiteral("paneLeft")
                                                 : QStringLiteral("paneRight"));
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
    setMinimumWidth(core::minimumPaneWidth());

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(kBorder + 4, kBorder + 4, kBorder + 4, kBorder + 4);
    layout->setSpacing(4);

    m_places = addPart(layout);
    m_tabs = addPart(layout);
    m_navigation = addPart(layout);

    auto *body = new QHBoxLayout;
    body->setSpacing(4);
    m_tree = addPart(body, 1);

    // The list: the table or the icons (two views on the one model), or a plain text in its
    // place when the folder is unavailable.
    m_listArea = new QStackedWidget(this);
    m_listView = new FileListView(m_list, m_listArea);
    m_iconView = new IconListView(m_list, m_listArea);
    m_listMessage = new QLabel(m_listArea);
    m_listMessage->setAlignment(Qt::AlignCenter);
    m_listMessage->setWordWrap(true);
    m_listMessage->setMargin(12);
    m_listMessage->setMinimumWidth(1);
    m_listArea->addWidget(m_listView);
    m_listArea->addWidget(m_iconView);
    m_listArea->addWidget(m_listMessage);
    body->addWidget(m_listArea, 4);
    layout->addLayout(body, 1);

    // The pane status bar: the counts on the left (they may be cut when the pane is narrow),
    // the view mode button at the right edge (never hidden).
    auto *statusRow = new QHBoxLayout;
    statusRow->setSpacing(2);
    m_status = addPart(statusRow, 1);
    m_viewModeButton = new ViewModeButton(this);
    statusRow->addWidget(m_viewModeButton);
    layout->addLayout(statusRow);
    connect(m_viewModeButton, &QToolButton::clicked, this, [this] {
        m_state.setActivePane(m_side);
        m_list.toggleViewMode();
    });

    // A click into the list (or keyboard focus there) makes this the active pane.
    m_listView->viewport()->installEventFilter(this);
    m_listView->header()->viewport()->installEventFilter(this);
    m_listView->installEventFilter(this);
    m_iconView->viewport()->installEventFilter(this);
    m_iconView->installEventFilter(this);

    connect(&m_list, &core::PaneList::statusChanged, this, &PaneWidget::refreshList);
    connect(&m_list, &core::PaneList::viewChanged, this, &PaneWidget::refreshList);
    refresh();
}

QLabel *PaneWidget::addPart(QLayout *layout, int stretch)
{
    auto *label = new QLabel(this);
    label->setFrameShape(QFrame::StyledPanel);
    label->setMargin(3);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    label->setMinimumWidth(1); // long paths must not widen the pane
    if (auto *box = qobject_cast<QBoxLayout *>(layout))
        box->addWidget(label, stretch);
    else
        layout->addWidget(label);
    return label;
}

QAbstractItemView *PaneWidget::currentView() const
{
    if (m_list.viewMode() == core::ViewMode::Icons)
        return m_iconView;
    return m_listView;
}

bool PaneWidget::isActive() const
{
    return m_state.activePane() == m_side;
}

QString PaneWidget::sideName() const
{
    return m_side == core::PaneSide::Left ? tr("Left pane") : tr("Right pane");
}

void PaneWidget::refresh()
{
    const QString side = sideName();
    QString folder = core::activeFolderPath(m_state.pane(m_side));
    folder = folder.isEmpty() ? tr("(no folder)") : QDir::toNativeSeparators(folder);

    m_places->setText(tr("%1: Places | Mine").arg(side));
    m_tabs->setText(tr("%1: Tabs: %2").arg(side, folder));
    m_navigation->setText(tr("%1: Navigation: %2").arg(side, folder));
    m_tree->setText(tr("%1: Tree").arg(side));
    refreshList();
    update(); // the active border
}

void PaneWidget::refreshList()
{
    using Status = core::PaneList::Status;
    const core::FileListModel *model = m_list.model();
    QString status;
    switch (m_list.status()) {
    case Status::NoFolder:
        status = tr("No folder");
        break;
    case Status::Reading:
        status = tr("Reading... %n object(s)", nullptr, static_cast<int>(m_list.readProgress()));
        break;
    case Status::Ready: {
        status = tr("%n object(s)", nullptr, model->rowCount());
        const auto hidden = static_cast<int>(model->hiddenNotShownCount());
        if (hidden > 0)
            status = tr("%1, %2", "objects, hidden").arg(status, tr("%n hidden", nullptr, hidden));
        break;
    }
    case Status::Unavailable:
        status = tr("Unavailable");
        break;
    }
    m_status->setText(status);

    if (m_list.status() == Status::Unavailable) {
        QString reason;
        switch (m_list.unavailableReason().value_or(core::UnavailableReason::IoError)) {
        case core::UnavailableReason::NotFound:
            reason = tr("This folder does not exist.");
            break;
        case core::UnavailableReason::AccessDenied:
            reason = tr("Access to this folder is denied.");
            break;
        case core::UnavailableReason::DeviceNotReady:
            reason = tr("The device is not ready.");
            break;
        case core::UnavailableReason::Offline:
            reason = tr("This location is offline.");
            break;
        case core::UnavailableReason::IoError:
            reason = tr("This folder cannot be read.");
            break;
        }
        m_listMessage->setText(reason + QLatin1Char('\n')
                               + QDir::toNativeSeparators(m_list.folderPath()));
        m_listArea->setCurrentWidget(m_listMessage);
    } else {
        showView(currentView());
    }

    // The button shows the mode a press gives, not the current one.
    m_viewModeButton->setTarget(m_list.viewMode() == core::ViewMode::Icons
                                    ? core::ViewMode::Table
                                    : core::ViewMode::Icons);
}

void PaneWidget::showView(QAbstractItemView *view)
{
    QWidget *previous = m_listArea->currentWidget();
    if (previous == view)
        return;
    const bool hadFocus = previous && previous->hasFocus();
    // The other view was hidden while the rows changed: it takes the focused object now.
    // Before it is shown too: showing moves the keyboard focus into it, and a view that gets
    // the focus without a current item makes the first row current (Qt), which would move
    // Core's focused object. After: scrolls to it with the real size of the view.
    const auto restore = [this, view] {
        if (view == m_iconView)
            m_iconView->restoreFocus();
        else
            m_listView->restoreFocus();
    };
    restore();
    m_listArea->setCurrentWidget(view);
    restore();
    if (hadFocus)
        view->setFocus();
}

bool PaneWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::FocusIn)
        m_state.setActivePane(m_side);
    return QWidget::eventFilter(watched, event);
}

void PaneWidget::mousePressEvent(QMouseEvent *event)
{
    m_state.setActivePane(m_side);
    QWidget::mousePressEvent(event);
}

void PaneWidget::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);
    QPainter painter(this);
    const bool active = isActive();
    const int width = active ? kBorder : 1;
    const QColor color = palette().color(active ? QPalette::Highlight : QPalette::Mid);
    const QRect r = rect();
    painter.fillRect(QRect(r.left(), r.top(), r.width(), width), color);
    painter.fillRect(QRect(r.left(), r.bottom() - width + 1, r.width(), width), color);
    painter.fillRect(QRect(r.left(), r.top(), width, r.height()), color);
    painter.fillRect(QRect(r.right() - width + 1, r.top(), width, r.height()), color);
}

} // namespace duo::app
