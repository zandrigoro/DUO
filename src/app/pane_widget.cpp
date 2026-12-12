#include "pane_widget.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <algorithm>
#include <climits>
#include <functional>
#include <initializer_list>
#include <QApplication>
#include <QDrag>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QItemSelection>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include "address_field.h"
#include "duo/core/platform/clipboard_files.h"
#include "duo/core/platform/path_case.h"
#include "duo/core/transfers/transfer_names.h"
#include "drop_arrow_button.h"
#include "copy_name_box.h"
#include "file_action_texts.h"
#include "duo/core/window_metrics.h"
#include "file_list_view.h"
#include "folder_popup.h"
#include "folder_tree_view.h"
#include "history_popup.h"
#include "icon_list_view.h"
#include "navigation_button.h"
#include "navigation_keys.h"
#include "pane_drop.h"
#include "popup_replay.h"
#include "refresh_button.h"
#include "list_icons.h"
#include "rename_editor.h"
#include "filter_chips.h"
#include "filter_popup.h"
#include "filter_texts.h"
#include "search_row.h"
#include "segment_bar.h"
#include "selection_texts.h"
#include "tab_bar.h"
#include "tab_list_popup.h"
#include "transfer_texts.h"
#include "tree_button.h"
#include "view_mode_button.h"

namespace duo::app {

namespace {

constexpr int kBorder = 2; // room for the active accent border
constexpr int kTreeMinimumWidth = 120; // the automatic width is never smaller
constexpr int kHistoryMenuSize = 20;   // previous places in the menu of the back button
constexpr int kHistoryMenuTextWidth = 480; // logical pixels; longer paths are elided in the middle
constexpr int kOverflowPopup = -2;         // the « list in PaneWidget::m_closedPopup
constexpr int kAllTabsPopup = -3;          // the "All tabs" list in PaneWidget::m_closedPopup
constexpr int kHistoryPopup = -4;          // the history journal in PaneWidget::m_closedPopup
constexpr int kReplayWindowMs = 250;       // a replayed press comes at once

// The « menu of the hidden segments; each item carries its segment index (QAction::data).
// QMenu triggers an item on any button and ignores the modifiers, so the release is handled
// here: a plain click is left to the menu (current tab); Ctrl+click and a middle click call
// `open` (a new tab behind) and keep the menu open, with a small grey dot at the right edge
// of the item (painted, no font glyph) until it closes; Ctrl+Shift+click and Shift+middle
// click close the menu and call `open` (a new tab in front).
class HiddenSegmentsMenu : public QMenu
{
public:
    HiddenSegmentsMenu(std::function<void(int, OpenIn)> open, QWidget *parent)
        : QMenu(parent)
        , m_open(std::move(open))
    {
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        // A click outside only closes the menu (see popup_replay.h).
        if (!rect().contains(event->position().toPoint()))
            dropReplayOf(*event);
        QMenu::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const OpenIn openIn = openInFor(event->button(), event->modifiers());
        if (openIn == OpenIn::CurrentTab) {
            QMenu::mouseReleaseEvent(event);
            return;
        }
        event->accept();
        QAction *action = actionAt(event->position().toPoint());
        if (!action || !action->isEnabled())
            return; // not on an item: nothing, as a click on a separator
        const int index = action->data().toInt();
        if (openIn == OpenIn::NewTabBehind) {
            m_openedBehind.insert(index);
            update(actionGeometry(action));
            m_open(index, openIn);
            return;
        }
        const auto open = m_open; // the menu is deleted later after close()
        close();
        open(index, openIn);
    }

    void paintEvent(QPaintEvent *event) override
    {
        QMenu::paintEvent(event);
        if (m_openedBehind.isEmpty())
            return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        for (QAction *action : actions()) {
            if (!m_openedBehind.contains(action->data().toInt()))
                continue;
            const QRect item = actionGeometry(action);
            QColor color = palette().color(QPalette::PlaceholderText);
            if (action == activeAction()) {
                color = palette().color(QPalette::HighlightedText);
                color.setAlphaF(0.7f);
            }
            painter.setBrush(color);
            const qreal radius = 2.5;
            painter.drawEllipse(QPointF(item.right() - 8, QRectF(item).center().y()), radius, radius);
        }
    }

private:
    std::function<void(int, OpenIn)> m_open;
    QSet<int> m_openedBehind;
};

} // namespace

PaneWidget::PaneWidget(core::WindowLayoutState &state, core::PaneList &list,
                       core::PaneTree &tree, core::HistoryStore &history,
                       core::FileActions &actions, core::FileOpener &opener,
                       core::FileDrag &drag, QWidget *parent)
    : QWidget(parent)
    , m_state(state)
    , m_list(list)
    , m_tree(tree)
    , m_history(history)
    , m_actions(actions)
    , m_opener(opener)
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

