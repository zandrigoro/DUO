#include <QApplication>
#include <QClipboard>
#include <QLocale>
#include <QTranslator>

#include <memory>

#include "duo/core/actions/file_actions.h"
#include "duo/core/actions/file_clipboard.h"
#include "duo/core/actions/file_drag.h"
#include "duo/core/actions/file_opener.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/history/history_journal.h"
#include "duo/core/history/history_store.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/platform/default_app_launcher.h"
#include "duo/core/state/state_store.h"
#include "duo/core/transfers/transfer_queue.h"
#include "duo/core/tree/pane_tree.h"
#include "after_first_paint.h"
#include "bulk_probe.h"
#include "click_probe.h"
#include "font_warmup.h"
#include "history_probe.h"
#include "list_probe.h"
#include "main_window.h"
#include "qt_clipboard.h"
#include "quit_probe.h"
#include "resize_probe.h"
#include "start_workspace.h"
#include "startup_probe.h"
#include "state_probe.h"
#include "system_drop.h"
#include "titlebar_fonts.h"
#include "transfer_probe.h"
#include "tree_probe.h"

int main(int argc, char* argv[])
{
#ifdef Q_OS_WIN
    // Startup time: Qt's default DirectWrite font database reads every installed font
    // when the first text is laid out (about 440 ms on a test PC with ~1500 fonts).
    // The documented GDI font engine option of the Windows platform plugin does not.
    // A QT_QPA_PLATFORM value set by the user still wins.
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "windows:fontengine=gdi");
    }
