#include "pane_widget.h"

#include <QDir>
#include <algorithm>
#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include "address_field.h"
#include "duo/core/window_metrics.h"
#include "file_list_view.h"
#include "folder_popup.h"
#include "folder_tree_view.h"
#include "icon_list_view.h"
#include "navigation_button.h"
#include "navigation_keys.h"
#include "refresh_button.h"
#include "segment_bar.h"
#include "tree_button.h"
#include "view_mode_button.h"

namespace duo::app {

namespace {

constexpr int kBorder = 2; // room for the active accent border
constexpr int kTreeMinimumWidth = 120; // the automatic width is never smaller
constexpr int kHistoryMenuSize = 20;   // previous places in the menu of the back button
constexpr int kHistoryMenuTextWidth = 480; // logical pixels; longer paths are elided in the middle
constexpr int kOverflowPopup = -2;         // the « list in PaneWidget::m_closedPopup
constexpr int kReplayWindowMs = 250;       // a replayed press comes at once

} // namespace

PaneWidget::PaneWidget(core::WindowLayoutState &state, core::PaneList &list,
                       core::PaneTree &tree, QWidget *parent)
    : QWidget(parent)
    , m_state(state)
    , m_list(list)
    , m_tree(tree)
    , m_side(list.side())
    , m_navigator(state, list)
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