    // The tab row: the tabs and, always at its right end, ▾ "All tabs".
    auto *tabRow = new QHBoxLayout;
    tabRow->setSpacing(2);
    m_tabBar = new TabBar(this);
    tabRow->addWidget(m_tabBar, 1);
    m_allTabsButton = new DropArrowButton(DropArrowButton::Sign::UpDown, this);
    m_allTabsButton->setToolTip(tr("All tabs"));
    m_allTabsButton->setAccessibleName(tr("All tabs"));
    m_allTabsButton->setFixedHeight(m_tabBar->sizeHint().height());
    tabRow->addWidget(m_allTabsButton);
    layout->addLayout(tabRow);
    connect(m_allTabsButton, &QToolButton::pressed, this, &PaneWidget::showAllTabs);
    connect(m_tabBar, &TabBar::tabClicked, this, [this](int index) {
        m_state.setActivePane(m_side);
        m_state.setActiveTabIndex(m_side, index);
    });
    const auto closeTab = [this](int index) {
        m_state.setActivePane(m_side);
        m_state.closeTab(m_side, index);
    };
    connect(m_tabBar, &TabBar::closeClicked, this, closeTab);
    connect(m_tabBar, &TabBar::middleClicked, this, closeTab);
    connect(m_tabBar, &TabBar::emptyDoubleClicked, this, [this] {
        m_state.setActivePane(m_side);
        m_state.newTab(m_side);
    });
    connect(m_tabBar, &TabBar::contextMenuRequested, this,
            [this](int index, const QPoint &position) { showTabMenu(index, position); });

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
    // ▾ "History": the journal of the places visited in both panes, always shown.
    m_historyButton = new DropArrowButton(DropArrowButton::Sign::Clock, this);
    m_historyButton->setToolTip(tr("History"));
    m_historyButton->setAccessibleName(tr("History"));
    m_historyButton->setFixedHeight(m_address->sizeHint().height());
    navigationRow->addWidget(m_historyButton);
    // The lens at the right end: shows and hides the search row (task 035).
    m_searchButton = new SearchButton(this);
    m_searchButton->setFixedHeight(m_address->sizeHint().height());
    navigationRow->addWidget(m_searchButton);
    layout->addLayout(navigationRow);
    connect(m_searchButton, &QToolButton::clicked, this, [this] {
        m_state.setActivePane(m_side);
        if (m_list.searchRowShown()) {
            m_list.setSearchRowShown(false); // and the text is cleared
            currentView()->setFocus();
        } else {
            showSearch();
        }
    });

