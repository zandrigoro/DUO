// Task 017: the saved state (workspace, layout, window, settings) and its restore (Core).

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/model/model_json.h"
#include "duo/core/platform/app_data_folder.h"
#include "duo/core/state/saved_state.h"
#include "duo/core/state/state_store.h"
#include "duo/core/window_metrics.h"

using namespace duo::core;

namespace {

PaneState paneWith(std::initializer_list<QString> paths, int active = 0)
{
    TabSet set;
    for (const QString &path : paths)
        set.tabs.emplace_back(FolderTarget{path});
    set.activeTabIndex = active;
    PaneState pane;
    pane.tabSets.push_back(std::move(set));
    return pane;
}

ViewState iconsView()
{
    ViewState view;
    view.mode = ViewMode::Icons;
    view.sort = SortState{QStringLiteral("size"), SortDirection::Descending};
    view.columns = {ColumnState{QStringLiteral("name"), 220, true},
                    ColumnState{QStringLiteral("size"), 90, false}};
    view.scrollOffset = 345;
    view.selectedNames = {QStringLiteral("a.txt"), QStringLiteral("б.txt")};
    view.focusedName = QStringLiteral("б.txt");
    return view;
}

// Two panes, tabs of every kind, view states, a tree, closed tabs, layout, settings, window.
SavedState fullState()
{
    SavedState state;
    state.workspace.name = QStringLiteral("Головний");
    TabSet left;
    left.tabs.emplace_back(FolderTarget{QStringLiteral("/home/user/Документи")}, iconsView());
    left.tabs.emplace_back(SearchTarget{QStringLiteral("/home/user"), QStringLiteral("*.pdf")});
    left.tabs.emplace_back(CollectionTarget{QUuid::createUuid()});
    left.tabs.emplace_back(FileTarget{QStringLiteral("/home/user/a.txt")});
    left.tabs.emplace_back(ApplicationTarget{QStringLiteral("/usr/bin/editor"),
                                             {QStringLiteral("--new")}});
    left.tabs.emplace_back(UrlTarget{QUrl(QStringLiteral("https://example.org/x?y=1"))});
    left.activeTabIndex = 2;
    state.workspace.left.tabSets.push_back(std::move(left));
    state.workspace.left.tree = TreeState{true, 240,
                                          {QStringLiteral("/home"), QStringLiteral("/home/user")},
                                          QStringLiteral("/home/user")};
    state.workspace.left.closedTabs.push_back(
        ClosedTab{Tab(FolderTarget{QStringLiteral("/tmp/closed-1")}, iconsView()), 1});
    state.workspace.left.closedTabs.push_back(
        ClosedTab{Tab(FolderTarget{QStringLiteral("/tmp/closed-2")}), 4});
    state.workspace.right = paneWith({QStringLiteral("/a"), QStringLiteral("/b")}, 1);
    state.layout = LayoutChoices{PaneLayout::Stacked, true, PaneSide::Right, ThemeChoice::Dark};
    state.layout.viewer = true;
    state.layout.windowSizes.insert(QStringLiteral("conflictList"), QSize(930, 500));
    state.window = WindowGeometry{QRect(120, 80, 1300, 900), true, QStringLiteral("DISPLAY2")};
    state.showHidden = true;
    state.askDeleteWithoutTrash = false;
    return state;
}

SavedState defaultState()
{
    SavedState state;
    state.workspace.name = QStringLiteral("Main");
    state.workspace.left = paneWith({QStringLiteral("/home/default")});
    state.workspace.right = paneWith({QStringLiteral("/tmp/default")});
    return state;
}

QByteArray compact(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

void writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(bytes);
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

QJsonObject readJson(const QString &path)
{
    return QJsonDocument::fromJson(readFile(path)).object();
}

QString firstFolder(const PaneState &pane)
{
    const FolderTarget *folder = activeTab(pane)->target().as<FolderTarget>();
    return folder ? folder->path : QString();
}

} // namespace

class TestState : public QObject
{
    Q_OBJECT

private slots:
    void fullStateRoundTripsThroughTheFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("state.json"));
        const SavedState original = fullState();
        {
            StateStore store(path);
            store.setSnapshot([&] { return original; });
            store.markChanged();
            store.flush();
            QCOMPARE(store.writeCount(), 1);
        }
        StateStore store(path);
        const StateStore::LoadResult loaded = store.load(defaultState());
        QVERIFY(loaded.fromFile);
        QVERIFY(!loaded.broken);
        QVERIFY(!loaded.newerVersion);
        // Everything comes back: the same JSON, field for field.
        QCOMPARE(compact(json::toJson(loaded.state)), compact(json::toJson(original)));