    // The navigation row: the tree toggle, back, forward, up, and the address field.
    auto *navigationRow = new QHBoxLayout;
    navigationRow->setSpacing(2);
    m_treeButton = new TreeButton(this);
    navigationRow->addWidget(m_treeButton);
    m_backButton = new NavigationButton(NavigationButton::Arrow::Left, this);
    m_forwardButton = new NavigationButton(NavigationButton::Arrow::Right, this);
    m_upButton = new NavigationButton(NavigationButton::Arrow::Up, this);
    const auto describe = [](NavigationButton *button, const QString &text) {
        button->setToolTip(text);
        button->setAccessibleName(text);
    };
    describe(m_backButton, tr("Back (%1)").arg(navigationShortcutText(NavigationAction::Back)));
    describe(m_forwardButton,
             tr("Forward (%1)").arg(navigationShortcutText(NavigationAction::Forward)));
    describe(m_upButton, tr("Up (%1)").arg(navigationShortcutText(NavigationAction::Up)));
    navigationRow->addWidget(m_backButton);
    navigationRow->addWidget(m_forwardButton);
    navigationRow->addWidget(m_upButton);
    m_address = new AddressField(this);
    m_address->setAccessibleName(tr("Address"));
    navigationRow->addWidget(m_address, 1);
    layout->addLayout(navigationRow);
    const auto onButton = [this](NavigationAction action) {
        return [this, action] {
            m_state.setActivePane(m_side);
            runNavigationAction(static_cast<int>(action));
        };
    };
    connect(m_backButton, &QToolButton::clicked, this, onButton(NavigationAction::Back));
    connect(m_forwardButton, &QToolButton::clicked, this, onButton(NavigationAction::Forward));
    connect(m_upButton, &QToolButton::clicked, this, onButton(NavigationAction::Up));
    m_backButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_backButton, &QWidget::customContextMenuRequested, this, &PaneWidget::showHistoryMenu);
    connect(m_address, &AddressField::submitted, this, &PaneWidget::submitAddress);
    connect(m_address, &AddressField::cancelled, this, [this] { currentView()->setFocus(); });
    SegmentBar *segments = m_address->segmentBar();
    connect(segments, &SegmentBar::segmentClicked, this, [this](int index) {
        m_state.setActivePane(m_side);
        m_navigator.openSegment(index);
    });
    connect(segments, &SegmentBar::arrowPressed, this, &PaneWidget::showSegmentDropDown);
    connect(segments, &SegmentBar::overflowPressed, this, &PaneWidget::showHiddenSegmentsMenu);
    segments->installEventFilter(this);
    connect(m_treeButton, &QToolButton::clicked, this, [this] {
        m_state.setActivePane(m_side);
        m_tree.toggleVisible();
    });

    // The body: the tree (when shown) and the list, the border between them can be dragged.
    m_body = new QSplitter(Qt::Horizontal, this);
    m_body->setChildrenCollapsible(false);
    m_treeView = new FolderTreeView(m_tree, m_body);
    m_treeView->setMinimumWidth(60);

    // The list: the table or the icons (two views on the one model), or a plain text in its
    // place when the folder is unavailable; above it the vanished-folder bar.
    auto *listColumn = new QWidget(m_body);
    auto *listLayout = new QVBoxLayout(listColumn);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->setSpacing(0);
    m_noticeBar = new QFrame(listColumn);
    m_noticeBar->setObjectName(QStringLiteral("vanishedFolderBar"));
    m_noticeBar->setAutoFillBackground(true);
    m_noticeBar->setBackgroundRole(QPalette::ToolTipBase);
    m_noticeBar->setForegroundRole(QPalette::ToolTipText);
    auto *noticeLayout = new QHBoxLayout(m_noticeBar);
    noticeLayout->setContentsMargins(6, 2, 2, 2);
    noticeLayout->setSpacing(4);
    m_noticeText = new QLabel(m_noticeBar);
    m_noticeText->setMinimumWidth(1); // a long path must not widen the pane
    m_noticeText->setForegroundRole(QPalette::ToolTipText);
    noticeLayout->addWidget(m_noticeText, 1);
    auto *noticeClose = new QToolButton(m_noticeBar);
    noticeClose->setAutoRaise(true);
    noticeClose->setText(QStringLiteral("×"));
    noticeClose->setToolTip(tr("Close"));
    noticeClose->setAccessibleName(tr("Close"));
    noticeClose->setFocusPolicy(Qt::NoFocus);
    noticeLayout->addWidget(noticeClose);
    connect(noticeClose, &QToolButton::clicked, this, [this] { m_list.dismissVanishedNotice(); });
    m_noticeBar->hide();
    listLayout->addWidget(m_noticeBar);
    m_listArea = new QStackedWidget(listColumn);
    listLayout->addWidget(m_listArea, 1);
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
    m_body->addWidget(m_treeView);
    m_body->addWidget(listColumn);
    m_body->setStretchFactor(0, 0);
    m_body->setStretchFactor(1, 1);
    layout->addWidget(m_body, 1);
    connect(m_body, &QSplitter::splitterMoved, this, [this] {
        m_tree.setWidth(m_body->sizes().value(0));
    });

    // The pane status bar: the counts on the left (they may be cut when the pane is narrow),
    // the refresh and view mode buttons at the right edge (never hidden).
    auto *statusRow = new QHBoxLayout;
    statusRow->setSpacing(2);
    m_status = addPart(statusRow, 1);
    m_refreshButton = new RefreshButton(this);
    statusRow->addWidget(m_refreshButton);
    connect(m_refreshButton, &QToolButton::clicked, this, [this] {
        m_state.setActivePane(m_side);
        if (m_list.canStop())
            m_list.stop();
        else
            m_list.refresh();
    });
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
    m_treeView->viewport()->installEventFilter(this);
    m_treeView->installEventFilter(this);
    m_address->installEventFilter(this);

    // Enter or a double-click on a folder opens it in the current tab (both views).
    for (QAbstractItemView *view : {static_cast<QAbstractItemView *>(m_listView),
                                    static_cast<QAbstractItemView *>(m_iconView)}) {
        connect(view, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex &index) {
            if (index.isValid())
                m_navigator.openItem(index.row());
        });
    }

    connect(&m_list, &core::PaneList::statusChanged, this, &PaneWidget::refreshList);
    connect(&m_list, &core::PaneList::viewChanged, this, &PaneWidget::refreshList);
    connect(&m_list, &core::PaneList::canStopChanged, this, &PaneWidget::refreshRefreshButton);
    connect(&m_list, &core::PaneList::vanishedNoticeChanged, this, &PaneWidget::refreshNotice);
    connect(&m_tree, &core::PaneTree::stateChanged, this, &PaneWidget::refreshTree);
    connect(m_treeView, &FolderTreeView::contentWidthChanged, this, [this] {
        if (m_tree.width() == 0)
            applyTreeWidth();
    });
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
    refreshNavigation();
    refreshTree();
    refreshList();
    refreshRefreshButton();
    refreshNotice();
    update(); // the active border
}

void PaneWidget::refreshRefreshButton()
{
    m_refreshButton->setStopShown(m_list.canStop(),
                                  navigationShortcutText(NavigationAction::Refresh));
}

void PaneWidget::refreshNotice()
{
    const auto &notice = m_list.vanishedNotice();
    if (!notice) {
        m_noticeBar->hide();
        return;
    }
    const QString text = tr("Folder %1 no longer exists, opened %2")
                             .arg(notice->folderName, QDir::toNativeSeparators(notice->openedPath));
    m_noticeText->setText(text);
    m_noticeText->setToolTip(text);
    m_noticeBar->show();
}

void PaneWidget::refreshNavigation()
{
    m_backButton->setEnabled(m_navigator.canGoBack());
    m_forwardButton->setEnabled(m_navigator.canGoForward());
    m_upButton->setEnabled(m_navigator.canGoUp());
    m_address->setPath(m_navigator.currentDisplayPath());
    QStringList names;
    for (const core::AddressSegment &segment : m_navigator.segments())
        names << segment.name;
    m_address->setSegments(names);
}