    // The search row: the field and the "in subfolders" tick (task 035).
    m_searchRow = new SearchRow(this);
    m_searchRow->hide();
    layout->addWidget(m_searchRow);
    m_searchRow->field()->installEventFilter(this);
    connect(m_searchRow, &SearchRow::textEdited, this, [this](const QString &text) {
        m_state.setActivePane(m_side);
        m_list.setSearchText(text);
    });
    connect(m_searchRow, &SearchRow::subfoldersToggled, this, [this](bool on) {
        m_state.setActivePane(m_side);
        m_list.setSearchInSubfolders(on);
    });
    connect(m_searchRow, &SearchRow::leaveRequested, this, [this] { currentView()->setFocus(); });
    // Filters by column (task 036).
    connect(m_searchRow->filtersButton(), &QToolButton::clicked, this, [this] { showFilters(); });
    connect(m_searchRow->chips(), &FilterChips::removeRequested, this, [this](core::FileListColumn column) {
        m_state.setActivePane(m_side);
        m_list.setColumnFilter(column, {});
    });
    connect(m_searchRow->chips(), &FilterChips::chipClicked, this,
            [this](core::FileListColumn column) { showFilters(column); });
    connect(m_searchRow, &SearchRow::enterRequested, this, [this] {
        core::FileListModel *model = m_list.model();
        if (model->rowCount() > 0) {
            model->selectRow(0, core::FileListModel::SelectMode::Only);
            currentView()->setCurrentIndex(model->index(0, 0));
            currentView()->scrollTo(model->index(0, 0));
        }
        currentView()->setFocus();
    });
    connect(m_historyButton, &QToolButton::pressed, this, &PaneWidget::showHistory);
    connect(m_address, &QLineEdit::textEdited, this, &PaneWidget::updateTypingList);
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
    connect(segments, &SegmentBar::segmentClicked, this,
            [this](int index, Qt::MouseButton button, Qt::KeyboardModifiers modifiers) {
                m_state.setActivePane(m_side);
                const OpenIn openIn = openInFor(button, modifiers);
                if (openIn == OpenIn::CurrentTab)
                    m_navigator.openSegment(index);
                else
                    m_navigator.openSegmentInNewTab(index, openIn == OpenIn::NewTabInFront);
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
    // In the smallest window the list gives its room to a transfer that asks (task 021).
    m_body->setMinimumHeight(1);
    layout->addWidget(m_body, 1);
    connect(m_body, &QSplitter::splitterMoved, this, [this] {
        m_tree.setWidth(m_body->sizes().value(0));
    });

    // The pane status bar: the counts on the left (they may be cut when the pane is narrow),
    // the refresh and view mode buttons at the right edge (never hidden).
    auto *statusRow = new QHBoxLayout;
    statusRow->setSpacing(2);
    m_spinner = new Spinner(this);
    statusRow->addWidget(m_spinner);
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

    // Enter or a double-click opens a folder in the current tab, a file in its program (both views).
    for (QAbstractItemView *view : {static_cast<QAbstractItemView *>(m_listView),
                                    static_cast<QAbstractItemView *>(m_iconView)}) {
        connect(view, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex &index) {
            if (index.isValid() && index.column() == static_cast<int>(core::FileListColumn::Folder)
                && m_list.showsResults()) {
                openResultFolder(index.row());
                return;
            }
            if (index.isValid() && !m_navigator.openItem(index.row()))
                m_opener.open(m_navigator.fileOfRow(index.row()));
        });
    }

    // Files dragged into the pane (tasks 031 and 032): the list, the tabs, the tree, the address segments.
    for (DropTarget *target : std::initializer_list<DropTarget *>{
             new PaneDrop(m_list, drag, *m_listView, *m_iconView, this),
             new TabDrop(m_state, m_side, drag, *m_tabBar, this), new TreeDrop(m_tree, drag, *m_treeView, this),
             new SegmentDrop(m_navigator, drag, *m_address->segmentBar(), this)})
        connect(target, &DropTarget::dropped, this, &PaneWidget::dropped);
    m_listView->onDrag = [this](int row) { startDrag(row); };
    m_iconView->onDrag = m_listView->onDrag;
    m_treeView->onDrag = [this](const QModelIndex &index) { startTreeDrag(index); };

    m_slowClickTimer.setSingleShot(true);
    connect(&m_slowClickTimer, &QTimer::timeout, this, [this] {
        const QModelIndex index = m_slowClick;
        m_slowClick = QPersistentModelIndex();
        if (index.isValid() && currentView()->hasFocus() && currentView()->currentIndex().row() == index.row()
            && !QApplication::activePopupWidget())
            startRenameAt(index, m_slowClickSelect);
    });

    constexpr int kStatusPauseMs = 100;
    m_statusPause.setSingleShot(true);
    m_statusPause.setInterval(kStatusPauseMs);
    connect(&m_statusPause, &QTimer::timeout, this, [this] {
        if (m_statusOutdated)
            refreshStatusSoon();
    });
    connect(m_list.model(), &core::FileListModel::selectionChanged, this, &PaneWidget::refreshStatusSoon);
    connect(&m_list, &core::PaneList::statusChanged, this, &PaneWidget::refreshList);
    connect(&m_list, &core::PaneList::statusChanged, this, &PaneWidget::selectWaitingNames);
    connect(m_list.model(), &core::FileListModel::refreshed, this, &PaneWidget::selectWaitingNames);
    connect(&m_list, &core::PaneList::viewChanged, this, &PaneWidget::refreshList);
    connect(&m_list, &core::PaneList::canStopChanged, this, &PaneWidget::refreshRefreshButton);
    connect(&m_list, &core::PaneList::vanishedNoticeChanged, this, &PaneWidget::refreshNotice);
    connect(&m_list, &core::PaneList::searchChanged, this, &PaneWidget::refreshSearch);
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

QString PaneWidget::shownFolder() const
{
    if (m_list.status() != core::PaneList::Status::Ready)
        return {};
    return m_list.folderPath();
}

QStringList PaneWidget::selectedNames() const
{
    if (m_list.status() != core::PaneList::Status::Ready)
        return {};
    return m_list.model()->namesToActOn();
}

std::optional<qint64> PaneWidget::selectedFolders() const
{
    const core::FileListModel::Selection &selection = m_list.model()->selection();
    if (m_list.status() != core::PaneList::Status::Ready || selection.items == 0)
        return std::nullopt;
    return selection.folders;
}

void PaneWidget::selectNamesWhenShown(const QStringList &names)
{
    m_namesToSelect = names;
    m_selectClock.start();
    m_list.refreshAfterChange(); // search results: only looked at again, not searched again
    selectWaitingNames();
}

void PaneWidget::selectWaitingNames()
{
    constexpr qint64 kSelectWaitMs = 5000;
    if (m_namesToSelect.isEmpty())
        return;
    if (m_selectClock.elapsed() > kSelectWaitMs) {
        m_namesToSelect.clear();
        m_newItem.clear();
        return;
    }
    if (m_list.status() != core::PaneList::Status::Ready)
        return;
    const Qt::CaseSensitivity nameCase =
        core::platform::defaultPathCaseSensitivity(m_list.folderPath());
    core::FileListModel *model = m_list.model();
    const int found = model->selectNames(m_namesToSelect, nameCase);
    if (found == 0)
        return;
    const int first = model->focusedRow();
    currentView()->scrollTo(model->index(first, 0));
    if (found >= m_namesToSelect.size())
        m_namesToSelect.clear();
    // The folder or file just created gets the editor, if the pane is still where it was made.
    if (!m_newItem.isEmpty() && !renameEditor()
        && QDir(m_list.folderPath()).filePath(model->itemAt(first).name) == m_newItem)
        startRenameAt(model->index(first, 0));
}

RenameEditor *PaneWidget::renameEditor() const
{
    return m_renameEditor && !m_renameEditor->isFinished() ? m_renameEditor.data() : nullptr;
}

void PaneWidget::finishRename()
{
    if (RenameEditor *editor = renameEditor())
        editor->leave();
}

void PaneWidget::startRename(RenameEditor::Select select)
{
    // Several selected: the item under the cursor only (batch rename is a later feature).
    if (!shownFolder().isEmpty() && currentView()->currentIndex().isValid())
        startRenameAt(currentView()->currentIndex(), select);
}

void PaneWidget::startRenameAt(const QModelIndex &index, RenameEditor::Select select)
{
    finishRename();
    m_slowClickTimer.stop();
    const QString folder = shownFolder();
    if (folder.isEmpty() || !index.isValid())
        return;
    const QString name = index.data(core::FileListModel::FullNameRole).toString();
    // A search result may be in a subfolder (task 035).
    const QString path = QDir(folder).filePath(index.data(core::FileListModel::RelativePathRole).toString());
    m_renamesNewItem = path == m_newItem;
    m_newItem.clear();
    m_renameFolder = QFileInfo(path).absolutePath();
    const bool icons = currentView() == m_iconView;
    QAbstractItemView *view = currentView();
    view->scrollTo(index.siblingAtColumn(icons ? m_iconView->modelColumn() : 0));
    m_renameEditor = new RenameEditor(
        view, index.siblingAtColumn(icons ? m_iconView->modelColumn() : 0), name,
        index.data(core::FileListModel::IsFolderRole).toBool(), icons,
        [this, icons](const QModelIndex &item) {
            return icons ? m_iconView->nameTextRect(item) : m_listView->nameTextRect(item);
        },
        [this, path](const QString &text) {
            return FileActionTexts::nameProblem(m_actions.checkName(path, text));
        },
        select);
    m_renameEditor->setAccessibleName(
        fileActionName(select == RenameEditor::Select::Extension ? FileAction::ChangeExtension : FileAction::Rename));
    connect(m_renameEditor, &RenameEditor::submitted, this, [this](const QString &text) { renameTo(text, false); });
    connect(m_renameEditor, &RenameEditor::left, this, [this](const QString &text) { renameTo(text, true); });
}

void PaneWidget::renameTo(const QString &name, bool leaving)
{
    RenameEditor *editor = renameEditor();
    if (!editor)
        return;
    const QString old = editor->originalName();
    if (name == old) {
        editor->finish();
        return;
    }
    const QString path = QDir(m_renameFolder).filePath(old);
    if (leaving)
        editor->finish(); // whatever comes: the user is elsewhere already
    const core::FileActionResult result = m_actions.rename(path, name, m_renamesNewItem);
    if (!result.ok) {
        const QString reason = FileActionTexts::renameReason(old, result);
        if (leaving)
            emit notice(FileActionTexts::notRenamed(old, reason), true);
        else
            editor->showError(reason);
        return;
    }
    if (!leaving) {
        editor->finish();
        // It may have another place in the list now. A search result keeps its folder.
        const QString relative = QDir(shownFolder()).relativeFilePath(QDir(m_renameFolder).filePath(name));
        selectNamesWhenShown({m_list.showsResults() ? relative : name});
    }
    emit notice(m_renamesNewItem ? FileActionTexts::created(name, QFileInfo(result.path).isDir())
                                 : FileActionTexts::renamed(old, name),
                false);
}

CopyNameBox *PaneWidget::copyNameBox() const
{
    return m_copyNameBox;
}

void PaneWidget::askCopyName(const QString &source)
{
    closeCopyName();
    const QFileInfo info(source);
    const QString folder = info.absolutePath();
    const bool isFolder = info.isDir() && !info.isSymLink();
    m_copyNameBox = new CopyNameBox(m_listArea, source, core::copyName(folder, info.fileName(), isFolder), isFolder,
                                    [this, folder](const QString &name) {
                                        return FileActionTexts::nameProblem(m_actions.checkNewName(folder, name));
                                    });
    connect(m_copyNameBox, &CopyNameBox::submitted, this, [this, source](const QString &name) {
        closeCopyName();
        currentView()->setFocus();
        emit copyNamed(source, name);
    });
    connect(m_copyNameBox, &CopyNameBox::cancelled, this, [this] {
        closeCopyName();
        currentView()->setFocus();
        emit notice(TransferTexts::cancelledCopying(), false); // the user's will: no colour
    });
}

void PaneWidget::closeCopyName()
{
    if (!m_copyNameBox)
        return;
    m_copyNameBox->hide();
    m_copyNameBox->deleteLater();
    m_copyNameBox.clear();
}

void PaneWidget::createItem(FileAction action)
{
    const bool isFolder = action == FileAction::NewFolder;
    if (!isFolder) {
        startNewFile();
        return;
    }
    const QString folder = shownFolder();
    if (folder.isEmpty()) {
        emit notice(FileActionTexts::notCreated(FileActionTexts::noFolderReason(m_list.status()), isFolder), true);
        return;
    }
    const QString base = FileActionTexts::newItemName(action);
    const core::FileActionResult result = m_actions.createFolder(folder, base);
    if (!result.ok) {
        emit notice(FileActionTexts::notCreated(FileActionTexts::createReason(folder, result), isFolder), true);
        return;
    }
    currentView()->setFocus();
    const QString name = QFileInfo(result.path).fileName();
    m_newItem = QDir(folder).filePath(name);
    emit notice(FileActionTexts::created(name, isFolder), false);
    selectNamesWhenShown({name});
}

void PaneWidget::startNewFile()
{
    finishRename();
    m_slowClickTimer.stop();
    const QString folder = shownFolder();
    if (folder.isEmpty()) {
        emit notice(FileActionTexts::notCreated(FileActionTexts::noFolderReason(m_list.status()), false), true);
        return;
    }
    m_renameFolder = folder;
    m_newFileName = FileActionTexts::newItemName(FileAction::NewFile);
    const bool icons = currentView() == m_iconView;
    QWidget *row = nullptr;
    QRect name;
    if (icons) {
        const int height = m_iconView->fontMetrics().height() + 8;
        row = m_iconView->showPlaceholderRow(height);
        name = QRect(28, 0, std::max(1, row->width() - 32), height);
    } else {
        const int height = m_listView->oneRowHeight();
        row = m_listView->showPlaceholderRow(height);
        name = m_listView->placeholderNameRect(height);
    }
    auto *icon = new QLabel(row);
    icon->setPixmap(listIcons().file.pixmap(16, 16));
    icon->setGeometry(std::max(0, name.left() - 22), (name.height() - 16) / 2, 16, 16);
    icon->show();
    m_renameEditor = new RenameEditor(
        currentView(), row, m_newFileName,
        [this, icons](const QModelIndex &) {
            if (icons) {
                const int height = m_iconView->placeholderRow()->height();
                return QRect(28, 0, std::max(1, m_iconView->placeholderRow()->width() - 32), height);
            }
            return m_listView->placeholderNameRect(m_listView->placeholderRow()->height());
        },
        [this, folder](const QString &text) {
            const core::NameCheck check = m_actions.checkNewFileName(folder, text);
            return check.problem == core::NameProblem::Taken ? FileActionTexts::alreadyExists(text)
                                                             : FileActionTexts::nameProblem(check);
        });
    m_renameEditor->setAccessibleName(fileActionName(FileAction::NewFile));
    connect(m_renameEditor, &RenameEditor::submitted, this, &PaneWidget::createNamedFile);
    // Only Enter creates the file: leaving the editor is as Escape.
    connect(m_renameEditor, &RenameEditor::left, m_renameEditor, &RenameEditor::finish);
    connect(m_renameEditor, &RenameEditor::finished, this, [this, icons] {
        if (icons)
            m_iconView->hidePlaceholderRow();
        else
            m_listView->hidePlaceholderRow();
    });
}

void PaneWidget::createNamedFile(const QString &name)
{
    RenameEditor *editor = renameEditor();
    if (!editor)
        return;
    const QString folder = m_renameFolder;
    // The first name untouched: "New file (2).txt" when it is taken; a typed one is never changed.
    const core::FileActionResult result = m_actions.createFile(folder, name, name == m_newFileName);
    if (!result.ok && !result.check.ok()) {
        editor->showError(result.check.problem == core::NameProblem::Taken ? FileActionTexts::alreadyExists(name)
                                                                           : FileActionTexts::nameProblem(result.check));
        return;
    }
    editor->finish();
    currentView()->setFocus();
    if (!result.ok) {
        emit notice(FileActionTexts::notCreated(FileActionTexts::createReason(folder, result), false), true);
        return;
    }
    const QString made = QFileInfo(result.path).fileName();
    const bool hidden = QFileInfo(result.path).isHidden() && !m_list.model()->showHidden();
    emit notice(hidden ? FileActionTexts::createdHidden(made) : FileActionTexts::created(made, false), false);
    selectNamesWhenShown({made});
}

// A slow second click on the name of the selected item starts the rename: the item was the
// selected one before the press, the list had the keyboard for longer than a double-click, the
// button went up where it went down, and no second click followed in the double-click time.
void PaneWidget::followSlowClick(QObject *watched, QEvent *event)
{
    QAbstractItemView *view = currentView();
    if (event->type() == QEvent::FocusIn && watched == view)
        m_listFocusClock.start();
    if (event->type() == QEvent::MouseButtonRelease) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (watched == view->viewport() && m_slowClick.isValid() && mouse->button() == Qt::LeftButton
            && (mouse->position().toPoint() - m_slowClickPosition).manhattanLength()
                   < QApplication::startDragDistance())
            m_slowClickTimer.start(QApplication::doubleClickInterval());
        return;
    }
    if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonDblClick
        && event->type() != QEvent::KeyPress && event->type() != QEvent::FocusOut && event->type() != QEvent::Wheel)
        return;
    m_slowClickTimer.stop(); // the user does something else
    m_slowClick = QPersistentModelIndex();
    if (event->type() != QEvent::MouseButtonPress || watched != view->viewport() || shownFolder().isEmpty())
        return;
    const auto *mouse = static_cast<QMouseEvent *>(event);
    const QPoint position = mouse->position().toPoint();
    const QModelIndex index = view->indexAt(position);
    if (mouse->button() != Qt::LeftButton || mouse->modifiers() != Qt::NoModifier || !index.isValid()
        || index.row() != view->currentIndex().row() || !m_list.model()->isRowSelected(index.row())
        || m_list.model()->selection().items != 1
        || !m_listFocusClock.isValid() || m_listFocusClock.elapsed() < QApplication::doubleClickInterval())
        return;
    const QRect name = view == m_iconView ? m_iconView->nameTextRect(index) : m_listView->nameTextRect(index);
    if (name.contains(position))
        m_slowClickSelect = RenameEditor::Select::Base;
    else if (view == m_listView && m_listView->extTextRect(index).contains(position))
        m_slowClickSelect = RenameEditor::Select::Extension; // on the extension in the "Ext" column
    else
        return;
    m_slowClick = index;
    m_slowClickPosition = position;
}

