#include "main_window.h"
#include "viewer.h"
#include "file_list_view.h"
#include "icon_list_view.h"
#include "quit_question.h"

#include <QAbstractItemView>
#include <QActionGroup>
#include <QApplication>
#include <QKeyEvent>
#include <QBoxLayout>
#include <QCloseEvent>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <QFrame>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QDir>
#include <QPushButton>
#include <QStyleHints>
#include <QToolButton>

#include <algorithm>

#include "duo/core/window_metrics.h"
#include "copy_name_box.h"
#include "file_action_texts.h"
#include "transfer_windows.h"
#include "folder_tree_view.h"
#include "menu_check_style.h"
#include "navigation_keys.h"
#include "pane_widget.h"
#include "status_message.h"
#include "transfers_panel.h"
#include "duo/core/platform/path_case.h"

namespace duo::app {

namespace {

constexpr int kHistoryOffNoticeMs = 5000;
constexpr int kDoneNoticeMs = 5000;    // what was renamed or created
constexpr int kNotDoneNoticeMs = 15000; // why something was not

} // namespace

MainWindow::MainWindow(core::WindowLayoutState &state, core::ListSettings &listSettings,
                       core::PaneList &leftList, core::PaneList &rightList,
                       core::PaneTree &leftTree, core::PaneTree &rightTree,
                       core::HistoryStore &history, core::TransferQueue &transfers,
                       core::FileActions &actions, core::FileClipboard &clipboard,
                       core::FileOpener &opener, core::FileDrag &drag, QWidget *parent)
    : QMainWindow(parent)
    , m_state(state)
    , m_listSettings(listSettings)
    , m_leftList(leftList)
    , m_rightList(rightList)
    , m_leftTree(leftTree)
    , m_rightTree(rightTree)
    , m_history(history)
    , m_transfers(transfers)
    , m_actions(actions)
    , m_clipboard(clipboard)
    , m_opener(opener)
    , m_drag(drag)
{
    setWindowTitle(tr("DUO"));
    connect(&m_clipboard, &core::FileClipboard::pasted, this, &MainWindow::showPasteResult);

    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(createTopBar());
    layout->addWidget(createActionBar());
    layout->addWidget(createPanes(), 1);
    // The transfers list: flat, in the window, above the status bar; never modal.
    m_transfersPanel = new TransfersPanel(m_transfers, m_state, central);
    m_transfersPanel->hide();
    layout->addWidget(m_transfersPanel);
    // Not a QStatusBar: its margins would move the columns from those of the panel.
    m_message = new StatusMessage(m_transfers, m_actions.history(), central);
    layout->addWidget(m_message);
    setCentralWidget(central);

    setMinimumSize(core::minimumWindowSize());
    resize(core::defaultWindowSize());

    connect(&m_state, &core::WindowLayoutState::changed, this, &MainWindow::refresh);
    connect(&m_transfers, &core::TransferQueue::changed, this, &MainWindow::onTransfersChanged);
    connect(&m_transfers, &core::TransferQueue::taskFinished, this,
            &MainWindow::onTransferFinished);
    connect(m_transfersPanel, &TransfersPanel::stateChanged, this,
            [this] {
        m_message->setPanel({m_transfersPanel->toggleShown(), m_transfersPanel->isOpen(),
                             m_transfersPanel->hasQuestion(), m_transfersPanel->tasks()});
    });
    connect(m_message, &StatusMessage::resultShown, m_transfersPanel, &TransfersPanel::setResultShown);
    connect(m_message, &StatusMessage::panelToggled, m_transfersPanel, &TransfersPanel::toggle);
    connect(m_message, &StatusMessage::detailsWanted, m_transfersPanel, &TransfersPanel::openDetails);
    connect(m_message, &StatusMessage::noticeDetailsWanted, this, [this] {
        if (!m_notOpenedDetails) {
            QList<ReasonsWindow::Group> groups;
            for (const FileActionTexts::NotOpenedGroup &group : FileActionTexts::notOpenedGroups(m_notOpened))
                groups << ReasonsWindow::Group{group.reason, group.paths, group.count};
            m_notOpenedDetails = new ReasonsWindow(m_state, FileActionTexts::notOpened(m_notOpened), groups, this);
        }
        m_notOpenedDetails->present();
    });
    connect(m_message, &StatusMessage::stepWanted, this,
            [this](bool redo) { runHistoryAction(redo ? HistoryAction::Redo : HistoryAction::Undo); });
    connect(&m_actions.history(), &core::ActionHistory::changed, this, &MainWindow::syncMainMenu);
    syncMainMenu();
    const auto showFolder = [this](const QString &folder) { pane(m_state.activePane())->openFolder(folder); };
    connect(m_transfersPanel, &TransfersPanel::showFolder, this, showFolder);
    connect(m_message, &StatusMessage::showFolder, this, showFolder);
    connect(&m_opener, &core::FileOpener::finished, this, &MainWindow::onOpenFinished);
    refresh();
    // The keys work at once when DUO starts.
    pane(m_state.activePane())->currentView()->setFocus();
    QCoreApplication::instance()->installEventFilter(this);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::KeyPress || !watched->isWidgetType())
        return QMainWindow::eventFilter(watched, event);
    const auto *widget = static_cast<QWidget *>(watched);
    if (widget->window() != this || QApplication::activePopupWidget()
        || QApplication::activeModalWidget())
        return QMainWindow::eventFilter(watched, event);
    const auto *key = static_cast<QKeyEvent *>(event);
    const auto command = searchActionFor(*key);
    if (command == SearchAction::ToggleViewer) {
        if (!key->isAutoRepeat())
            m_viewButton->click();
        return true;
    }
    if (m_state.viewer() && key->modifiers() == Qt::NoModifier) {
        const bool tab = key->key() == Qt::Key_Tab && !m_state.onePane();
        if (tab || key->key() == Qt::Key_Escape) {
            if (tab)
                m_state.setActivePane(m_state.activePane() == core::PaneSide::Left
                                          ? core::PaneSide::Right : core::PaneSide::Left);
            else
                m_state.setViewer(false);
            pane(m_state.activePane())->currentView()->setFocus();
            return true;
        }
    }
    // An open rename ends first: the command finds the new name.
    if (const auto transfer = transferActionFor(*key)) {
        finishRename();
        runTransfer(*transfer);
        return true;
    }
    if (const auto file = fileActionFor(*key)) {
        // Delete and F2 belong to the list that has the keyboard, not to a text field or a tree.
        const bool inList = widget == m_left->currentView() || widget == m_right->currentView();
        if (inList || createsItem(*file)) {
            if (!key->isAutoRepeat()) { // a key held down deletes once, makes one folder or file
                finishRename();
                runFileAction(*file);
            }
            return true;
        }
    }
    if (const auto history = historyActionFor(*key)) {
        // In a text field it is the field's own. Done here, because in another layout the field
        // does not know the key and would let it through.
        auto *edit = qobject_cast<QLineEdit *>(watched);
        if (!edit)
            edit = qobject_cast<QLineEdit *>(QApplication::focusWidget());
        if (edit) {
            if (*history == HistoryAction::Undo)
                edit->undo();
            else
                edit->redo();
        } else if (!key->isAutoRepeat()) { // one press, one step
            runHistoryAction(*history);
        }
        return true;
    }
    if (const auto clipboard = clipboardActionFor(*key);
        clipboard && handleClipboardKey(*clipboard, static_cast<QWidget *>(watched), key->isAutoRepeat()))
        return true;
    if (key->key() == Qt::Key_Escape && key->modifiers() == Qt::NoModifier) {
        // The list then does its own with Esc.
        for (const PaneWidget *shown : {m_left, m_right}) {
            if (widget == shown->currentView())
                m_clipboard.cancelCut(shown->shownFolder());
        }
    }
    if (command == SearchAction::ShowSearch) {
        finishRename();
        pane(m_state.activePane())->showSearch();
        return true;
    }
    const auto action = tabActionFor(*key);
    if (!action)
        return QMainWindow::eventFilter(watched, event);
    finishRename();
    pane(m_state.activePane())->runTabAction(*action);
    return true;
}

