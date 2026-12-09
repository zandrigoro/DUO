#include "main_window.h"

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
#include <QMenu>
#include <QMessageBox>
#include <QDir>
#include <QPushButton>
#include <QStatusBar>
#include <QStyleHints>
#include <QToolButton>

#include <algorithm>

#include "duo/core/window_metrics.h"
#include "menu_check_style.h"
#include "navigation_keys.h"
#include "pane_widget.h"
#include "status_message.h"
#include "transfer_attention.h"
#include "transfer_texts.h"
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
                       core::FileActions &actions, QWidget *parent)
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
{
    setWindowTitle(tr("DUO"));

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
    setCentralWidget(central);

    createStatusBar();

    setMinimumSize(core::minimumWindowSize());
    resize(core::defaultWindowSize());

    connect(&m_state, &core::WindowLayoutState::changed, this, &MainWindow::refresh);
    connect(&m_transfers, &core::TransferQueue::changed, this, &MainWindow::onTransfersChanged);
    connect(&m_transfers, &core::TransferQueue::taskFinished, this,
            &MainWindow::onTransferFinished);
    connect(m_transfersPanel, &TransfersPanel::hiddenByUser, this,
            &MainWindow::transfersPanelHiddenByUser);
    connect(m_transfersPanel, &TransfersPanel::hiddenAsEmpty, this,
            [this] { m_panelOpenedByProgram = false; });
    connect(m_transfersPanel, &TransfersPanel::showFolder, this,
            [this](const QString &folder) { pane(m_state.activePane())->openFolder(folder); });
    refresh();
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
    // An open rename ends first, as with a click elsewhere: the command finds the new name.
    const auto finishRename = [this] {
        m_left->finishRename();
        m_right->finishRename();
    };
    if (const auto transfer = transferActionFor(*key)) {
        finishRename();
        runTransfer(*transfer);
        return true;
    }
    if (const auto file = fileActionFor(*key)) {
        // Delete and F2 belong to the list that has the keyboard, not to a text field or a tree.
        const bool inList = widget == m_left->currentView() || widget == m_right->currentView();
        if (inList || *file == FileAction::NewFolder) {
            if (!key->isAutoRepeat()) { // a key held down deletes once, makes one folder
                finishRename();
                runFileAction(*file);
            }
            return true;
        }
    }
    const auto action = tabActionFor(*key);
    if (!action)
        return QMainWindow::eventFilter(watched, event);
    finishRename();
    pane(m_state.activePane())->runTabAction(*action);
    return true;
}

QWidget *MainWindow::createTopBar()
{
    auto *bar = new QWidget(this);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);

    // Menu and command search have no content yet (later tasks).
    layout->addWidget(new QPushButton(tr("Menu"), bar));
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

QMenu *MainWindow::createSettingsMenu(QWidget *parent)
{
    // A small flat popup, not a dialog. The check marks are read from Core when it opens.
    auto *menu = new QMenu(parent);
    useOwnCheckMarks(menu); // the windows11 tick is a font glyph DUO hides (task 019)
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
    layout->addWidget(new QLabel(tr("Action bar (acts on the active pane)"), bar));
    layout->addStretch(1);
    return bar;
}

QWidget *MainWindow::createPanes()
{
    auto *panes = new QWidget(this);
    m_panesLayout = new QBoxLayout(QBoxLayout::LeftToRight, panes);
    m_panesLayout->setContentsMargins(4, 4, 4, 4);
    m_panesLayout->setSpacing(4);
    m_left = new PaneWidget(m_state, m_leftList, m_leftTree, m_history, m_actions, panes);
    m_right = new PaneWidget(m_state, m_rightList, m_rightTree, m_history, m_actions, panes);
    for (PaneWidget *shown : {m_left, m_right}) {
        connect(shown, &PaneWidget::notice, this, [this](const QString &text, bool bad) {
            showNotice(text, bad ? kNotDoneNoticeMs : kDoneNoticeMs, bad);
        });
    }
    m_panesLayout->addWidget(m_left, 1);
    m_panesLayout->addWidget(m_right, 1);
    return panes;
}