void PaneWidget::startDrag(int row)
{
    m_slowClickTimer.stop();
    m_slowClick = QPersistentModelIndex();
    const core::platform::ClipboardFiles files =
        core::filesOfFolder(shownFolder(), selectedNames(), selectedFolders());
    dragFiles(*this, files, m_list.model()->itemAt(row).isFolder);
}

void PaneWidget::startTreeDrag(const QModelIndex &index)
{
    // An ordinary folder; not a disk, nor the home folder and its places at the top of the tree.
    const auto kind = static_cast<core::FolderTreeModel::NodeKind>(
        index.data(core::FolderTreeModel::NodeKindRole).toInt());
    const QString path = index.data(core::FolderTreeModel::PathRole).toString();
    if (kind != core::FolderTreeModel::NodeKind::Folder || path.isEmpty())
        return;
    core::platform::ClipboardFiles files;
    files.paths = {path};
    files.folders = 1;
    dragFiles(*this, files, true);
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

    m_places->setText(tr("%1: Places | Mine").arg(side));
    refreshTabs();
    refreshNavigation();
    refreshTree();
    refreshList();
    refreshRefreshButton();
    refreshNotice();
    refreshSearch();
    update(); // the active border
}

void PaneWidget::refreshRefreshButton()
{
    const bool searching = m_list.searchState() == core::PaneList::SearchState::Running;
    m_refreshButton->setStopShown(m_list.canStop(), navigationShortcutText(NavigationAction::Refresh),
                                  searching);
    m_spinner->setSpinning(searching);
}