void MainWindow::finishRename()
{
    m_left->finishRename();
    m_right->finishRename();
}

bool MainWindow::handleClipboardKey(ClipboardAction action, QWidget *watched, bool autoRepeat)
{
    // A key the focused widget does not want comes again for its parents.
    QWidget *focus = QApplication::focusWidget();
    auto *edit = qobject_cast<QLineEdit *>(watched);
    if (!edit)
        edit = qobject_cast<QLineEdit *>(focus);
    if (edit) {
        // Done here, because in another layout the field does not know the key.
        switch (action) {
        case ClipboardAction::Copy:
            edit->copy();
            return true;
        case ClipboardAction::Cut:
            if (edit->isReadOnly())
                edit->copy();
            else
                edit->cut();
            return true;
        case ClipboardAction::Paste:
            if (!edit->isReadOnly())
                edit->paste();
            return true;
        case ClipboardAction::CopyPath:
            return false;
        }
    }
    // The tree shows another folder as the current one: the files of the list are not meant.
    const auto isTree = [this](const QWidget *widget) {
        return widget && (widget == m_left->treeView() || widget == m_right->treeView());
    };
    if (action != ClipboardAction::Paste && (isTree(watched) || isTree(focus)))
        return false;
    if (!autoRepeat)
        runClipboardAction(action);
    return true;
}

