// Task 035: the search in the real window, without a screen (Qt's "offscreen" platform): the keys
// of the search field, the Folder column, and the file commands on results from several folders.

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "duo/core/actions/file_actions.h"
#include "duo/core/actions/file_clipboard.h"
#include "duo/core/actions/file_drag.h"
#include "duo/core/actions/file_opener.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/history/history_store.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/platform/default_app_launcher.h"
#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_queue.h"
#include "duo/core/tree/pane_tree.h"
#include "file_list_view.h"
#include "main_window.h"
#include "pane_widget.h"
#include "qt_clipboard.h"
#include "search_row.h"
#include "test_support.h"

using namespace duo::core;
using namespace duo::app;

namespace {

constexpr int kWaitMs = 20000;

bool writeFile(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
}

// No program is ever started.
class NoLauncher : public platform::DefaultAppLauncher
{
public:
    platform::OpenResult openPath(const QString &) override { return {}; }
};

// A Trash of our own, next to the work folder.
class OwnTrash : public platform::LocalTransferFileSystem
{
public:
    explicit OwnTrash(const QString &folder) : m_folder(folder) {}
    bool hasTrash(const QString &) override { return true; }
    bool moveToTrash(const QString &path, QString *detail, QString *where) override
    {
        QDir().mkpath(m_folder);
        *where = QDir(m_folder).filePath(QFileInfo(path).fileName());
        return rename(path, *where, detail);
    }

private:
    QString m_folder;
};

Workspace workspaceWith(const QString &left, const QString &right)
{
    const auto pane = [](const QString &path) {
        TabSet set;
        set.tabs.emplace_back(FolderTarget{path});
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane(left);
    workspace.right = pane(right);
    return workspace;
}

// DUO as main() puts it together.
struct Duo
{
    Duo(const QString &left, const QString &right, const QString &work)
        : state(workspaceWith(left, right))
        , registry(FolderSourceRegistry::withBuiltInProviders())
        , leftList(state, PaneSide::Left, settings, registry)
        , rightList(state, PaneSide::Right, settings, registry)
        , leftTree(state, PaneSide::Left, settings, registry)
        , rightTree(state, PaneSide::Right, settings, registry)
        , history(journal, QDir(work).filePath(QStringLiteral("history.json")), false)
        , fs(std::make_shared<OwnTrash>(QDir(work).filePath(QStringLiteral("trash"))))
        , queue(fs)
        , actions(fs, queue, state)
        , clipboard(systemClipboard, queue)
        , opener(std::make_shared<NoLauncher>())
        , drag(fs, queue)
        , finished(&queue, &TransferQueue::taskFinished)
        , window(state, settings, leftList, rightList, leftTree, rightTree, history, queue, actions, clipboard,
                 opener, drag)
    {
        actions.addPane(&leftList, &leftTree);
        actions.addPane(&rightList, &rightTree);
        window.show();
        state.setActivePane(PaneSide::Left);
    }

    PaneWidget *pane() const { return window.pane(PaneSide::Left); }
    QAbstractItemView *view() const { return pane()->currentView(); }
    QLineEdit *field() const { return pane()->searchRow()->field(); }
    FileListModel *model() { return leftList.model(); }
    int rowOf(const QString &relativePath)
    {
        for (int row = 0; row < model()->rowCount(); ++row) {
            if (model()->itemAt(row).relativePath() == relativePath)
                return row;
        }
        return -1;
    }
    // Waits for the search to end with `rows` rows.
    bool resultsShown(int rows)
    {
        return QTest::qWaitFor([&] {
            return leftList.searchState() == PaneList::SearchState::Done && model()->rowCount() == rows;
        }, kWaitMs);
    }
    bool tasksDone(int count)
    {
        return QTest::qWaitFor([&] { return finished.size() >= count && !queue.hasActiveTasks(); }, kWaitMs);
    }
    void selectResults(const QStringList &paths) { model()->selectNames(paths, Qt::CaseSensitive); }

    WindowLayoutState state;
    ListSettings settings;
    FolderSourceRegistry registry;
    PaneList leftList;
    PaneList rightList;
    PaneTree leftTree;
    PaneTree rightTree;
    HistoryJournal journal;
    HistoryStore history;
    std::shared_ptr<platform::TransferFileSystem> fs;
    TransferQueue queue;
    FileActions actions;
    QtClipboard systemClipboard;
    FileClipboard clipboard;
    FileOpener opener;
    FileDrag drag;
    QSignalSpy finished;
    MainWindow window;
};

} // namespace

class TestSearchWindow : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        m_root = QDir(m_dir->path()).filePath(QStringLiteral("root"));
        m_target = QDir(m_dir->path()).filePath(QStringLiteral("target"));
        QVERIFY(QDir().mkpath(m_target));
        QVERIFY(writeFile(m_root + QStringLiteral("/plan here.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/other.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/Reports/2025/plan A.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/Notes/plan B.txt")));
        m_duo = std::make_unique<Duo>(m_root, m_target, m_dir->path());
        QVERIFY(QTest::qWaitFor([this] {
            return m_duo->leftList.status() == PaneList::Status::Ready
                   && m_duo->rightList.status() == PaneList::Status::Ready;
        }, kWaitMs));
    }
    void cleanup() { m_duo.reset(); }

    void ctrlFShowsTheRowAndEscGivesTheKeyboardBack()
    {
        Duo &duo = *m_duo;
        QVERIFY(!duo.pane()->searchRow()->isVisible());
        duo.view()->setFocus();
        QTest::keyClick(duo.view(), Qt::Key_F, Qt::ControlModifier);
        QVERIFY(duo.pane()->searchRow()->isVisible());
        QVERIFY(duo.pane()->searchButton()->isChecked());
        QVERIFY(QTest::qWaitFor([&] { return duo.field()->hasFocus(); }, 2000));

        QTest::keyClicks(duo.field(), QStringLiteral("PLAN"));
        QCOMPARE(duo.leftList.searchText(), QStringLiteral("PLAN"));
        QCOMPARE(duo.model()->rowCount(), 1); // "plan here.txt": narrowed at once
        // Esc clears the field; a second Esc gives the keyboard back to the list, the row stays.
        QTest::keyClick(duo.field(), Qt::Key_Escape);
        QVERIFY(duo.field()->text().isEmpty());
        QCOMPARE(duo.model()->rowCount(), 4);
        QVERIFY(duo.field()->hasFocus());
        QTest::keyClick(duo.field(), Qt::Key_Escape);
        QVERIFY(QTest::qWaitFor([&] { return duo.view()->hasFocus(); }, 2000));
        QVERIFY(duo.pane()->searchRow()->isVisible());
        // The lens again hides the row and clears the text.
        QTest::keyClick(duo.view(), Qt::Key_F, Qt::ControlModifier);
        QTest::keyClicks(duo.field(), QStringLiteral("other"));
        duo.pane()->searchButton()->click();
        QVERIFY(!duo.pane()->searchRow()->isVisible());
        QVERIFY(duo.leftList.searchText().isEmpty());
        QCOMPARE(duo.model()->rowCount(), 4);
    }

    void enterMovesTheKeyboardToTheFirstRow()
    {
        Duo &duo = *m_duo;
        duo.pane()->showSearch();
        QTest::keyClicks(duo.field(), QStringLiteral(".txt"));
        QCOMPARE(duo.model()->rowCount(), 2);
        duo.model()->setFocusedRow(1);
        QTest::keyClick(duo.field(), Qt::Key_Return);
        QVERIFY(QTest::qWaitFor([&] { return duo.view()->hasFocus(); }, 2000));
        QCOMPARE(duo.model()->focusedRow(), 0);
        QCOMPARE(duo.view()->currentIndex().row(), 0);
    }

    void insSwitchesTheTickAndTheFolderColumn()
    {
        Duo &duo = *m_duo;
        auto *header = static_cast<FileListView *>(duo.pane()->listView())->header();
        const int folderColumn = static_cast<int>(FileListColumn::Folder);
        QVERIFY(header->isSectionHidden(folderColumn));
        duo.pane()->showSearch();
        QTest::keyClicks(duo.field(), QStringLiteral("plan"));
        QTest::keyClick(duo.field(), Qt::Key_Insert);
        QVERIFY(duo.pane()->searchRow()->subfoldersBox()->isChecked());
        QVERIFY(duo.leftList.searchInSubfolders());
        QVERIFY(duo.resultsShown(3));
        QVERIFY(!header->isSectionHidden(folderColumn)); // the Folder column, right after Name
        QCOMPARE(header->visualIndex(folderColumn), 1);
        QCOMPARE(duo.model()->index(duo.rowOf(QStringLiteral("Reports/2025/plan A.txt")), folderColumn).data().toString(),
                 QDir::toNativeSeparators(QStringLiteral("Reports/2025")));
        QTest::keyClick(duo.field(), Qt::Key_Insert);
        QVERIFY(!duo.leftList.searchInSubfolders());
        QVERIFY(header->isSectionHidden(folderColumn));
        QVERIFY(QTest::qWaitFor([&] { return duo.model()->rowCount() == 1; }, kWaitMs)); // the folder, filtered
    }

    void tickStaysAfterGoingToAnotherFolder()
    {
        Duo &duo = *m_duo;
        duo.pane()->showSearch();
        duo.pane()->searchRow()->subfoldersBox()->setChecked(true);
        QTest::keyClicks(duo.field(), QStringLiteral("plan"));
        QVERIFY(duo.resultsShown(3));
        // Enter on a folder of the results opens it in this tab: the search ends.
        duo.leftList.setSearchText(QStringLiteral("Reports"));
        QVERIFY(duo.resultsShown(1));
        duo.view()->setFocus();
        duo.model()->setFocusedRow(0);
        duo.view()->setCurrentIndex(duo.model()->index(0, 0));
        QTest::keyClick(duo.view(), Qt::Key_Return);
        QVERIFY(QTest::qWaitFor([&] { return duo.leftList.folderPath().endsWith(QLatin1String("Reports")); }, kWaitMs));
        QVERIFY(duo.field()->text().isEmpty());
        QVERIFY(duo.pane()->searchRow()->subfoldersBox()->isChecked());
        QVERIFY(!duo.leftList.showsResults());
    }

    void doubleClickOnTheFolderCellOpensANewTab()
    {
        Duo &duo = *m_duo;
        duo.pane()->showSearch();
        duo.pane()->searchRow()->subfoldersBox()->setChecked(true);
        QTest::keyClicks(duo.field(), QStringLiteral("plan"));
        QVERIFY(duo.resultsShown(3));
        const int row = duo.rowOf(QStringLiteral("Reports/2025/plan A.txt"));
        QVERIFY(row >= 0);
        const QModelIndex cell = duo.model()->index(row, static_cast<int>(FileListColumn::Folder));
        duo.view()->scrollTo(cell);
        const QPoint point = duo.view()->visualRect(cell).center();
        QTest::mouseClick(duo.view()->viewport(), Qt::LeftButton, {}, point);
        QTest::mouseDClick(duo.view()->viewport(), Qt::LeftButton, {}, point);
        QCOMPARE(int(duo.state.tabs(PaneSide::Left).size()), 2);
        QCOMPARE(duo.state.activeTabIndex(PaneSide::Left), 1); // next to the search tab
        QVERIFY(QTest::qWaitFor([&] {
            const int focused = duo.model()->focusedRow();
            return duo.leftList.status() == PaneList::Status::Ready && focused >= 0
                   && duo.model()->itemAt(focused).name == QLatin1String("plan A.txt")
                   && duo.model()->isRowSelected(focused);
        }, kWaitMs));
        QVERIFY(duo.leftList.folderPath().endsWith(QLatin1String("Reports/2025")));
        // The search tab stays as it was: its text and tick.
        duo.state.setActiveTabIndex(PaneSide::Left, 0);
        QCOMPARE(duo.leftList.searchText(), QStringLiteral("plan"));
        QVERIFY(duo.leftList.showsResults());
    }

    void f5CopiesResultsFromSeveralFolders()
    {
        Duo &duo = *m_duo;
        duo.pane()->showSearch();
        duo.pane()->searchRow()->subfoldersBox()->setChecked(true);
        QTest::keyClicks(duo.field(), QStringLiteral("plan "));
        QVERIFY(duo.resultsShown(3));
        duo.selectResults({QStringLiteral("Reports/2025/plan A.txt"), QStringLiteral("Notes/plan B.txt")});
        QCOMPARE(duo.model()->selection().items, 2);
        duo.view()->setFocus();
        QTest::keyClick(duo.view(), Qt::Key_F5);
        QVERIFY(duo.tasksDone(1));
        // Straight into the target folder, each by its name.
        QVERIFY(QFile::exists(m_target + QStringLiteral("/plan A.txt")));
        QVERIFY(QFile::exists(m_target + QStringLiteral("/plan B.txt")));
        QVERIFY(QFile::exists(m_root + QStringLiteral("/Reports/2025/plan A.txt"))); // a copy
        QCOMPARE(duo.model()->rowCount(), 3);
    }

    void f6AndCtrlZWithSeveralFolders()
    {
        Duo &duo = *m_duo;
        duo.pane()->showSearch();
        duo.pane()->searchRow()->subfoldersBox()->setChecked(true);
        QTest::keyClicks(duo.field(), QStringLiteral("plan "));
        QVERIFY(duo.resultsShown(3));
        duo.selectResults({QStringLiteral("Reports/2025/plan A.txt"), QStringLiteral("Notes/plan B.txt")});
        duo.view()->setFocus();
        QTest::keyClick(duo.view(), Qt::Key_F6);
        QVERIFY(duo.tasksDone(1));
        QVERIFY(QFile::exists(m_target + QStringLiteral("/plan A.txt")));
        QVERIFY(QFile::exists(m_target + QStringLiteral("/plan B.txt")));
        QVERIFY(!QFile::exists(m_root + QStringLiteral("/Notes/plan B.txt")));
        // The moved ones lose their rows in the results.
        QVERIFY(QTest::qWaitFor([&] { return duo.model()->rowCount() == 1; }, kWaitMs));
        // Ctrl+Z moves each one back into its own folder.
        duo.view()->setFocus();
        QTest::keyClick(duo.view(), Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(duo.tasksDone(2));
        QVERIFY(QFile::exists(m_root + QStringLiteral("/Reports/2025/plan A.txt")));
        QVERIFY(QFile::exists(m_root + QStringLiteral("/Notes/plan B.txt")));
        QVERIFY(!QFile::exists(m_target + QStringLiteral("/plan A.txt")));
    }

    void deleteOfAResultRemovesItsRow()
    {
        Duo &duo = *m_duo;
        duo.pane()->showSearch();
        duo.pane()->searchRow()->subfoldersBox()->setChecked(true);
        QTest::keyClicks(duo.field(), QStringLiteral("plan "));
        QVERIFY(duo.resultsShown(3));
        duo.selectResults({QStringLiteral("Notes/plan B.txt")});
        duo.view()->setFocus();
        QTest::keyClick(duo.view(), Qt::Key_Delete);
        QVERIFY(duo.tasksDone(1));
        QVERIFY(!QFile::exists(m_root + QStringLiteral("/Notes/plan B.txt")));
        QVERIFY(QTest::qWaitFor([&] { return duo.model()->rowCount() == 2; }, kWaitMs));
        QCOMPARE(duo.rowOf(QStringLiteral("Notes/plan B.txt")), -1);
        QVERIFY(duo.leftList.showsResults());
    }

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_root;
    QString m_target;
    std::unique_ptr<Duo> m_duo;
};

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // On Windows this platform looks for fonts in Qt's own folder, which has none.
    if (duo::tests::isWindows())
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR") + "/Fonts");
    QApplication app(argc, argv);
    TestSearchWindow test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_search_window.moc"