void PaneWidget::showSearch()
{
    m_state.setActivePane(m_side);
    m_list.setSearchRowShown(true);
    refreshSearch();
    m_searchRow->field()->setFocus(Qt::ShortcutFocusReason);
    m_searchRow->field()->selectAll();
}

void PaneWidget::refreshSearch()
{
    const bool shown = m_list.searchRowShown();
    m_searchRow->setState(m_list.searchText(), m_list.searchInSubfolders());
    if (m_searchRow->isVisibleTo(this) != shown) {
        const bool hadFocus = m_searchRow->isAncestorOf(QApplication::focusWidget());
        m_searchRow->setVisible(shown);
        if (hadFocus && !shown)
            currentView()->setFocus();
    }
    m_searchButton->setRowShown(shown, searchShortcutText(SearchAction::ShowSearch));
    // The Filters button and the chips.
    const core::ColumnFilters &filters = m_list.columnFilters();
    m_searchRow->filtersButton()->setCount(filters.count());
    QList<FilterChip> chips;
    const QLocale locale;
    QString startFolder = QFileInfo(QDir::cleanPath(m_list.folderPath())).fileName();
    if (startFolder.isEmpty())
        startFolder = QDir::toNativeSeparators(m_list.folderPath());
    for (const core::FileListColumn column : m_list.filterColumns()) {
        if (!filters[column].isSet())
            continue;
        chips.append({column, m_list.model()->headerData(static_cast<int>(column), Qt::Horizontal).toString(),
                      FilterTexts::value(column, filters[column], locale, startFolder)});
    }
    m_searchRow->setChips(chips);
    refreshRefreshButton();
    refreshTabs();
}

FilterPopup *PaneWidget::filterPopup() const
{
    return m_filterPopup.data();
}