QWidget *MainWindow::createTopBar()
{
    auto *bar = new QWidget(this);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);

    auto *menu = new QPushButton(tr("Menu"), bar);
    menu->setMenu(createMainMenu(menu));
    layout->addWidget(menu);
    // The command search has no content yet (a later task).
    layout->addWidget(new QPushButton(tr("Search commands"), bar));

    m_workspaceButton = new QPushButton(bar);
    layout->addWidget(m_workspaceButton);

    m_layoutButton = new QPushButton(bar);
    m_layoutButton->setToolTip(tr("Switch between side by side and one above the other"));
    connect(m_layoutButton, &QPushButton::clicked, &m_state,
            &core::WindowLayoutState::pressLayoutButton);
    layout->addWidget(m_layoutButton);

    // Checkable: looks pressed while on. The checked state is set from Core in refresh().
    // `toggled`, not `clicked`: accessibility Toggle changes the check without a click.
    // When refresh() sets the check from Core, setOnePane() gets the same value: a no-op.
    m_onePaneButton = new QPushButton(tr("One pane"), bar);
    m_onePaneButton->setCheckable(true);
    m_onePaneButton->setToolTip(tr("Show only the active pane"));
    connect(m_onePaneButton, &QPushButton::toggled, &m_state,
            &core::WindowLayoutState::setOnePane);
    layout->addWidget(m_onePaneButton);

    auto *swap = new QPushButton(tr("Swap"), bar);
    swap->setToolTip(tr("Exchange the content of the two panes"));
    connect(swap, &QPushButton::clicked, &m_state, &core::WindowLayoutState::swapPanes);
    layout->addWidget(swap);

    layout->addStretch(1);

    auto *settings = new QToolButton(bar);
    settings->setText(tr("Settings"));
    settings->setPopupMode(QToolButton::InstantPopup);
    settings->setMenu(createSettingsMenu(settings));
    layout->addWidget(settings);
    return bar;
}

QMenu *MainWindow::createMainMenu(QWidget *parent)
{
    m_mainMenu = new QMenu(parent);
    useOwnMenuMarks(m_mainMenu); // the arrows of the submenus (task 030)
    m_mainMenu->setToolTipsVisible(true);
    m_undo = m_mainMenu->addAction(QString(), this, [this] { runHistoryAction(HistoryAction::Undo); });
    m_redo = m_mainMenu->addAction(QString(), this, [this] { runHistoryAction(HistoryAction::Redo); });
    m_mainMenu->addSeparator();
    const auto addNew = [this](QMenu *menu, const QString &text, FileAction action) {
        const QString key = fileShortcutText(action);
        menu->addAction(key.isEmpty() ? text : text + QLatin1Char('\t') + key, this, [this, action] {
            finishRename();
            runFileAction(action);
        });
    };
    addNew(m_mainMenu, tr("New folder"), FileAction::NewFolder);
    addNew(m_mainMenu, tr("New file"), FileAction::NewFile); // the name typed in the pane decides the type
    m_mainMenu->addSeparator();
    addNew(m_mainMenu, tr("Rename"), FileAction::Rename);
    addNew(m_mainMenu, tr("Change extension"), FileAction::ChangeExtension);
    m_mainMenu->addSeparator();
    //: Menu: shows the search row of the active pane.
    m_mainMenu->addAction(tr("Search", "menu") + QLatin1Char('\t') + searchShortcutText(SearchAction::ShowSearch), this,
                          [this] {
                              finishRename();
                              pane(m_state.activePane())->showSearch();
                          });
    m_mainMenu->addSeparator();
    const auto add = [this](QMenu *menu, const QString &text, ClipboardAction action) {
        return menu->addAction(text + QLatin1Char('\t') + clipboardShortcutText(action), this,
                               [this, action] { runClipboardAction(action); });
    };
    m_copy = add(m_mainMenu, tr("Copy"), ClipboardAction::Copy);
    m_cut = add(m_mainMenu, tr("Cut"), ClipboardAction::Cut);
    m_paste = add(m_mainMenu, tr("Paste"), ClipboardAction::Paste);
    m_copyAs = m_mainMenu->addMenu(tr("Copy as…"));
    m_copyAs->addAction(tr("Name", "copy as"), this, [this] { copyAs(core::CopyAs::Name); });
    add(m_copyAs, tr("Full path"), ClipboardAction::CopyPath);
    m_copyAs->addAction(tr("Path in quotes"), this, [this] { copyAs(core::CopyAs::QuotedPath); });
    connect(m_mainMenu, &QMenu::aboutToShow, this, &MainWindow::syncClipboardMenu);
    return m_mainMenu;
}

void MainWindow::syncClipboardMenu()
{
    const PaneWidget *from = pane(m_state.activePane());
    const bool any = !from->selectedNames().isEmpty();
    m_copy->setEnabled(any);
    m_cut->setEnabled(any);
    m_copyAs->menuAction()->setEnabled(any);
    const bool files = m_clipboard.hasFiles();
    m_paste->setEnabled(files && !from->shownFolder().isEmpty());
    m_paste->setToolTip(files ? tr("Paste") : FileActionTexts::noFilesToPaste());
}