        const SavedState &s = loaded.state;
        QCOMPARE(s.workspace.left.tabSets[0].tabs.size(), std::size_t(6));
        QCOMPARE(s.workspace.left.tabSets[0].activeTabIndex, 2);
        QVERIFY(s.workspace.left.tabSets[0].tabs[0].view() == iconsView());
        QCOMPARE(int(s.workspace.left.tabSets[0].tabs[5].target().kind()), int(TargetKind::Url));
        QVERIFY(s.workspace.left.tree == original.workspace.left.tree);
        QCOMPARE(s.workspace.left.closedTabs.size(), std::size_t(2));
        QCOMPARE(s.workspace.left.closedTabs[1].index, 4);
        QCOMPARE(s.workspace.right.tabSets[0].activeTabIndex, 1);
        QVERIFY(s.layout == original.layout);
        QVERIFY(s.window == original.window);
        QVERIFY(s.showHidden);
        QVERIFY(!s.askDeleteWithoutTrash); // "Do not ask again" (task 022), each question by itself
        QVERIFY(s.askDeleteForGood);
        QCOMPARE(readJson(path).value(QStringLiteral("version")).toInt(), kStateVersion);
    }

    void closedTabsReopenAfterRestore()
    {
        const SavedState saved = fullState();
        const QJsonObject text = json::toJson(saved);
        const SavedState restored = json::savedStateFromJson(text, defaultState());
        WindowLayoutState state(restored.workspace, restored.layout);
        QVERIFY(state.canReopenClosedTab(PaneSide::Left));
        QVERIFY(state.reopenClosedTab(PaneSide::Left));
        QCOMPARE(firstFolder(state.pane(PaneSide::Left)), QStringLiteral("/tmp/closed-2"));
        QCOMPARE(state.activeTabIndex(PaneSide::Left), 4);
        QVERIFY(state.reopenClosedTab(PaneSide::Left));
        QCOMPARE(firstFolder(state.pane(PaneSide::Left)), QStringLiteral("/tmp/closed-1"));
        QVERIFY(state.activeTab(PaneSide::Left)->view() == iconsView());
        QCOMPARE(state.layoutChoices().theme, ThemeChoice::Dark);
        QVERIFY(state.onePane());
        QVERIFY(state.viewer());
    }

    void backAndForwardHistoryIsNotSaved()
    {
        SavedState saved = defaultState();
        Tab &tab = saved.workspace.left.tabSets[0].tabs[0];
        tab.navigate(FolderTarget{QStringLiteral("/one")});
        tab.navigate(FolderTarget{QStringLiteral("/two")});
        tab.goBack();
        QVERIFY(tab.history().canGoBack());
        QVERIFY(tab.history().canGoForward());

        const QByteArray text = compact(json::toJson(saved));
        QVERIFY(!text.contains("history"));
        QVERIFY(!text.contains("/two")); // only the forward entry had it
        QVERIFY(!text.contains("/home/default")); // only the back entry had it

        const SavedState restored =
            json::savedStateFromJson(QJsonDocument::fromJson(text).object(), defaultState());
        const Tab &back = restored.workspace.left.tabSets[0].tabs[0];
        QCOMPARE(firstFolder(restored.workspace.left), QStringLiteral("/one"));
        QVERIFY(!back.history().canGoBack());
        QVERIFY(!back.history().canGoForward());
    }

    void missingFieldsGetDefaults()
    {
        const SavedState defaults = defaultState();
        json::StateReadResult result = json::StateReadResult::Invalid;

        // Only a version: everything is the default.
        SavedState s = json::savedStateFromJson(QJsonObject{{QStringLiteral("version"), 1}},
                                                defaults, &result);
        QCOMPARE(int(result), int(json::StateReadResult::Ok));
        QCOMPARE(compact(json::toJson(s)), compact(json::toJson(defaults)));
        QVERIFY(!s.window);

        // A tab with only a target, a pane with only tab sets, a layout with one field.
        const QJsonObject tab{{QStringLiteral("target"),
                               QJsonObject{{QStringLiteral("kind"), QStringLiteral("folder")},
                                           {QStringLiteral("path"), QStringLiteral("/x")}}}};
        const QJsonObject pane{
            {QStringLiteral("tabSets"),
             QJsonArray{QJsonObject{{QStringLiteral("tabs"), QJsonArray{tab}}}}}};
        const QJsonObject object{
            {QStringLiteral("version"), 1},
            {QStringLiteral("workspace"),
             QJsonObject{{QStringLiteral("left"), pane}, {QStringLiteral("right"), pane}}},
            {QStringLiteral("layout"), QJsonObject{{QStringLiteral("onePane"), true}}},
        };
        s = json::savedStateFromJson(object, defaults, &result);
        QCOMPARE(int(result), int(json::StateReadResult::Ok));
        QCOMPARE(firstFolder(s.workspace.left), QStringLiteral("/x"));
        QVERIFY(s.workspace.left.tabSets[0].tabs[0].view() == ViewState{});
        QVERIFY(!s.workspace.left.tabSets[0].tabs[0].id().isNull());
        QVERIFY(s.workspace.left.tree == TreeState{});
        QVERIFY(s.workspace.left.closedTabs.empty());
        QVERIFY(s.layout.onePane);
        QCOMPARE(s.layout.layout, PaneLayout::SideBySide);
        QCOMPARE(s.layout.activePane, PaneSide::Left);
        QVERIFY(!s.showHidden);
        QVERIFY(s.askDeleteWithoutTrash && s.askDeleteForGood); // a file from before task 022

        // A view without focus and scroll (written before task 016).
        const auto view = json::viewStateFromJson(
            QJsonObject{{QStringLiteral("mode"), QStringLiteral("icons")}});
        QVERIFY(view.has_value());
        QCOMPARE(view->mode, ViewMode::Icons);
        QCOMPARE(view->scrollOffset, 0);
        QVERIFY(view->focusedName.isEmpty());
    }

    void outOfRangeIndexesAndEmptyPanesAreRepaired()
    {
        SavedState saved = defaultState();
        saved.workspace.left.tabSets[0].activeTabIndex = 9;
        saved.workspace.right.tabSets.clear();
        for (int i = 0; i < WindowLayoutState::kClosedTabLimit + 5; ++i) {
            saved.workspace.left.closedTabs.push_back(
                ClosedTab{Tab(FolderTarget{QStringLiteral("/c%1").arg(i)}), -3});
        }
        const SavedState s = json::savedStateFromJson(json::toJson(saved), defaultState());
        QCOMPARE(s.workspace.left.tabSets[0].activeTabIndex, 0);
        QCOMPARE(firstFolder(s.workspace.right), QStringLiteral("/tmp/default"));
        QCOMPARE(int(s.workspace.left.closedTabs.size()), WindowLayoutState::kClosedTabLimit);
        QCOMPARE(s.workspace.left.closedTabs.back().tab.target().as<FolderTarget>()->path,
                 QStringLiteral("/c%1").arg(WindowLayoutState::kClosedTabLimit + 4));
        QCOMPARE(s.workspace.left.closedTabs.front().index, 0);
    }

    void unknownFieldsAreIgnored()
    {
        const SavedState original = fullState();
        QJsonObject object = json::toJson(original);
        object[QStringLiteral("futureFeature")] = QJsonObject{{QStringLiteral("a"), 1}};
        QJsonObject layout = object[QStringLiteral("layout")].toObject();
        layout[QStringLiteral("ribbon")] = true;
        object[QStringLiteral("layout")] = layout;
        QJsonObject workspace = object[QStringLiteral("workspace")].toObject();
        workspace[QStringLiteral("color")] = QStringLiteral("blue");
        object[QStringLiteral("workspace")] = workspace;

        json::StateReadResult result = json::StateReadResult::Invalid;
        const SavedState s = json::savedStateFromJson(object, defaultState(), &result);
        QCOMPARE(int(result), int(json::StateReadResult::Ok));
        QCOMPARE(compact(json::toJson(s)), compact(json::toJson(original)));
        // Kept no further: the next save writes only what DUO knows.
        const QByteArray written = compact(json::toJson(s));
        QVERIFY(!written.contains("futureFeature"));
        QVERIFY(!written.contains("ribbon"));
        QVERIFY(!written.contains("color"));
        QCOMPARE(s.workspace.left.tabSets[0].tabs.size(), std::size_t(6));
    }

    void brokenFileIsRenamedAndDefaultsAreUsed_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::newRow("not JSON") << QByteArray("{\"version\": 1, \"workspace\": {");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("an array") << QByteArray("[1, 2]");
        QTest::newRow("no version") << QByteArray("{\"something\": \"else\"}");
        QTest::newRow("broken workspace")
            << QByteArray("{\"version\": 1, \"workspace\": {\"left\": 5}}");
    }

    void brokenFileIsRenamedAndDefaultsAreUsed()
    {
        QFETCH(QByteArray, content);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("state.json"));
        writeFile(path, content);

        StateStore store(path);
        const SavedState defaults = defaultState();
        const StateStore::LoadResult loaded = store.load(defaults);
        QVERIFY(loaded.broken); // the window says it once
        QVERIFY(!loaded.fromFile);
        QCOMPARE(compact(json::toJson(loaded.state)), compact(json::toJson(defaults)));
        QVERIFY(!QFile::exists(path));
        QVERIFY(loaded.brokenCopy.startsWith(path + QStringLiteral(".broken-")));
        QCOMPARE(readFile(loaded.brokenCopy), content); // kept for the user

        // The next start finds no file: no second message.
        StateStore again(path);
        const StateStore::LoadResult second = again.load(defaultState());
        QVERIFY(!second.broken);
        QVERIFY(!second.fromFile);
    }

    void newerVersionIsNotOverwrittenUntilAChange()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("state.json"));
        QJsonObject object = json::toJson(fullState());
        object[QStringLiteral("version")] = kStateVersion + 1;
        object[QStringLiteral("newThing")] = true;
        const QByteArray original = QJsonDocument(object).toJson();
        writeFile(path, original);

        StateStore store(path);
        StateStore::LoadResult loaded = store.load(defaultState());
        QVERIFY(loaded.fromFile);
        QVERIFY(loaded.newerVersion);
        QVERIFY(!loaded.broken);
        QVERIFY(loaded.state.showHidden); // what is known was read
        SavedState current = loaded.state;
        store.setSnapshot([&] { return current; });

        // Notifications that change nothing (startup, a window event): not written.
        store.markChanged();
        store.markChanged();
        store.flush();
        QCOMPARE(store.writeCount(), 0);
        QCOMPARE(readFile(path), original);

        // A real change: written, in the current version.
        current.showHidden = false;
        store.markChanged();
        store.flush();
        QCOMPARE(store.writeCount(), 1);
        const QJsonObject written = readJson(path);
        QCOMPARE(written.value(QStringLiteral("version")).toInt(), kStateVersion);
        QVERIFY(!written.contains(QStringLiteral("newThing")));
        QCOMPARE(written.value(QStringLiteral("settings"))
                     .toObject()
                     .value(QStringLiteral("showHidden"))
                     .toBool(true),
                 false);
    }

    void newerVersionWithAnUnknownWorkspaceKeepsTheFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("state.json"));
        const QByteArray original =
            "{\"version\": 7, \"workspace\": {\"panes\": []}, "
            "\"settings\": {\"showHidden\": true}}";
        writeFile(path, original);
        StateStore store(path);
        const StateStore::LoadResult loaded = store.load(defaultState());
        QVERIFY(loaded.newerVersion);
        QVERIFY(!loaded.broken);
        QVERIFY(loaded.state.showHidden);
        QCOMPARE(firstFolder(loaded.state.workspace.left), QStringLiteral("/home/default"));
        QCOMPARE(readFile(path), original);
    }

    void manyChangesGiveFewWritesAndTheLastIsWrittenOnExit()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("state.json"));
        StateStore store(path);
        store.setDelays(100, 400);
        SavedState current = defaultState();
        int snapshots = 0;
        store.setSnapshot([&] {
            ++snapshots;
            return current;
        });

        // 30 changes, 20 ms apart (600 ms): a quiet moment never comes, so the longest delay
        // gives a write every 400 ms.
        for (int i = 0; i < 30; ++i) {
            current.workspace.left.tree.width = i + 1;
            store.markChanged();
            QTest::qWait(20);
        }
        store.waitForWrites();
        const int duringChanges = store.writeCount();
        // At least one write while the changes kept coming (the longest delay), not one per
        // change. (20 ms waits take longer on a busy runner: a few more writes, never 30.)
        QVERIFY2(duringChanges >= 1 && duringChanges <= 6,
                 qPrintable(QStringLiteral("writes: %1").arg(duringChanges)));

        // Then quiet: the last change is written within the quiet time.
        QTRY_VERIFY(!store.hasPendingChange());
        store.waitForWrites();
        QVERIFY(store.writeCount() <= duringChanges + 1);
        QCOMPARE(readJson(path)
                     .value(QStringLiteral("workspace")).toObject()
                     .value(QStringLiteral("left")).toObject()
                     .value(QStringLiteral("tree")).toObject()
                     .value(QStringLiteral("width")).toInt(),
                 30);
        const int beforeExit = store.writeCount();

        // A change right before exit: flush() writes it at once.
        current.showHidden = true;
        store.markChanged();
        store.flush();
        QVERIFY(!store.hasPendingChange());
        QCOMPARE(store.writeCount(), beforeExit + 1);
        QVERIFY(json::savedStateFromJson(readJson(path), defaultState()).showHidden);
        QCOMPARE(snapshots, store.writeCount());
        QCOMPARE(store.failedWriteCount(), 0);
    }

    void debounceWaitsForAQuietMoment()
    {
        QTemporaryDir dir;
        StateStore store(dir.filePath(QStringLiteral("state.json")));
        store.setDelays(1000, 5000);
        SavedState current = defaultState();
        store.setSnapshot([&] { return current; });
        current.showHidden = true;
        store.markChanged();
        QTest::qWait(100);
        QCOMPARE(store.writeCount(), 0); // still within the quiet time
        QTRY_COMPARE(store.writeCount(), 1);
    }

    void noTemporaryFileIsLeftBehind()
    {
        QTemporaryDir dir;
        const QString folder = dir.filePath(QStringLiteral("not/there/yet"));
        const QString path = QDir(folder).filePath(QStringLiteral("state.json"));
        StateStore store(path);
        SavedState current = fullState();
        store.setSnapshot([&] { return current; });
        for (int i = 0; i < 5; ++i) {
            current.workspace.left.tree.width = 100 + i;
            store.markChanged();
            store.flush();
        }
        QCOMPARE(store.writeCount(), 5);
        // Only the file itself: QSaveFile's temporary file was renamed over it each time.
        QCOMPARE(QDir(folder).entryList(QDir::Files | QDir::Hidden | QDir::System),
                 QStringList{QStringLiteral("state.json")});
        QCOMPARE(json::savedStateFromJson(readJson(path), defaultState()).workspace.left.tree.width,
                 104);
    }

    void aFailedWriteIsReported()
    {
        QTemporaryDir dir;
        // A folder where the file should be: the write cannot replace it.
        const QString path = dir.filePath(QStringLiteral("state.json"));
        QVERIFY(QDir().mkpath(path));
        StateStore store(path);
        QSignalSpy failed(&store, &StateStore::writeFailed);
        SavedState current = defaultState();
        store.setSnapshot([&] { return current; });
        store.markChanged();
        store.flush();
        QCOMPARE(store.writeCount(), 0);
        QCOMPARE(store.failedWriteCount(), 1);
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList());
    }

    void withoutAFileNothingIsReadOrWritten()
    {
        StateStore store(QString{});
        QVERIFY(!store.isEnabled());
        const StateStore::LoadResult loaded = store.load(defaultState());
        QVERIFY(!loaded.fromFile);
        QVERIFY(!loaded.broken);
        int snapshots = 0;
        store.setSnapshot([&] {
            ++snapshots;
            return defaultState();
        });
        store.markChanged();
        store.flush();
        store.saveNow();
        QCOMPARE(snapshots, 0);
        QCOMPARE(store.writeCount(), 0);
    }

    void onlyTheActiveTabIsReadAtStart()
    {
        QTemporaryDir dir;
        Workspace workspace;
        TabSet set;
        for (int i = 0; i < 20; ++i)
            set.tabs.emplace_back(FolderTarget{dir.path()});
        workspace.left.tabSets.push_back(set);
        workspace.right.tabSets.push_back(set);
        WindowLayoutState state(workspace);
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(list.readsStarted(), 1);
    }

    void aTabWhoseFolderVanishedGoesToTheParentWhenShown()
    {
        QTemporaryDir dir;
        const QString parent = dir.filePath(QStringLiteral("parent"));
        const QString gone = QDir(parent).filePath(QStringLiteral("gone"));
        QVERIFY(QDir().mkpath(parent));
        // A background tab restored with a folder deleted while DUO was closed.
        WindowLayoutState state(Workspace{QUuid::createUuid(), QStringLiteral("w"),
                                          paneWith({dir.path(), gone}), paneWith({dir.path()})});
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(list.readsStarted(), 1); // the background tab is not read at start

        state.setActiveTabIndex(PaneSide::Left, 1);
        QTRY_COMPARE(list.folderPath(), parent);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(state.activeTabIndex(PaneSide::Left), 1); // the same tab
        QVERIFY(list.vanishedNotice().has_value());
        QCOMPARE(list.vanishedNotice()->folderName, QStringLiteral("gone"));
        QCOMPARE(list.vanishedNotice()->openedPath, parent);
    }

    void theActiveTabAtStartWithAVanishedFolderGoesToTheParent()
    {
        QTemporaryDir dir;
        const QString gone = dir.filePath(QStringLiteral("gone/deeper"));
        WindowLayoutState state(Workspace{QUuid::createUuid(), QStringLiteral("w"),
                                          paneWith({gone}), paneWith({dir.path()})});
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        QTRY_COMPARE(list.folderPath(), QDir::cleanPath(dir.path()));
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QVERIFY(list.vanishedNotice().has_value());
    }

    void aTabOnAMissingDriveWaitsForIt()
    {
        QTemporaryDir dir;
        const QString drive = dir.filePath(QStringLiteral("drive"));
        const QString folder = QDir(drive).filePath(QStringLiteral("folder"));
        WindowLayoutState state(Workspace{QUuid::createUuid(), QStringLiteral("w"),
                                          paneWith({dir.path(), folder}), paneWith({dir.path()})});
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        // The drive is not there: no volume, no parent folder.
        bool driveThere = false;
        list.setVolumeChecks(VolumeChecks{[&](const QString &) { return driveThere; },
                                          [&](const QString &) { return driveThere; }});

        state.setActiveTabIndex(PaneSide::Left, 1);
        QTRY_VERIFY(list.waitingForVolume());
        QCOMPARE(list.status(), PaneList::Status::Unavailable);
        QVERIFY(list.unavailableReason() == UnavailableReason::DeviceNotReady);
        QCOMPARE(list.folderPath(), folder); // the tab keeps its folder
        QVERIFY(!list.vanishedNotice().has_value());

        // The drive comes back: the folder is shown.
        QVERIFY(QDir().mkpath(folder));
        QVERIFY(QFile(QDir(folder).filePath(QStringLiteral("a.txt"))).open(QIODevice::WriteOnly));
        driveThere = true;
        QTRY_COMPARE_WITH_TIMEOUT(list.status(), PaneList::Status::Ready,
                                  PaneList::kVolumeRetryMs * 3);
        QVERIFY(!list.waitingForVolume());
        QCOMPARE(list.model()->rowCount(), 1);
        QCOMPARE(list.folderPath(), folder);
    }

    void theFileIsInThePerUserAppDataFolder()
    {
        const QString before = QCoreApplication::applicationName();
        QCoreApplication::setApplicationName(QStringLiteral("DUO"));
        const QString folder = platform::appDataFolder();
        QCoreApplication::setApplicationName(before);
        qInfo("app data folder: %s", qPrintable(QDir::toNativeSeparators(folder)));
        QVERIFY(QDir::isAbsolutePath(folder));
        QCOMPARE(QDir(folder).dirName(), QStringLiteral("DUO"));
        QVERIFY(folder.startsWith(QDir::homePath()) || !qEnvironmentVariableIsEmpty("XDG_DATA_HOME"));
    }

    void windowGeometryOnAConnectedScreenIsKept()
    {
        const QList<ScreenArea> screens{{QStringLiteral("A"), QRect(0, 0, 1920, 1040)},
                                        {QStringLiteral("B"), QRect(1920, 0, 2560, 1400)}};
        const WindowGeometry saved{QRect(2100, 100, 1200, 900), true, QStringLiteral("B")};
        const WindowGeometry fitted = fitWindowGeometry(saved, screens, 0);
        QCOMPARE(fitted.normal, saved.normal);
        QVERIFY(fitted.maximized);
        QCOMPARE(fitted.screen, QStringLiteral("B"));
    }

    void windowGeometryOffScreenGetsTheDefault()
    {
        const QList<ScreenArea> screens{{QStringLiteral("A"), QRect(0, 0, 1920, 1040)}};
        // Was on a second screen that is no longer connected.
        const WindowGeometry saved{QRect(2100, 100, 1200, 900), true, QStringLiteral("B")};
        const WindowGeometry fitted = fitWindowGeometry(saved, screens, 0);
        QCOMPARE(fitted.normal.size(), defaultWindowSize());
        QCOMPARE(fitted.normal.center(), QRect(0, 0, 1920, 1040).center());
        QVERIFY(fitted.maximized); // still maximized, on the primary screen
        QCOMPARE(fitted.screen, QStringLiteral("A"));

        // The title edge above the screen, or most of the window outside it: the default.
        QCOMPARE(fitWindowGeometry(WindowGeometry{QRect(100, -500, 1100, 800), false, {}}, screens, 0)
                     .normal.size(),
                 defaultWindowSize());
        QCOMPARE(fitWindowGeometry(WindowGeometry{QRect(1500, 100, 1100, 800), false, {}}, screens, 0)
                     .normal.size(),
                 defaultWindowSize());
        // Nothing saved: the default, centred on the primary screen.
        const QList<ScreenArea> two{{QStringLiteral("A"), QRect(-1920, 0, 1920, 1040)},
                                    {QStringLiteral("P"), QRect(0, 0, 2560, 1400)}};
        const WindowGeometry fresh = fitWindowGeometry(std::nullopt, two, 1);
        QCOMPARE(fresh.normal.center(), QRect(0, 0, 2560, 1400).center());
        QVERIFY(!fresh.maximized);
    }

    void windowGeometryIsNeverBelowTheMinimum()
    {
        const QList<ScreenArea> screens{{QStringLiteral("A"), QRect(0, 0, 1920, 1040)}};
        const WindowGeometry tiny{QRect(50, 50, 300, 200), false, QStringLiteral("A")};
        const WindowGeometry fitted = fitWindowGeometry(tiny, screens, 0);
        QCOMPARE(fitted.normal.topLeft(), QPoint(50, 50));
        QCOMPARE(fitted.normal.size(), minimumWindowSize());

        // Larger than the screen now (a smaller monitor): made as large as the screen.
        const WindowGeometry huge{QRect(0, 0, 3000, 2000), false, QStringLiteral("A")};
        QCOMPARE(fitWindowGeometry(huge, screens, 0).normal, QRect(0, 0, 1920, 1040));
    }
};

QTEST_GUILESS_MAIN(TestState)
#include "tst_state.moc"