void PaneWidget::showFilters(std::optional<core::FileListColumn> column)
{
    m_state.setActivePane(m_side);
    if (m_filterPopup)
        m_filterPopup->close();
    auto *popup = new FilterPopup(m_list, this);
    m_filterPopup = popup;
    QToolButton *button = m_searchRow->filtersButton();
    popup->popup(button->mapToGlobal(QPoint(0, button->height() + 2)), column);
}

void PaneWidget::openResultFolder(int row)
{
    const core::FileListModel *model = m_list.model();
    if (row < 0 || row >= model->rowCount())
        return;
    const core::FolderItem &item = model->itemAt(row);
    const QString folder = QDir::cleanPath(QDir(m_list.folderPath()).filePath(item.folder));
    const QString name = item.name;
    m_state.setActivePane(m_side);
    if (m_navigator.openFolderInNewTab(folder, true))
        selectNamesWhenShown({name});
}

QString PaneWidget::searchStatus() const
{
    using State = core::PaneList::SearchState;
    const QLocale locale;
    const auto folders = static_cast<int>(std::min<qint64>(m_list.searchedFolders(), INT_MAX));
    const QString found = locale.toString(m_list.foundCount());
    QString text;
    switch (m_list.searchState()) {
    case State::None:
        return {};
    case State::Running:
        //: The pane status line while the search in subfolders runs. %n: folders read so far, %1: items found.
        return tr("Searching: %Ln folder(s) looked through, %1 found", nullptr, folders).arg(found);
    case State::Done:
        //: The pane status line when the search in subfolders is done. %1: items found, %n: folders read.
        text = tr("Found %1 in %Ln folder(s)", nullptr, folders).arg(found);
        break;
    case State::Stopped:
        //: The pane status line when the user stopped the search. %1: items found, %n: folders read.
        text = tr("Search stopped: %1 found, %Ln folder(s) looked through", nullptr, folders).arg(found);
        break;
    }
    const auto unreadable = static_cast<int>(std::min<qint64>(m_list.unreadableFolders(), INT_MAX));
    if (unreadable > 0) {
        //: The end of the search status line: folders the search could not read.
        const QString notRead = tr("%Ln folder(s) could not be read", nullptr, unreadable);
        //: The search status line: %1 what was found, %2 how many folders could not be read.
        text = tr("%1, %2", "search status, folders not read").arg(text, notRead);
    }
    return text;
}