void MainWindow::syncMainMenu()
{
    const auto sync = [this](QAction *action, bool redo) {
        const core::ActionStep *step = m_actions.history().next(redo);
        const QString text = TransferTexts::stepCommand(step, redo);
        QString label = text;
        label.replace(QLatin1Char('&'), QLatin1String("&&")); // a name is no shortcut
        action->setText(label + QLatin1Char('\t')
                        + historyShortcutText(redo ? HistoryAction::Redo : HistoryAction::Undo));
        action->setToolTip(step ? text : TransferTexts::nothingToDo(redo));
        action->setEnabled(step != nullptr);
    };
    sync(m_undo, false);
    sync(m_redo, true);
}

QMenu *MainWindow::createSettingsMenu(QWidget *parent)
{
    // A small flat popup, not a dialog. The check marks are read from Core when it opens.
    auto *menu = new QMenu(parent);
    useOwnMenuMarks(menu); // the windows11 tick is a font glyph DUO hides (task 019)
    auto *group = new QActionGroup(menu);
    group->setExclusive(true);

    const auto addTheme = [&](const QString &text, core::ThemeChoice theme) {
        QAction *action = menu->addAction(text);
        action->setCheckable(true);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, theme] { m_state.setTheme(theme); });
        return action;
    };
    m_themeSystem = addTheme(tr("As in the system"), core::ThemeChoice::System);
    m_themeLight = addTheme(tr("Light"), core::ThemeChoice::Light);
    m_themeDark = addTheme(tr("Dark"), core::ThemeChoice::Dark);

    menu->addSeparator();
    m_showHidden = menu->addAction(tr("Show hidden"));
    m_showHidden->setCheckable(true);
    m_showHidden->setToolTip(tr("Show hidden and system objects in both panes"));
    connect(m_showHidden, &QAction::triggered, &m_listSettings,
            &core::ListSettings::setShowHidden);

    // One switch for both histories: the visited places and the closed tabs (inventory 12).
    m_saveHistory = menu->addAction(tr("Save history"));
    m_saveHistory->setCheckable(true);
    m_saveHistory->setToolTip(tr("Keep the visited places and the closed tabs between runs"));
    connect(m_saveHistory, &QAction::triggered, this, [this](bool save) {
        m_history.setSavingEnabled(save);
        if (!save)
            showNotice(tr("History cleared and no longer saved"), kHistoryOffNoticeMs);
    });

    // Brings back the questions turned off with "Do not ask again" (task 022).
    m_askBeforeDelete = menu->addAction(tr("Ask before deleting for good"));
    m_askBeforeDelete->setCheckable(true);
    connect(m_askBeforeDelete, &QAction::triggered, this,
            [this](bool ask) { m_actions.setAsks(ask, ask); });

    connect(menu, &QMenu::aboutToShow, this, &MainWindow::syncSettingsMenu);
    return menu;
}

QWidget *MainWindow::createActionBar()
{
    auto *bar = new QFrame(this);
    bar->setFrameShape(QFrame::StyledPanel);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(8, 4, 8, 4);
    m_viewButton = new QPushButton(tr("View"), bar);
    m_viewButton->setCheckable(true);
    m_viewButton->setFocusPolicy(Qt::NoFocus);
    m_viewButton->setToolTip(tr("View (%1)").arg(searchShortcutText(SearchAction::ToggleViewer)));
    connect(m_viewButton, &QPushButton::clicked, this, [this](bool on) {
        finishRename();
        m_state.setViewer(on);
        if (!on || !m_state.onePane())
            pane(m_state.activePane())->currentView()->setFocus();
    });
    layout->addWidget(m_viewButton);
    layout->addStretch(1);
    return bar;
}