void PaneWidget::runNavigationAction(int action)
{
    switch (static_cast<NavigationAction>(action)) {
    case NavigationAction::Back:
        m_navigator.goBack();
        break;
    case NavigationAction::Forward:
        m_navigator.goForward();
        break;
    case NavigationAction::Up:
        m_navigator.goUp();
        break;
    case NavigationAction::EditAddress:
        m_address->startEditing();
        break;
    case NavigationAction::Refresh:
        m_list.refresh();
        break;
    }
}

void PaneWidget::showHistoryMenu()
{
    const QStringList places = m_navigator.previousPlaces();
    if (places.isEmpty())
        return;
    m_state.setActivePane(m_side);
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const QFontMetrics metrics = menu->fontMetrics();
    for (int i = 0; i < std::min<int>(kHistoryMenuSize, static_cast<int>(places.size())); ++i) {
        QString text = metrics.elidedText(places[i], Qt::ElideMiddle, kHistoryMenuTextWidth);
        text.replace(QLatin1Char('&'), QLatin1String("&&")); // not a mnemonic
        menu->addAction(text, this, [this, i] { m_navigator.goToHistoryEntry(i); });
    }
    menu->popup(m_backButton->mapToGlobal(QPoint(0, m_backButton->height())));
}

FolderPopup *PaneWidget::folderPopup() const
{
    return m_folderPopup.data();
}

bool PaneWidget::isReplayOfClosingPress(int which) const
{
    return m_closedPopup == which && m_popupClosedClock.isValid()
           && m_popupClosedClock.elapsed() < kReplayWindowMs;
}

void PaneWidget::notePopupClosed(int which)
{
    m_closedPopup = which;
    m_popupClosedClock.start();
}

QPoint PaneWidget::belowAddress(int segmentBarX) const
{
    const SegmentBar *segments = m_address->segmentBar();
    return {segments->mapToGlobal(QPoint(segmentBarX, 0)).x(),
            m_address->mapToGlobal(QPoint(0, m_address->height())).y()};
}

void PaneWidget::showSegmentDropDown(int index)
{
    m_state.setActivePane(m_side);
    if (isReplayOfClosingPress(index))
        return;
    std::unique_ptr<core::FolderDropDown> dropDown = m_navigator.dropDownFor(index);
    if (!dropDown)
        return;
    SegmentBar *segments = m_address->segmentBar();
    auto *popup = new FolderPopup(std::move(dropDown), this);
    m_folderPopup = popup;
    segments->setOpenArrow(index);
    connect(popup, &FolderPopup::closed, this, [this, index] {
        m_address->segmentBar()->setOpenArrow(-1);
        notePopupClosed(index);
    });
    connect(popup, &FolderPopup::activated, this, [this](const QString &path) {
        m_navigator.openFolder(path);
        currentView()->setFocus();
    });
    popup->popup(belowAddress(segments->arrowRect(index).left()));
}

void PaneWidget::showHiddenSegmentsMenu()
{
    m_state.setActivePane(m_side);
    if (isReplayOfClosingPress(kOverflowPopup))
        return;
    SegmentBar *segments = m_address->segmentBar();
    const QList<core::AddressSegment> all = m_navigator.segments();
    const int hidden = std::min<int>(segments->hiddenCount(), static_cast<int>(all.size()));
    if (hidden <= 0)
        return;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    for (int i = 0; i < hidden; ++i) {
        QString text = all[i].name;
        text.replace(QLatin1Char('&'), QLatin1String("&&")); // not a mnemonic
        menu->addAction(text, this, [this, i] { m_navigator.openSegment(i); });
    }
    connect(menu, &QMenu::aboutToHide, this, [this] { notePopupClosed(kOverflowPopup); });
    menu->popup(belowAddress(segments->overflowRect().left()));
}

void PaneWidget::submitAddress(const QString &text)
{
    if (text.trimmed().isEmpty()) {
        m_address->restorePath();
        currentView()->setFocus();
        return;
    }
    if (m_navigator.navigateToTypedPath(text) == core::TypedPathResult::NotFound) {
        m_address->showError(tr("Folder not found"));
        return;
    }
    m_address->restorePath();
    currentView()->setFocus();
}

void PaneWidget::refreshTree()
{
    const bool shown = m_tree.isVisible();
    m_treeButton->setTreeShown(shown);
    if (m_treeView->isVisibleTo(this) != shown) {
        const bool hadFocus = m_treeView->hasFocus();
        m_treeView->setVisible(shown);
        if (hadFocus && !shown)
            currentView()->setFocus();
    }
    if (shown)
        applyTreeWidth();
}