#endif

    // A plain QApplication unless the resize probe asks for frame timing (resize_probe.h).
    const std::unique_ptr<QApplication> app = duo::app::createApplication(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("DUO"));

    // The UI follows the system UI language; English when no translation matches. --lang
    // (or DUO_LANG) chooses another one, also for the numbers and dates (start_workspace.h).
    const duo::app::StartFolders start =
        duo::app::parseStartFolders(QCoreApplication::arguments());
    if (!start.language.isEmpty())
        QLocale::setDefault(QLocale(start.language));
    QTranslator translator;
    if (translator.load(start.language.isEmpty() ? QLocale::system() : QLocale(), QStringLiteral("duo"), QStringLiteral("_"), QStringLiteral(":/i18n"))) {
        QCoreApplication::installTranslator(&translator);
    }

    // Windows: keeps a one-time scan of all installed fonts out of the first maximize
    // (see titlebar_fonts.h). Fallback when that is not possible: do the scan early in a
    // background thread (font_warmup.h).
    const bool titleBarFontsExact = duo::app::registerTitleBarFonts();

    // The state lives in Core; the window only shows it. The saved state (task 017) is read
    // before anything is created; without one (or with a broken one) DUO starts as before.
    const QString stateFile = duo::app::stateFilePath(start);
    duo::core::StateStore stateStore(stateFile);
    duo::core::SavedState defaults;
    defaults.workspace = duo::app::createStartWorkspace(start);
    const duo::core::StateStore::LoadResult loaded = stateStore.load(defaults);
    duo::core::WindowLayoutState layoutState(loaded.state.workspace, loaded.state.layout);
    duo::core::ListSettings listSettings;
    listSettings.setShowHidden(loaded.state.showHidden);
    const auto folderSources = duo::core::FolderSourceRegistry::withBuiltInProviders();
    duo::core::PaneList leftList(layoutState, duo::core::PaneSide::Left, listSettings,
                                 folderSources);
    duo::core::PaneList rightList(layoutState, duo::core::PaneSide::Right, listSettings,
                                  folderSources);
    duo::core::PaneTree leftTree(layoutState, duo::core::PaneSide::Left, listSettings,
                                 folderSources);
    duo::core::PaneTree rightTree(layoutState, duo::core::PaneSide::Right, listSettings,
                                  folderSources);
    // The journal of the places shown in both panes (task 018). Its file is read after the
    // first paint; places shown before that are merged in.
    duo::core::HistoryJournal journal;
    journal.recordPlacesOf(leftList);
    journal.recordPlacesOf(rightList);
    duo::core::HistoryStore historyStore(journal, duo::app::historyFilePath(stateFile),
                                         loaded.state.saveHistory);
    // The transfer queue (task 020): one per app. Cheap to create: no thread, no timer runs
    // until the first task.
    std::shared_ptr<duo::core::platform::TransferFileSystem> transferFiles =
        duo::app::transferProbeFileSystem(); // nullptr: the local disks
    if (!transferFiles)
        transferFiles = duo::app::bulkProbeFileSystem();
    if (!transferFiles)
        transferFiles = duo::app::quitProbeFileSystem();
    if (!transferFiles)
        transferFiles = std::make_shared<duo::core::platform::LocalTransferFileSystem>();
    duo::core::TransferQueue transfers(transferFiles);
    // Delete, rename, new folder (task 022).
    duo::core::FileActions fileActions(transferFiles, transfers, layoutState);
    fileActions.addPane(&leftList, &leftTree);
    fileActions.addPane(&rightList, &rightTree);
    fileActions.setAsks(loaded.state.askDeleteWithoutTrash, loaded.state.askDeleteForGood);
    // Copy, cut and paste of files (task 026).
    duo::app::QtClipboard systemClipboard;
    // A probe's own clipboard lives here, so it is gone before the QApplication (task 034).
    std::unique_ptr<duo::core::SystemClipboard> probeClipboard = duo::app::bulkProbeClipboard();
    if (!probeClipboard)
        probeClipboard = duo::app::quitProbeClipboard();
    duo::core::FileClipboard fileClipboard(probeClipboard ? *probeClipboard : systemClipboard, transfers);
    fileClipboard.addPane(&leftList);
    fileClipboard.addPane(&rightList);
    QObject::connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, &fileClipboard,
                     &duo::core::FileClipboard::followClipboard);
    // Files dragged over the panes (task 031).
    const duo::app::SystemDrop systemDrop;
    duo::core::FileDrag fileDrag(transferFiles, transfers);
    // Files open in the programs of the system (task 027).
    std::shared_ptr<duo::core::platform::DefaultAppLauncher> launcher = duo::app::transferProbeLauncher();
    if (!launcher)
        launcher = duo::core::platform::createDefaultAppLauncher();
    duo::core::FileOpener fileOpener(launcher);
    duo::app::MainWindow window(layoutState, listSettings, leftList, rightList, leftTree,
                                rightTree, historyStore, transfers, fileActions, fileClipboard, fileOpener,
                                fileDrag);
    window.applyGeometry(loaded.state.window);
    if (loaded.broken) {
        window.showNotice(QCoreApplication::translate(
            "duo::app::MainWindow",
            "Could not read the saved state; started with the defaults"));
    }

    // What is saved, taken when a save starts. The shown tabs' focused item and scroll
    // position are kept in their view state first.
    stateStore.setSnapshot([&] {
        leftList.rememberShownPlace();
        rightList.rememberShownPlace();
        duo::core::SavedState state;
        state.workspace = layoutState.workspace();
        state.layout = layoutState.layoutChoices();
        state.window = window.currentGeometry();
        state.showHidden = listSettings.showHidden();
        state.saveHistory = historyStore.savingEnabled();
        state.askDeleteWithoutTrash = fileActions.asksWithoutTrash();
        state.askDeleteForGood = fileActions.asksForGood();
        return state;
    });
    const auto changed = [&stateStore] { stateStore.markChanged(); };
    QObject::connect(&layoutState, &duo::core::WindowLayoutState::changed, &stateStore, changed);
    QObject::connect(&layoutState, &duo::core::WindowLayoutState::tabViewChanged, &stateStore,
                     changed);
    QObject::connect(&layoutState, &duo::core::WindowLayoutState::treeStateChanged, &stateStore,
                     changed);
    QObject::connect(&layoutState, &duo::core::WindowLayoutState::windowSizesChanged, &stateStore,
                     changed);
    QObject::connect(&listSettings, &duo::core::ListSettings::showHiddenChanged, &stateStore,
                     changed);
    QObject::connect(&fileActions, &duo::core::FileActions::asksChanged, &stateStore, changed);
    QObject::connect(&window, &duo::app::MainWindow::geometryChanged, &stateStore, changed);
    QObject::connect(&historyStore, &duo::core::HistoryStore::savingEnabledChanged, &stateStore,
                     changed);
    // A normal exit: the last change is written now, while the window still has its geometry.
    QObject::connect(&window, &duo::app::MainWindow::closing, &stateStore, [&] {
        stateStore.flush();
        historyStore.flush();
    });
    // The main window closed: DUO ends. Not left to "the last window closed" of Qt, which on macOS does
    // not come when the close waited for the quit question (task 034, CI run 48835267612).
    QObject::connect(&window, &duo::app::MainWindow::closing, qApp, &QCoreApplication::quit,
                     Qt::QueuedConnection);
    // Every way out, also the end of the session (Windows: WM_ENDSESSION, after which the system ends
    // DUO without waiting; task 034): the state is written first, then the transfers stop as Cancel
    // does, so nothing half-written is left under a final name. Nothing is torn down before this.
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, &stateStore, [&] {
        stateStore.flush();
        historyStore.flush();
        transfers.cancelAllAndWait();
    });
    duo::app::runAfterFirstPaint(window, [&historyStore] { historyStore.startLoading(); });

    duo::app::installStartupProbe(window);
    duo::app::installStateProbe(window, stateStore);
    duo::app::installHistoryProbe(window, journal, layoutState);
    duo::app::installListProbe(window, leftList);
    duo::app::installResizeProbe(window);
    duo::app::installTransferProbe(window, transfers, layoutState);
    duo::app::installBulkProbe(window, transfers, leftList);
    duo::app::installQuitProbe(window, transfers, layoutState);
    duo::app::installTreeProbe(window, layoutState, leftTree);
    duo::app::installClickProbe(window, layoutState, leftList, rightList, leftTree, rightTree,
                                journal);
    std::unique_ptr<duo::app::FontWarmup> fontWarmup;
    if (!titleBarFontsExact) {
        fontWarmup = std::make_unique<duo::app::FontWarmup>(window);
    }
    window.show();
    const int code = QApplication::exec();
    stateStore.flush(); // quit without closing the window (a probe)
    historyStore.flush();
    return code;
}