QWidget *MainWindow::createPanes()
{
    auto *panes = new QWidget(this);
    m_panesLayout = new QBoxLayout(QBoxLayout::LeftToRight, panes);
    m_panesLayout->setContentsMargins(4, 4, 4, 4);
    m_panesLayout->setSpacing(4);
    m_left = new PaneWidget(m_state, m_leftList, m_leftTree, m_history, m_actions, m_opener, m_drag, panes);
    m_right = new PaneWidget(m_state, m_rightList, m_rightTree, m_history, m_actions, m_opener, m_drag, panes);
    m_viewer = new Viewer(panes);
    connect(m_viewer, &Viewer::dismissed, m_viewButton, &QPushButton::click);
    connect(m_viewer, &Viewer::neighbourActivated, this, [this] {
        if (!m_state.onePane() && m_state.viewer()) {
            m_state.setActivePane(m_state.activePane() == core::PaneSide::Left
                                      ? core::PaneSide::Right : core::PaneSide::Left);
            pane(m_state.activePane())->currentView()->setFocus();
        }
    });
    connect(m_viewer, &Viewer::openRequested, this, [this] {
        core::ItemsToOpen items;
        items.files << m_viewer->path();
        m_opener.open(items);
    });
    connect(m_viewer, &Viewer::folderStatus, this, [this](const QString &status) {
        pane(m_state.activePane())->setViewerStatus(status);
    });
    for (auto *list : {&m_leftList, &m_rightList}) {
        const auto follow = [this] {
            if (m_state.viewer())
                syncViewer();
        };
        auto *model = list->model();
        connect(model, &core::FileListModel::focusMoved, this, follow, Qt::QueuedConnection);
        connect(model, &core::FileListModel::selectionChanged, this, follow, Qt::QueuedConnection);
        connect(model, &core::FileListModel::refreshed, this, follow, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::modelReset, this, follow, Qt::QueuedConnection);
        connect(list, &core::PaneList::statusChanged, this, follow, Qt::QueuedConnection);
    }
    for (PaneWidget *shown : {m_left, m_right}) {
        for (auto *view : QList<QAbstractItemView *>{shown->listView(), shown->iconView()}) {
            connect(view->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] {
                if (m_state.viewer())
                    syncViewer();
            }, Qt::QueuedConnection);
        }
        connect(shown, &PaneWidget::notice, this, [this](const QString &text, bool bad) {
            // What a pane tells of is a rename, a new folder or a new file it has just done: the last step.
            const core::ActionStep *step = bad ? nullptr : m_actions.history().next(false);
            showNotice(text, bad ? kNotDoneNoticeMs : kDoneNoticeMs,
                       bad ? TransferTexts::State::Failed : TransferTexts::State::Done, step ? step->id : 0);
        });
        connect(shown, &PaneWidget::dropped, this, [this](const core::PasteResult &result) {
            if (result.state == core::PasteResult::State::AlreadyQueued)
                showAlreadyQueued(result.cut);
        });
        connect(shown, &PaneWidget::copyNamed, this, [this](const QString &source, const QString &name) {
            if (m_transfers.addCopyBeside({source}, name) == 0)
                showNotice(tr("This copy is already in the queue"), kDoneNoticeMs);
        });
    }
    m_panesLayout->addWidget(m_left, 1);
    m_panesLayout->addWidget(m_viewer, 1);
    m_panesLayout->addWidget(m_right, 1);
    return panes;
}

void MainWindow::runTransfer(TransferAction action)
{
    constexpr int kShortNoticeMs = 3000;
    const core::PaneSide activeSide = m_state.activePane();
    const core::PaneSide otherSide =
        activeSide == core::PaneSide::Left ? core::PaneSide::Right : core::PaneSide::Left;
    PaneWidget *from = pane(activeSide);
    if (action == TransferAction::CopyToOtherPane && from->copyNameBox()) {
        from->copyNameBox()->edit()->setFocus(); // F5 again: the name is already asked for
        return;
    }
    const QString fromFolder = from->shownFolder();
    const QString toFolder =
        m_state.shownMode() == core::PaneLayoutMode::One ? QString() : pane(otherSide)->shownFolder();
    const QStringList names = from->selectedNames();
    const bool copy = action == TransferAction::CopyToOtherPane;
    const core::TransferKind kind = copy ? core::TransferKind::Copy : core::TransferKind::Move;
    core::PaneTransfer transfer = core::paneTransfer(kind, fromFolder, toFolder, names.size());
    // Search results come from many folders (task 035): each goes straight into the target by
    // its name; one that is there already is the queue's to tell.
    if (from->showsResults() && transfer != core::PaneTransfer::NoTarget)
        transfer = core::PaneTransfer::ToFolder;
    if (transfer == core::PaneTransfer::NoTarget) {
        showNotice(tr("Open another folder in the other pane"), kShortNoticeMs);
        return;
    }
    if (names.isEmpty() || fromFolder.isEmpty())
        return;
    const std::optional<qint64> folders = from->selectedFolders();
    const QString folder = QDir(fromFolder).filePath(QStringLiteral("x")).chopped(1); // ends with a slash
    QStringList sources;
    sources.reserve(names.size());
    for (const QString &name : names)
        sources << folder + name;
    quint64 task = 0;
    switch (transfer) {
    case core::PaneTransfer::NoTarget:
        return;
    case core::PaneTransfer::SameFolder:
        showNotice(TransferTexts::nothingMoved(TransferTexts::sameFolder()), kNotDoneNoticeMs,
                   TransferTexts::State::Failed);
        return;
    case core::PaneTransfer::AskName:
        from->askCopyName(sources.first());
        return;
    case core::PaneTransfer::CopyBeside:
        task = m_transfers.addCopyBeside(sources, {}, folders);
        break;
    case core::PaneTransfer::ToFolder:
        task = m_transfers.add(kind, sources, toFolder, folders);
        break;
    }
    // The same task again (F5 pressed many times) is not added: the queue says so with 0.
    if (task == 0)
        showNotice(copy ? tr("This copy is already in the queue") : tr("This move is already in the queue"),
                   kShortNoticeMs);
}