QString PaneWidget::nothingFoundText() const
{
    const core::FileListModel *model = m_list.model();
    if (m_list.status() != core::PaneList::Status::Ready || model->rowCount() > 0)
        return {};
    if (m_list.columnFilters().any() && model->filteredOutCount() > 0) {
        if (m_list.searchState() == core::PaneList::SearchState::Running)
            return {};
        if (m_list.showsResults())
            //: In place of the list: the search found items, but the filters by column leave all of them out.
            return tr("Nothing found passes the filters. Remove a filter to see more.");
        //: In place of the list: the filters by column leave every item of the folder out.
        return tr("Nothing in this folder passes the filters. Remove a filter to see more.");
    }
    if (m_list.searchText().isEmpty())
        return {};
    if (m_list.showsResults()) {
        if (m_list.searchState() == core::PaneList::SearchState::Running)
            return {};
        QString folder = QFileInfo(QDir::cleanPath(m_list.folderPath())).fileName();
        if (folder.isEmpty())
            folder = QDir::toNativeSeparators(m_list.folderPath());
        //: In place of the list: the search in subfolders found nothing. %1: the search text, %2: the folder.
        return tr("Nothing named “%1” in “%2” and its subfolders.").arg(m_list.searchText(), folder);
    }
    if (model->filteredOutCount() == 0)
        return {}; // an empty folder
    //: In place of the list: no name in the folder has the text. %1: the search text.
    return tr("No names with “%1” in this folder. Tick “in subfolders” (Ins) to look deeper.")
        .arg(m_list.searchText());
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
    connect(popup, &FolderPopup::activated, this, [this](const QString &path, OpenIn openIn) {
        openPath(path, openIn);
        if (openIn != OpenIn::NewTabBehind) // else the list stays open and keeps the focus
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
    auto *menu = new HiddenSegmentsMenu(
        [this](int segment, OpenIn openIn) {
            m_navigator.openSegmentInNewTab(segment, openIn == OpenIn::NewTabInFront);
        },
        this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    for (int i = 0; i < hidden; ++i) {
        QString text = all[i].name;
        text.replace(QLatin1Char('&'), QLatin1String("&&")); // not a mnemonic
        QAction *action = menu->addAction(text, this, [this, i] { m_navigator.openSegment(i); });
        action->setData(i);
    }
    connect(menu, &QMenu::aboutToHide, this, [this] { notePopupClosed(kOverflowPopup); });
    menu->popup(belowAddress(segments->overflowRect().left()));
}

void PaneWidget::submitAddress(const QString &text)
{
    closeTypingList();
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
    closeTypingList(); // placed for the old size
    // The automatic width depends on the pane's width (a third at most). A width set by the
    // user stays: the list takes the change (stretch).
    if (m_tree.width() == 0)
        applyTreeWidth();
}

void PaneWidget::refreshStatusSoon()
{
    m_statusOutdated = m_statusPause.isActive();
    if (m_statusOutdated)
        return;
    refreshStatus();
    m_statusPause.start();
}

void PaneWidget::refreshStatus()
{
    using Status = core::PaneList::Status;
    const core::FileListModel *model = m_list.model();
    QString status;
    QString toolTip;
    switch (m_list.status()) {
    case Status::NoFolder:
        status = tr("No folder");
        break;
    case Status::Reading:
        status = tr("Reading... %n object(s)", nullptr, static_cast<int>(m_list.readProgress()));
        break;
    case Status::Ready: {
        if (model->selection().items > 0) {
            status = SelectionTexts::status(model->selection(), model->rowCount());
            toolTip = SelectionTexts::toolTip(model->selection());
            break;
        }
        if (m_list.showsResults()) {
            status = searchStatus();
            break;
        }
        if (!m_list.searchText().isEmpty() || m_list.columnFilters().any()) {
            const QLocale locale;
            //: The pane status line while the name filter narrows the folder. %1: rows shown, %2: all of them.
            status = tr("Showing %1 of %2")
                         .arg(locale.toString(model->rowCount()),
                              locale.toString(model->rowCount() + model->filteredOutCount()));
            break;
        }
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
    if (!m_viewerStatus.isEmpty())
        status = toolTip = m_viewerStatus;
    m_status->setText(status);
    m_status->setToolTip(toolTip);
}

void PaneWidget::refreshList()
{
    refreshStatus();
    if (m_copyNameBox && QDir::cleanPath(m_list.folderPath()) != QFileInfo(m_copyNameBox->source()).absolutePath())
        closeCopyName(); // another folder is shown: the question was about the old one
    if (m_list.status() == core::PaneList::Status::Unavailable) {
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
    } else if (const QString nothing = nothingFoundText(); !nothing.isEmpty()) {
        m_listMessage->setText(nothing);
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

// The middle button on a folder, and in the tree Ctrl+click too, open it in a new tab
// (Shift+middle, Ctrl+Shift+click: in front); the press is used here and its release and double-click do not reach the view,
// so a middle double-click opens one new tab, not two.
//
// Programmable mouse buttons set to "double-click" send two left clicks with SendInput at
// once: both presses get the same time stamp, and Qt makes a double-click only when the time
// between the presses is more than 0 ms (task 013-fix-1). Such a second press on the same
// viewport, at the same place and within the double-click time, is turned into the
// double-click Qt would have sent, so the view handles it as a normal double-click (in the
// current tab).
bool PaneWidget::filterViewportPress(QWidget *viewport, QMouseEvent *event)
{
    const Qt::MouseButton button = event->button();
    if (event->type() == QEvent::MouseButtonRelease) {
        if (button != m_usedPress)
            return false;
        m_usedPress = Qt::NoButton;
        return true;
    }
    // In the list Ctrl+click selects (task 023); there only the middle button opens a tab.
    const OpenIn openIn = viewport != m_treeView->viewport() && button == Qt::LeftButton
                              ? OpenIn::CurrentTab
                              : openInFor(button, event->modifiers());
    if (button == Qt::MiddleButton || openIn != OpenIn::CurrentTab) {
        if (event->type() == QEvent::MouseButtonDblClick) {
            m_usedPress = button; // its release too
            return true;
        }
        const QPoint position = event->position().toPoint();
        bool opened = false;
        if (viewport == m_treeView->viewport()) {
            const QModelIndex index = m_treeView->indexAt(position);
            opened = index.isValid() && m_tree.openInNewTab(index, openIn == OpenIn::NewTabInFront);
        } else {
            const QAbstractItemView *view = currentView();
            const QModelIndex index = view->indexAt(position);
            if (index.isValid())
                opened = m_navigator.openItemInNewTab(index.row(), openIn == OpenIn::NewTabInFront);
        }
        // The middle button does nothing else in the list and the tree.
        if (!opened && button != Qt::MiddleButton)
            return false;
        m_usedPress = button;
        m_pressViewport.clear();
        return true;
    }
    if (event->type() != QEvent::MouseButtonPress || button != Qt::LeftButton)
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
    followSlowClick(watched, event);
    if (watched == m_address) {
        // The list under the field while typing: ↓ ↑ PgUp PgDn, Enter on a selected row, and
        // Esc (closes the list first; a second Esc leaves edit mode) go to it.
        if (event->type() == QEvent::KeyPress && m_typingList && m_typingList->isVisible()
            && m_typingList->handleKey(static_cast<QKeyEvent *>(event)))
            return true;
        if (event->type() == QEvent::FocusOut)
            closeTypingList();
    }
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
    if (event->type() == QEvent::KeyPress && watched != m_address && watched != m_searchRow->field()) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape && key->modifiers() == Qt::NoModifier
            && (watched == m_listView || watched == m_iconView)
            && m_list.searchState() == core::PaneList::SearchState::Running) {
            m_list.stop(); // Esc stops a running search, as ■ Stop does (task 035)
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            if (watched == m_listView || watched == m_iconView) {
                // A key held down goes on into folders, but starts no program.
                if ((key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::KeypadModifier)
                    && !m_navigator.openItem(m_list.model()->focusedRow()) && !key->isAutoRepeat())
                    m_opener.open(m_navigator.selectedFiles());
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

void PaneWidget::refreshTabs()
{
    QList<TabBar::Item> items;
    const int active = m_state.activeTabIndex(m_side);
    for (const core::Tab &tab : m_state.tabs(m_side)) {
        QString title = core::tabTitle(tab);
        if (title.isEmpty())
            title = tr("(no folder)");
        const bool search = items.size() == active && m_list.showsResults();
        items.append({title, core::tabDisplayPath(tab), search});
    }
    m_tabBar->setTabs(items, m_state.activeTabIndex(m_side), isActive());
}

void PaneWidget::openPath(const QString &path, OpenIn openIn)
{
    if (openIn == OpenIn::CurrentTab)
        m_navigator.openFolder(path);
    else
        m_navigator.openFolderInNewTab(path, openIn == OpenIn::NewTabInFront);
}

void PaneWidget::runTabAction(TabAction action)
{
    const int count = static_cast<int>(m_state.tabs(m_side).size());
    const int active = m_state.activeTabIndex(m_side);
    switch (action) {
    case TabAction::NewTab:
        m_state.newTab(m_side);
        break;
    case TabAction::CloseTab:
        m_state.closeTab(m_side, active);
        break;
    case TabAction::ReopenClosedTab:
        m_state.reopenClosedTab(m_side);
        break;
    case TabAction::NextTab:
        if (count > 1)
            m_state.setActiveTabIndex(m_side, (active + 1) % count);
        break;
    case TabAction::PreviousTab:
        if (count > 1)
            m_state.setActiveTabIndex(m_side, (active + count - 1) % count);
        break;
    case TabAction::GoToLastTab:
        m_state.setActiveTabIndex(m_side, count - 1);
        break;
    default: // GoToTab1 ... GoToTab8
        m_state.setActiveTabIndex(m_side, static_cast<int>(action) - static_cast<int>(TabAction::GoToTab1));
        break;
    }
}

QMenu *PaneWidget::showTabMenu(int index, const QPoint &globalPosition)
{
    m_state.setActivePane(m_side);
    const int count = static_cast<int>(m_state.tabs(m_side).size());
    if (index >= count)
        return nullptr;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const auto add = [&](const QString &text, TabAction shortcut, auto &&run) {
        QAction *action = menu->addAction(text, this, run);
        const QString keys = tabShortcutText(shortcut);
        if (!keys.isEmpty())
            action->setShortcut(QKeySequence(keys, QKeySequence::NativeText));
        action->setShortcutVisibleInContextMenu(true);
        return action;
    };
    // Only the items that can act: hidden, not greyed.
    add(tr("New tab"), TabAction::NewTab, [this, index] {
        if (index >= 0)
            m_state.setActiveTabIndex(m_side, index);
        m_state.newTab(m_side);
    });
    if (index >= 0) {
        menu->addAction(tr("Duplicate to other pane"), this,
                        [this, index] { m_state.duplicateToOtherPane(m_side, index); });
        if (count > 1) {
            menu->addSeparator();
            add(tr("Close"), TabAction::CloseTab, [this, index] { m_state.closeTab(m_side, index); });
            menu->addAction(tr("Close other tabs"), this,
                            [this, index] { m_state.closeOtherTabs(m_side, index); });
        }
    }
    if (m_state.canReopenClosedTab(m_side)) {
        menu->addSeparator();
        add(tr("Reopen closed tab"), TabAction::ReopenClosedTab,
            [this] { m_state.reopenClosedTab(m_side); });
    }
    menu->popup(globalPosition);
    return menu;
}

TabListPopup *PaneWidget::tabListPopup() const
{
    return m_tabListPopup.data();
}

void PaneWidget::showAllTabs()
{
    m_state.setActivePane(m_side);
    m_allTabsButton->setDown(false);
    if (isReplayOfClosingPress(kAllTabsPopup))
        return;
    auto *popup = new TabListPopup(std::make_unique<core::TabListModel>(m_state, m_side), this);
    m_tabListPopup = popup;
    connect(popup, &TabListPopup::closed, this, [this] { notePopupClosed(kAllTabsPopup); });
    connect(popup, &TabListPopup::activated, this, [this](int tab) {
        m_state.setActiveTabIndex(m_side, tab);
        currentView()->setFocus();
    });
    popup->popup(m_allTabsButton->mapToGlobal(
        QPoint(m_allTabsButton->width() - 1, m_allTabsButton->height())));
}

HistoryPopup *PaneWidget::historyPopup() const
{
    return m_historyPopup.data();
}

HistoryPopup *PaneWidget::typingList() const
{
    return m_typingList.data();
}

void PaneWidget::showHistory()
{
    m_state.setActivePane(m_side);
    m_historyButton->setDown(false);
    closeTypingList();
    if (isReplayOfClosingPress(kHistoryPopup))
        return;
    auto *popup = new HistoryPopup(
        std::make_unique<core::HistoryListModel>(m_history.journal().entries(), true),
        HistoryPopup::Mode::Journal, this);
    m_historyPopup = popup;
    connect(popup, &HistoryPopup::closed, this, [this] { notePopupClosed(kHistoryPopup); });
    connect(popup, &HistoryPopup::activated, this, [this](const QString &path, OpenIn openIn) {
        openHistoryPlace(path, openIn);
        if (openIn != OpenIn::NewTabBehind) { // else the list stays open and keeps the focus
            m_address->restorePath();
            currentView()->setFocus();
        }
    });
    connect(popup, &HistoryPopup::clearRequested, this, &PaneWidget::askClearHistory);
    popup->showAt(m_address->mapToGlobal(QPoint(0, m_address->height())), m_address->width());
}

void PaneWidget::openHistoryPlace(const QString &path, OpenIn openIn)
{
    m_state.setActivePane(m_side);
    if (openIn == OpenIn::CurrentTab)
        m_navigator.openRememberedFolder(path);
    else
        m_navigator.openFolderInNewTab(path, openIn == OpenIn::NewTabInFront);
}

void PaneWidget::askClearHistory()
{
    QMessageBox box(QMessageBox::Question, tr("Clear history"),
                    tr("Clear the history of visited places?"),
                    QMessageBox::Yes | QMessageBox::No, window());
    box.setDefaultButton(QMessageBox::No);
    // The buttons in the UI language (Qt's own translations are not loaded).
    box.button(QMessageBox::Yes)->setText(tr("Yes"));
    box.button(QMessageBox::No)->setText(tr("No"));
    if (box.exec() == QMessageBox::Yes)
        m_history.clearHistory();
}

void PaneWidget::updateTypingList(const QString &text)
{
    // Only while the typed text differs from the current path.
    if (text.trimmed().isEmpty() || text == m_address->path()) {
        closeTypingList();
        return;
    }
    if (m_typingList) {
        m_typingList->setTypedText(text);
        return;
    }
    auto *list = new HistoryPopup(
        std::make_unique<core::HistoryListModel>(m_history.journal().entries(), false),
        HistoryPopup::Mode::Typing, window());
    m_typingList = list;
    connect(list, &HistoryPopup::activated, this, [this](const QString &path, OpenIn openIn) {
        openHistoryPlace(path, openIn);
        if (openIn != OpenIn::NewTabBehind) {
            m_address->restorePath();
            currentView()->setFocus();
        }
    });
    list->setTypedText(text);
    list->showAt(m_address->mapToGlobal(QPoint(0, m_address->height())), m_address->width());
}

void PaneWidget::closeTypingList()
{
    if (m_typingList)
        m_typingList->close();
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