void PaneWidget::applyTreeWidth()
{
    if (!m_tree.isVisible())
        return;
    const int handle = m_body->handleWidth();
    const int total = m_body->width() - handle;
    if (total <= 0)
        return;
    int width = m_tree.width();
    if (width <= 0) {
        width = std::clamp(m_treeView->contentWidth(), kTreeMinimumWidth,
                           std::max(kTreeMinimumWidth, m_body->width() / 3));
    }
    const QList<int> sizes = m_body->sizes();
    if (sizes.value(0) == width)
        return;
    m_body->setSizes({width, std::max(1, total - width)});
}

void PaneWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    // The automatic width depends on the pane's width (a third at most). A width set by the
    // user stays: the list takes the change (stretch).
    if (m_tree.width() == 0)
        applyTreeWidth();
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
    case Status::Stopped:
        status = tr("Reading stopped");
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
            reason = m_list.waitingForVolume() ? tr("Drive unavailable")
                                               : tr("The device is not ready.");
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

// Programmable mouse buttons set to "double-click" send two left clicks with SendInput at
// once: both presses get the same time stamp, and Qt makes a double-click only when the time
// between the presses is more than 0 ms (task 013-fix-1). Such a second press on the same
// viewport, at the same place and within the double-click time, is turned into the
// double-click Qt would have sent, so the view handles it as a normal double-click.
// Middle-button presses do nothing in the list and the tree (a new tab comes with C5).
bool PaneWidget::filterViewportPress(QWidget *viewport, QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton)
        return true;
    if (event->type() != QEvent::MouseButtonPress || event->button() != Qt::LeftButton)
        return false;
    const QPoint position = event->position().toPoint();
    const bool sameTime = m_pressViewport == viewport && m_pressTimestamp == event->timestamp()
                          && m_pressClock.isValid()
                          && m_pressClock.elapsed() < QApplication::doubleClickInterval()
                          && (position - m_pressPosition).manhattanLength()
                                 <= QApplication::startDragDistance();
    m_pressViewport = viewport;
    m_pressTimestamp = event->timestamp();
    m_pressPosition = position;
    m_pressClock.start();
    if (!sameTime)
        return false;
    m_pressViewport.clear(); // a third press is a new click, as in Qt
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, event->position(),
                            event->scenePosition(), event->globalPosition(), event->button(),
                            event->buttons(), event->modifiers(), event->pointingDevice());
    doubleClick.setTimestamp(event->timestamp());
    QCoreApplication::sendEvent(viewport, &doubleClick);
    return true;
}

bool PaneWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::FocusIn)
        m_state.setActivePane(m_side);
    const bool viewport = watched == m_listView->viewport() || watched == m_iconView->viewport()
                          || watched == m_treeView->viewport();
    if (viewport
        && (event->type() == QEvent::MouseButtonPress
            || event->type() == QEvent::MouseButtonRelease
            || event->type() == QEvent::MouseButtonDblClick)) {
        const Qt::MouseButton button = static_cast<QMouseEvent *>(event)->button();
        if (button != Qt::BackButton && button != Qt::ForwardButton
            && filterViewportPress(static_cast<QWidget *>(watched),
                                   static_cast<QMouseEvent *>(event)))
            return true;
    }
    if (event->type() == QEvent::MouseButtonPress) {
        // The mouse side buttons: back and forward, anywhere over the pane.
        const Qt::MouseButton button = static_cast<QMouseEvent *>(event)->button();
        if (button == Qt::BackButton || button == Qt::ForwardButton) {
            runNavigationAction(static_cast<int>(button == Qt::BackButton
                                                     ? NavigationAction::Back
                                                     : NavigationAction::Forward));
            return true;
        }
    }
    // Navigation keys in the list and the tree (not in a text field).
    if (event->type() == QEvent::KeyPress && watched != m_address) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            if (watched == m_listView || watched == m_iconView) {
                if (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::KeypadModifier)
                    m_navigator.openItem(m_list.model()->focusedRow());
                return true;
            }
        } else if (const auto action = navigationActionFor(*key)) {
            runNavigationAction(static_cast<int>(*action));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void PaneWidget::mousePressEvent(QMouseEvent *event)
{
    m_state.setActivePane(m_side);
    if (event->button() == Qt::BackButton || event->button() == Qt::ForwardButton) {
        runNavigationAction(static_cast<int>(event->button() == Qt::BackButton
                                                 ? NavigationAction::Back
                                                 : NavigationAction::Forward));
        event->accept();
        return;
    }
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