void MainWindow::runFileAction(FileAction action)
{
    switch (action) {
    case FileAction::Delete:
    case FileAction::DeleteForGood:
        deleteSelected(action == FileAction::DeleteForGood);
        break;
    case FileAction::Rename:
        pane(m_state.activePane())->startRename();
        break;
    case FileAction::ChangeExtension:
        pane(m_state.activePane())->startRename(RenameEditor::Select::Extension);
        break;
    case FileAction::NewFolder:
        pane(m_state.activePane())->createItem(action);
        break;
    case FileAction::NewFile:
        pane(m_state.activePane())->startNewFile();
        break;
    }
}

void MainWindow::runClipboardAction(ClipboardAction action)
{
    switch (action) {
    case ClipboardAction::Copy:
    case ClipboardAction::Cut:
        putFiles(action == ClipboardAction::Cut);
        break;
    case ClipboardAction::Paste:
        paste();
        break;
    case ClipboardAction::CopyPath:
        copyAs(core::CopyAs::FullPath);
        break;
    }
}

void MainWindow::putFiles(bool cut)
{
    finishRename();
    const PaneWidget *from = pane(m_state.activePane());
    const QStringList names = from->selectedNames();
    if (!names.isEmpty() && !m_clipboard.putFiles(from->shownFolder(), names, cut, from->selectedFolders()))
        showNotice(FileActionTexts::clipboardRefused(), kNotDoneNoticeMs,
                   TransferTexts::State::Failed);
}

void MainWindow::copyAs(core::CopyAs as)
{
    finishRename();
    const PaneWidget *from = pane(m_state.activePane());
    QStringList paths;
    for (const QString &name : from->selectedNames())
        paths << QDir(from->shownFolder()).filePath(name);
    if (paths.isEmpty())
        return;
    const QString text = core::copyAsText(as, paths);
    if (m_clipboard.putText(text))
        showNotice(FileActionTexts::copiedAs(as, paths.size(), text), kDoneNoticeMs);
    else
        showNotice(FileActionTexts::clipboardRefused(), kNotDoneNoticeMs,
                   TransferTexts::State::Failed);
}

void MainWindow::paste()
{
    finishRename();
    showPasteResult(m_clipboard.paste(pane(m_state.activePane())->shownFolder()));
}

void MainWindow::showPasteResult(const core::PasteResult &result)
{
    using State = core::PasteResult::State;
    PaneWidget *into = pane(m_state.activePane());
    switch (result.state) {
    case State::NoFolder:
    case State::Started:
    case State::Reading: // pasted() follows
        break;
    case State::NoFiles:
        showNotice(FileActionTexts::noFilesToPaste(), kDoneNoticeMs);
        break;
    case State::SameFolder:
        showNotice(TransferTexts::nothingMoved(FileActionTexts::alreadyInFolder()), kNotDoneNoticeMs,
                   TransferTexts::State::Failed);
        break;
    case State::AskName:
        into->askCopyName(result.source);
        break;
    case State::AlreadyQueued:
        showAlreadyQueued(result.cut);
        break;
    }
}

void MainWindow::showAlreadyQueued(bool move)
{
    showNotice(move ? tr("This move is already in the queue") : tr("This copy is already in the queue"),
               kDoneNoticeMs);
}

void MainWindow::runHistoryAction(HistoryAction action)
{
    const bool redo = action == HistoryAction::Redo;
    core::ActionHistory &history = m_actions.history();
    const core::StepRequest request = history.prepare(redo);
    switch (request.state) {
    case core::StepRequest::State::Nothing:
        showNotice(TransferTexts::nothingToDo(redo), kDoneNoticeMs);
        return;
    case core::StepRequest::State::Busy:
        showNotice(TransferTexts::stepBusy(redo), kDoneNoticeMs);
        return;
    case core::StepRequest::State::Ready:
        break;
    }
    if (!request.asks()) {
        history.start(request);
        return;
    }
    askBeforeDelete(core::FileActions::questionFor(request),
                    [this, request](bool) { m_actions.history().start(request); });
}

void MainWindow::deleteSelected(bool forGood)
{
    const PaneWidget *from = pane(m_state.activePane());
    const core::DeleteRequest request =
        m_actions.prepareDelete(from->shownFolder(), from->selectedNames(), forGood, from->selectedFolders());
    if (request.isEmpty())
        return;
    if (!request.ask) {
        startDelete(request, false);
        return;
    }
    askBeforeDelete(request, [this, request](bool doNotAskAgain) { startDelete(request, doNotAskAgain); });
}