void MainWindow::createStatusBar()
{
    QStatusBar *bar = statusBar();
    bar->setSizeGripEnabled(false);
    m_message = new StatusMessage(m_transfers, bar);
    // One height in every state (task 021).
    bar->setFixedHeight(std::max(StatusMessage::kBarHeight, m_message->button()->height() + 6));
    bar->addPermanentWidget(m_message, 1);
    connect(m_message, &StatusMessage::taskWanted, this, [this](quint64 task) {
        // Opened for a waiting decision: it closes by itself after the answer, as if the
        // program had opened it. Opened just to look: it stays.
        showTransfersPanel(m_message->status().tone == TransferTexts::Status::Tone::Waiting, task);
    });
    connect(m_message, &StatusMessage::listToggled, this, [this] {
        if (m_transfersPanel->isVisible()) {
            m_transfersPanel->hide();
            transfersPanelHiddenByUser();
            return;
        }
        showTransfersPanel(m_message->status().tone == TransferTexts::Status::Tone::Waiting,
                           m_message->status().task);
    });
    // The result was read in the status bar: the tasks that ended well need no row any more.
    connect(m_message, &StatusMessage::resultSeen, this, [this] {
        if (m_transfersPanel->isVisible())
            return;
        for (const core::TransferTaskInfo &task : m_transfers.tasks()) {
            if (core::isFinishedTransferState(task.state) && !transferHasProblem(task))
                m_transfers.remove(task.id);
        }
    });
}

void MainWindow::runTransfer(TransferAction action)
{
    constexpr int kNoTargetNoticeMs = 3000;
    const core::PaneSide activeSide = m_state.activePane();
    const core::PaneSide otherSide =
        activeSide == core::PaneSide::Left ? core::PaneSide::Right : core::PaneSide::Left;
    PaneWidget *from = pane(activeSide);
    const QString fromFolder = from->shownFolder();
    const QString toFolder = pane(otherSide)->shownFolder();
    const bool samePlace =
        !fromFolder.isEmpty() && !toFolder.isEmpty()
        && QString::compare(QDir::cleanPath(fromFolder), QDir::cleanPath(toFolder),
                            core::platform::defaultPathCaseSensitivity(toFolder))
               == 0;
    if (m_state.shownMode() == core::PaneLayoutMode::One || toFolder.isEmpty() || samePlace) {
        showNotice(tr("Open another folder in the other pane"), kNoTargetNoticeMs);
        return;
    }
    const QStringList names = from->selectedNames();
    if (names.isEmpty() || fromFolder.isEmpty())
        return;
    QStringList sources;
    for (const QString &name : names)
        sources << QDir(fromFolder).filePath(name);
    const bool copy = action == TransferAction::CopyToOtherPane;
    // The same task again (F5 pressed many times) is not added: the queue says so with 0.
    if (m_transfers.add(copy ? core::TransferKind::Copy : core::TransferKind::Move, sources,
                        toFolder)
        == 0)
        showNotice(copy ? tr("This copy is already in the queue")
                        : tr("This move is already in the queue"),
                   kNoTargetNoticeMs);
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
    case FileAction::NewFolder:
        pane(m_state.activePane())->createFolder();
        break;
    }
}

void MainWindow::deleteSelected(bool forGood)
{
    const PaneWidget *from = pane(m_state.activePane());
    const core::DeleteRequest request =
        m_actions.prepareDelete(from->shownFolder(), from->selectedNames(), forGood);
    if (request.isEmpty())
        return;
    if (!request.ask) {
        startDelete(request, false);
        return;
    }
    m_deleteQuestion = new DeleteQuestion(request, this);
    m_deleteQuestion->setAttribute(Qt::WA_DeleteOnClose);
    connect(m_deleteQuestion, &QDialog::accepted, this,
            [this, request] { startDelete(request, m_deleteQuestion->doNotAskAgain()); });
    m_deleteQuestion->open();
}