void MainWindow::askBeforeDelete(const core::DeleteRequest &request, const std::function<void(bool)> &agreed,
                                 const std::function<void()> &refused)
{
    auto *question = new DeleteQuestion(request, this);
    m_deleteQuestion = question;
    question->setAttribute(Qt::WA_DeleteOnClose);
    connect(question, &QDialog::finished, this, [this, question, agreed, refused](int result) {
        m_deleteQuestion.clear();
        m_trashTask = 0;
        if (result == QDialog::Accepted)
            agreed(question->doNotAskAgain());
        else if (refused)
            refused();
        syncTrashQuestion(); // another one may have waited for this one to close
    });
    question->open();
}

void MainWindow::startDelete(const core::DeleteRequest &request, bool doNotAskAgain)
{
    if (m_actions.startDelete(request, doNotAskAgain) == 0)
        showNotice(tr("This is already being deleted"), kDoneNoticeMs);
}

void MainWindow::onTransfersChanged()
{
    m_message->refreshFromQueue();
    m_transfersPanel->refreshFromQueue();
    syncTrashQuestion();
}

void MainWindow::syncTrashQuestion()
{
    if (m_deleteQuestion) {
        // Answered another way: the task was cancelled in the status bar.
        const auto task = m_trashTask != 0 ? m_transfers.task(m_trashTask) : std::nullopt;
        if (m_trashTask != 0 && (!task || !task->trashQuestion))
            m_deleteQuestion->close();
        return;
    }
    const QList<core::TransferTaskInfo> tasks = m_transfers.tasks();
    const auto waiting = std::find_if(tasks.begin(), tasks.end(),
                                      [](const core::TransferTaskInfo &task) { return task.trashQuestion.has_value(); });
    if (waiting == tasks.end())
        return;
    const quint64 id = waiting->id;
    askBeforeDelete(core::FileActions::questionFor(*waiting), [this, id](bool) { m_transfers.agreeToDelete(id); },
                    [this, id] { m_transfers.cancel(id); });
    m_trashTask = id;
}

void MainWindow::onTransferFinished(quint64 id)
{
    const std::optional<core::TransferTaskInfo> task = m_transfers.task(id);
    if (!task)
        return;
    // The status bar says what was done, or why not; the panel does not open for it.
    if (!m_transfers.hasActiveTasks())
        m_message->showResult(id);
    if (task->publishedNames.isEmpty())
        return;
    // The pane that shows the target folder selects what arrived.
    for (const core::PaneSide side : {core::PaneSide::Left, core::PaneSide::Right}) {
        const QString shown = pane(side)->shownFolder();
        if (!shown.isEmpty()
            && QString::compare(QDir::cleanPath(shown), QDir::cleanPath(task->targetFolder),
                                core::platform::defaultPathCaseSensitivity(shown))
                   == 0)
            pane(side)->selectNamesWhenShown(task->publishedNames);
    }
}

void MainWindow::onOpenFinished(const core::OpenReport &report)
{
    const QString text = FileActionTexts::notOpened(report);
    if (text.isEmpty())
        return;
    m_notOpened = report;
    if (m_notOpenedDetails)
        m_notOpenedDetails->close(); // it told of the files before
    // The limit, the folders and the user's own "no" are no failures: not red.
    const bool failed = std::any_of(report.failures.begin(), report.failures.end(), [](const auto &failure) {
        return failure.result.status != core::platform::OpenStatus::Cancelled;
    });
    // Several reasons are only counted in the line: "Подробиці" lists them (task 035).
    m_message->showNotice(text, kNotDoneNoticeMs, failed ? TransferTexts::State::Failed : TransferTexts::State::Idle,
                          0, FileActionTexts::notOpenedGroups(report).size() > 1);
}

bool MainWindow::confirmCloseWithTransfers()
{
    if (!m_transfers.hasActiveTasks())
        return true; // nothing runs: DUO closes at once
    // The only question DUO asks about transfers (inventory section 12; the look and texts: task 034).
    QuitQuestion question(TransferTexts::stillRunning(m_transfers.tasks()), this);
    m_quitQuestion = &question;
    const bool stop = question.exec() == QDialog::Accepted;
    m_quitQuestion = nullptr;
    if (!stop)
        return false;
    // As Cancel: each task stops and removes its unfinished file, then DUO closes.
    m_transfers.cancelAllAndWait();
    return true;
}

void MainWindow::showNotice(const QString &text, int ms, TransferTexts::State state, quint64 step)
{
    m_message->showNotice(text, ms, state, step);
}

core::WindowGeometry MainWindow::currentGeometry() const
{
    core::WindowGeometry geometry;
    const Qt::WindowStates states = windowState();
    geometry.maximized = states.testFlag(Qt::WindowMaximized);
    const bool normal = !(states & (Qt::WindowMaximized | Qt::WindowMinimized
                                    | Qt::WindowFullScreen));
    geometry.normal = normal ? this->geometry() : normalGeometry();
    if (const QScreen *shown = screen())
        geometry.screen = shown->name();
    return geometry;
}

void MainWindow::applyGeometry(const std::optional<core::WindowGeometry> &saved)
{
    if (!saved)
        return;
    QList<core::ScreenArea> screens;
    int primary = 0;
    const QList<QScreen *> all = QGuiApplication::screens();
    for (QScreen *screen : all) {
        if (screen == QGuiApplication::primaryScreen())
            primary = static_cast<int>(screens.size());
        screens.append({screen->name(), screen->availableGeometry()});
    }
    const core::WindowGeometry fitted = core::fitWindowGeometry(saved, screens, primary);
    setGeometry(fitted.normal);
    if (fitted.maximized)
        setWindowState(windowState() | Qt::WindowMaximized);
}

void MainWindow::moveEvent(QMoveEvent *event)
{
    QMainWindow::moveEvent(event);
    emit geometryChanged();
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    emit geometryChanged();
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange)
        emit geometryChanged();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!confirmCloseWithTransfers()) {
        event->ignore();
        return;
    }
    emit closing();
    QMainWindow::closeEvent(event);
}

void MainWindow::refresh()
{
    m_workspaceButton->setText(m_state.workspace().name);

    // The button shows what pressing it gives, not the current layout.
    const bool toSideBySide = m_state.layoutButtonTarget() == core::PaneLayout::SideBySide;
    m_layoutButton->setText(toSideBySide ? tr("Side by side") : tr("One above the other"));
    m_onePaneButton->setChecked(m_state.onePane());

    const core::PaneLayoutMode mode = m_state.shownMode();
    if (mode == core::PaneLayoutMode::SideBySide)
        m_panesLayout->setDirection(QBoxLayout::LeftToRight);
    else if (mode == core::PaneLayoutMode::Stacked)
        m_panesLayout->setDirection(QBoxLayout::TopToBottom);
    syncViewer();

    m_left->refresh();
    m_right->refresh();
    applyTheme();
}

void MainWindow::syncViewer()
{
    const bool one = m_state.onePane();
    const bool leftActive = m_state.activePane() == core::PaneSide::Left;
    const bool on = m_state.viewer();
    m_viewButton->setChecked(on);
    auto *source = leftActive ? m_left : m_right;
    auto *other = leftActive ? m_right : m_left;
    auto *model = (leftActive ? m_leftList : m_rightList).model();
    const int row = model->focusedRow();
    QString path;
    bool folder = false;
    if (on && row >= 0 && row < model->rowCount()) {
        auto &nav = source->navigator();
        path = nav.folderPathOfRow(row);
        folder = !path.isEmpty();
        if (!folder)
            path = nav.fileOfRow(row).files.value(0);
    }
    const bool show = !folder && !path.isEmpty();
    const bool changed = path != m_viewer->path();
    if (changed) {
        source->setViewerStatus({});
        other->setViewerStatus({});
    }
    m_viewer->follow(path, folder);
    m_viewer->setVisible(show);
    if (show && one)
        m_viewer->setFocus();
    source->setVisible(!one || !show);
    other->setVisible(!one && !show);
    if (folder && changed && !one)
        other->openFolder(path);
}

void MainWindow::applyTheme()
{
    const core::ThemeChoice theme = m_state.theme();
    // At start with "System" Qt already follows the system: nothing to do.
    if (m_appliedTheme == theme || (!m_appliedTheme && theme == core::ThemeChoice::System)) {
        m_appliedTheme = theme;
        return;
    }
    m_appliedTheme = theme;

    Qt::ColorScheme scheme = Qt::ColorScheme::Unknown; // Unknown = follow the system
    if (theme == core::ThemeChoice::Light)
        scheme = Qt::ColorScheme::Light;
    else if (theme == core::ThemeChoice::Dark)
        scheme = Qt::ColorScheme::Dark;
    QGuiApplication::styleHints()->setColorScheme(scheme);
}

void MainWindow::syncSettingsMenu()
{
    const core::ThemeChoice theme = m_state.theme();
    m_themeSystem->setChecked(theme == core::ThemeChoice::System);
    m_themeLight->setChecked(theme == core::ThemeChoice::Light);
    m_themeDark->setChecked(theme == core::ThemeChoice::Dark);
    m_showHidden->setChecked(m_listSettings.showHidden());
    m_saveHistory->setChecked(m_history.savingEnabled());
    m_askBeforeDelete->setChecked(m_actions.asksWithoutTrash() && m_actions.asksForGood());
}

} // namespace duo::app