void MainWindow::startDelete(const core::DeleteRequest &request, bool doNotAskAgain)
{
    if (m_actions.startDelete(request, doNotAskAgain) == 0)
        showNotice(tr("This is already being deleted"), kDoneNoticeMs);
}

void MainWindow::transfersPanelHiddenByUser()
{
    m_panelOpenedByProgram = false;
    m_message->clearResult();
    for (const core::TransferTaskInfo &task : m_transfers.tasks()) {
        if (core::isFinishedTransferState(task.state))
            m_transfers.remove(task.id);
    }
}

void MainWindow::onTransfersChanged()
{
    m_message->refreshFromQueue();
    m_transfersPanel->refreshFromQueue();
    followTransferAttention();
}

void MainWindow::showTransfersPanel(bool byProgram, quint64 task)
{
    m_panelOpenedByProgram = byProgram;
    m_transfersPanel->refreshFromQueue();
    if (m_transfersPanel->isEmpty())
        return; // no empty panel (020-fix-7)
    // show() of a widget in the layout does not take the keyboard from the panes.
    m_transfersPanel->show();
    m_transfersPanel->scrollToTask(task);
}

void MainWindow::followTransferAttention()
{
    QString decision;
    quint64 decisionTask = 0;
    bool attention = false;
    for (const core::TransferTaskInfo &task : m_transfers.tasks()) {
        if (transferNeedsDecision(task)) {
            attention = true;
            if (decision.isEmpty()) {
                decision = QString::number(task.id) + QLatin1Char('|') + task.question->files.first().targetPath;
                decisionTask = task.id;
            }
        } else if (transferHasProblem(task)) {
            attention = true;
        }
    }
    // A new decision (another object or task) opens the list; the same one does not open it
    // again after the user hid it.
    if (!decision.isEmpty() && decision != m_decisionOpenedFor) {
        m_decisionOpenedFor = decision;
        if (!m_transfersPanel->isVisible())
            showTransfersPanel(true, decisionTask);
        return;
    }
    if (!attention && m_panelOpenedByProgram && m_transfersPanel->isVisible()) {
        m_transfersPanel->hide();
        m_panelOpenedByProgram = false;
    }
}

void MainWindow::onTransferFinished(quint64 id)
{
    const std::optional<core::TransferTaskInfo> task = m_transfers.task(id);
    if (!task)
        return;
    // Ended well: the status bar says what was done, calmly.
    if (task->state == core::TransferState::Done && task->failures.isEmpty()
        && !m_transfers.hasActiveTasks())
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

bool MainWindow::confirmCloseWithTransfers()
{
    if (!m_transfers.hasActiveTasks())
        return true;
    // The only question DUO asks about transfers (inventory section 12).
    QMessageBox box(QMessageBox::Question, tr("DUO"), tr("Transfers are running"),
                    QMessageBox::NoButton, this);
    QPushButton *wait = box.addButton(tr("Wait"), QMessageBox::RejectRole);
    QPushButton *cancelAndExit = box.addButton(tr("Cancel and exit"), QMessageBox::AcceptRole);
    box.setDefaultButton(wait);
    box.setEscapeButton(wait);
    box.exec();
    if (box.clickedButton() != cancelAndExit)
        return false;
    m_transfers.cancelAllAndWait();
    return true;
}

void MainWindow::showNotice(const QString &text, int ms, bool bad)
{
    m_message->showNotice(text, ms, bad);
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
    const bool one = mode == core::PaneLayoutMode::One;
    const bool leftActive = m_state.activePane() == core::PaneSide::Left;
    m_left->setVisible(!one || leftActive);
    m_right->setVisible(!one || !leftActive);

    m_left->refresh();
    m_right->refresh();
    applyTheme();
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
