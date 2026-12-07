// Task 016: tabs in both panes (Core).

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>
#include <vector>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/platform/folder_watcher.h"
#include "duo/core/tabs/tab_list.h"
#include "duo/core/tree/pane_tree.h"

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

Workspace workspaceWith(std::initializer_list<QString> left, std::initializer_list<QString> right,
                        int leftActive = 0)
{
    Workspace workspace;
    workspace.left = paneWith(left, leftActive);
    workspace.right = paneWith(right);
    return workspace;
}

QString pathOf(const Tab &tab)
{
    const FolderTarget *folder = tab.target().as<FolderTarget>();
    return folder ? folder->path : QString();
}

QStringList pathsOf(const WindowLayoutState &state, PaneSide side)
{
    QStringList paths;
    for (const Tab &tab : state.tabs(side))
        paths << pathOf(tab);
    return paths;
}

QString activePath(const WindowLayoutState &state, PaneSide side)
{
    const Tab *tab = state.activeTab(side);
    return tab ? pathOf(*tab) : QString();
}

QString focusedName(const FileListModel &model)
{
    const int row = model.focusedRow();
    return row < 0 ? QString() : model.itemAt(row).name;
}

bool writeFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly);
}

// A watcher that only records which folder it was made for.
class QuietWatcher final : public platform::FolderWatcher
{
public:
    bool isWatching() const override { return true; }
};

struct Watchers
{
    QStringList created;
    platform::FolderWatcherFactory factory()
    {
        return [this](const QString &path) {
            created << QDir::cleanPath(path);
            return std::make_unique<QuietWatcher>();
        };
    }
};

const QString A = QStringLiteral("/a");
const QString B = QStringLiteral("/b");
const QString C = QStringLiteral("/c");
const QString R = QStringLiteral("/r");

} // namespace

class TestTabs : public QObject
{
    Q_OBJECT

private slots:
    // --- WindowLayoutState tab operations ------------------------------------------------

    void newTabOpensTheSameFolderAfterTheActiveOne()
    {
        WindowLayoutState state(workspaceWith({A, B, C}, {R}));
        state.setActiveTabIndex(PaneSide::Left, 1);
        state.navigateActiveTab(PaneSide::Left, FolderTarget{QStringLiteral("/b/x")});
        ViewState view = state.activeTab(PaneSide::Left)->view();
        view.mode = ViewMode::Icons;
        view.focusedName = QStringLiteral("f");
        view.scrollOffset = 9;
        state.setActiveTabView(PaneSide::Left, view);

        QSignalSpy changed(&state, &WindowLayoutState::changed);
        state.newTab(PaneSide::Left);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(pathsOf(state, PaneSide::Left),
                 QStringList({A, QStringLiteral("/b/x"), QStringLiteral("/b/x"), C}));
        QCOMPARE(state.activeTabIndex(PaneSide::Left), 2);
        const Tab &tab = *state.activeTab(PaneSide::Left);
        QVERIFY(tab.id() != state.tabs(PaneSide::Left)[1].id());
        QVERIFY(!tab.history().canGoBack()); // a fresh history
        QCOMPARE(tab.view().mode, ViewMode::Icons); // how it shows things is copied
        QVERIFY(tab.view().focusedName.isEmpty()); // where it was is not
        QCOMPARE(tab.view().scrollOffset, 0);
        QCOMPARE(pathsOf(state, PaneSide::Right), QStringList({R})); // the other pane: nothing
    }

    void closeTabActivatesTheNeighbour()
    {
        WindowLayoutState state(workspaceWith({A, B, C}, {R}, 1));
        QSignalSpy changed(&state, &WindowLayoutState::changed);
        state.closeTab(PaneSide::Left, 1); // the active one: the right neighbour takes over
        QCOMPARE(changed.size(), 1);
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({A, C}));
        QCOMPARE(activePath(state, PaneSide::Left), C);

        state.closeTab(PaneSide::Left, 1); // the active last one: the left neighbour
        QCOMPARE(activePath(state, PaneSide::Left), A);

        WindowLayoutState other(workspaceWith({A, B, C}, {R}, 2));
        other.closeTab(PaneSide::Left, 0); // before the active one: the active stays
        QCOMPARE(activePath(other, PaneSide::Left), C);
        QCOMPARE(other.activeTabIndex(PaneSide::Left), 1);
    }

    void lastTabCannotBeClosed()
    {
        WindowLayoutState state(workspaceWith({A}, {R}));
        QSignalSpy changed(&state, &WindowLayoutState::changed);
        state.closeTab(PaneSide::Left, 0);
        state.closeOtherTabs(PaneSide::Left, 0);
        state.closeTab(PaneSide::Left, 5);
        QCOMPARE(changed.size(), 0);
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({A}));
        QVERIFY(!state.canReopenClosedTab(PaneSide::Left));
    }

    void activateTab()
    {
        WindowLayoutState state(workspaceWith({A, B, C}, {R}));
        QSignalSpy changed(&state, &WindowLayoutState::changed);
        state.setActiveTabIndex(PaneSide::Left, 2);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(activePath(state, PaneSide::Left), C);
        state.setActiveTabIndex(PaneSide::Left, 2); // the same: nothing
        state.setActiveTabIndex(PaneSide::Left, 3); // out of range: nothing
        state.setActiveTabIndex(PaneSide::Left, -1);
        QCOMPARE(changed.size(), 1);
    }

    void moveTabKeepsTheActiveTab()
    {
        WindowLayoutState state(workspaceWith({A, B, C}, {R}, 1));
        QSignalSpy changed(&state, &WindowLayoutState::changed);
        state.moveTab(PaneSide::Left, 0, 2);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({B, C, A}));
        QCOMPARE(activePath(state, PaneSide::Left), B);
        state.moveTab(PaneSide::Left, 0, 99); // clamped to the end
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({C, A, B}));
        QCOMPARE(activePath(state, PaneSide::Left), B);
        QCOMPARE(changed.size(), 2);
        state.moveTab(PaneSide::Left, 2, 2); // no move
        state.moveTab(PaneSide::Left, 7, 0); // out of range
        QCOMPARE(changed.size(), 2);
    }

    void reopenComesBackAtItsPlaceWithItsHistory()
    {
        WindowLayoutState state(workspaceWith({A, B, C}, {R}, 1));
        state.navigateActiveTab(PaneSide::Left, FolderTarget{QStringLiteral("/b/1")});
        state.navigateActiveTab(PaneSide::Left, FolderTarget{QStringLiteral("/b/2")});
        ViewState view = state.activeTab(PaneSide::Left)->view();
        view.sort = SortState{QStringLiteral("size"), SortDirection::Descending};
        state.setActiveTabView(PaneSide::Left, view);
        const QUuid id = state.activeTab(PaneSide::Left)->id();

        state.closeTab(PaneSide::Left, 1);
        QVERIFY(state.canReopenClosedTab(PaneSide::Left));
        state.setActiveTabIndex(PaneSide::Left, 0);

        QSignalSpy changed(&state, &WindowLayoutState::changed);
        QVERIFY(state.reopenClosedTab(PaneSide::Left));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({A, QStringLiteral("/b/2"), C}));
        QCOMPARE(state.activeTabIndex(PaneSide::Left), 1);
        const Tab &tab = *state.activeTab(PaneSide::Left);
        QCOMPARE(tab.id(), id);
        QCOMPARE(tab.history().backCount(), 2);
        QCOMPARE(tab.view().sort.column, QStringLiteral("size"));
        QVERIFY(state.goBackInActiveTab(PaneSide::Left));
        QCOMPARE(activePath(state, PaneSide::Left), QStringLiteral("/b/1"));

        // Nothing left to reopen: nothing happens.
        QVERIFY(!state.canReopenClosedTab(PaneSide::Left));
        changed.clear();
        QVERIFY(!state.reopenClosedTab(PaneSide::Left));
        QCOMPARE(changed.size(), 0);
    }

    void reopenAtTheEndWhenTheRowIsShorter()
    {
        WindowLayoutState state(workspaceWith({A, B, C}, {R}, 2));
        state.closeTab(PaneSide::Left, 2); // C at 2
        state.closeTab(PaneSide::Left, 1); // B at 1
        state.closeTab(PaneSide::Left, 0); // the last one: stays
        QVERIFY(state.reopenClosedTab(PaneSide::Left));
        QVERIFY(state.reopenClosedTab(PaneSide::Left));
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({A, B, C}));
    }

    void reopenStackOrderAndLimit()
    {
        WindowLayoutState state(workspaceWith({A}, {R}));
        const int opened = WindowLayoutState::kClosedTabLimit + 5;
        for (int i = 0; i < opened; ++i)
            state.openInNewTab(PaneSide::Left, FolderTarget{QStringLiteral("/t%1").arg(i)}, true);
        // Close them from the last one: /t24 first ... /t0 last.
        for (int i = opened; i >= 1; --i)
            state.closeTab(PaneSide::Left, i);
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({A}));
        QCOMPARE(static_cast<int>(state.pane(PaneSide::Left).closedTabs.size()),
                 WindowLayoutState::kClosedTabLimit);

        // Newest closed first; the 5 closed first (/t24 ... /t20) are dropped.
        for (int i = 0; i < WindowLayoutState::kClosedTabLimit; ++i) {
            QVERIFY(state.reopenClosedTab(PaneSide::Left));
            QCOMPARE(activePath(state, PaneSide::Left), QStringLiteral("/t%1").arg(i));
        }
        QVERIFY(!state.reopenClosedTab(PaneSide::Left));
        QCOMPARE(state.tabs(PaneSide::Left).size(),
                 std::size_t(WindowLayoutState::kClosedTabLimit + 1));
        // The stack is per pane.
        QVERIFY(!state.canReopenClosedTab(PaneSide::Right));
    }

    void closeOtherTabs()
    {
        WindowLayoutState state(workspaceWith({A, B, C}, {R}));
        QSignalSpy changed(&state, &WindowLayoutState::changed);
        state.closeOtherTabs(PaneSide::Left, 1);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({B}));
        QCOMPARE(activePath(state, PaneSide::Left), B);
        QVERIFY(state.reopenClosedTab(PaneSide::Left));
        QVERIFY(state.reopenClosedTab(PaneSide::Left));
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({A, B, C}));
    }

    void duplicateToOtherPaneIsAnIndependentCopy()
    {
        WindowLayoutState state(workspaceWith({A, B}, {R, QStringLiteral("/s")}));
        state.navigateActiveTab(PaneSide::Left, FolderTarget{QStringLiteral("/a/1")});
        ViewState view = state.activeTab(PaneSide::Left)->view();
        view.mode = ViewMode::Icons;
        view.focusedName = QStringLiteral("x");
        state.setActiveTabView(PaneSide::Left, view);
        const QUuid original = state.activeTab(PaneSide::Left)->id();

        QSignalSpy changed(&state, &WindowLayoutState::changed);
        state.duplicateToOtherPane(PaneSide::Left, 0);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(state.activePane(), PaneSide::Right);
        QCOMPARE(pathsOf(state, PaneSide::Right),
                 QStringList({R, QStringLiteral("/a/1"), QStringLiteral("/s")}));
        QCOMPARE(state.activeTabIndex(PaneSide::Right), 1);
        const Tab &copy = *state.activeTab(PaneSide::Right);
        QVERIFY(copy.id() != original);
        QCOMPARE(copy.view(), view);
        QCOMPARE(copy.history().backCount(), 1);
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({A + QStringLiteral("/1"), B}));

        // Independent: navigating one does not move the other.
        state.navigateActiveTab(PaneSide::Right, FolderTarget{QStringLiteral("/elsewhere")});
        QCOMPARE(activePath(state, PaneSide::Left), QStringLiteral("/a/1"));
        state.goBackInActiveTab(PaneSide::Left);
        QCOMPARE(activePath(state, PaneSide::Left), A);
        QCOMPARE(activePath(state, PaneSide::Right), QStringLiteral("/elsewhere"));
    }

    void duplicateIntoAPaneWithOneTab()
    {
        WindowLayoutState state(workspaceWith({A, B, C}, {R}));
        state.duplicateToOtherPane(PaneSide::Left, 2);
        QCOMPARE(pathsOf(state, PaneSide::Right), QStringList({R, C}));
        QCOMPARE(activePath(state, PaneSide::Right), C);
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({A, B, C}));
    }

    void openInNewTabActiveAndInactive()
    {
        WindowLayoutState state(workspaceWith({A, B}, {R}));
        QSignalSpy changed(&state, &WindowLayoutState::changed);

        // Ctrl+click, middle click: behind, the active tab stays.
        QVERIFY(state.openInNewTab(PaneSide::Left, FolderTarget{QStringLiteral("/n1")}, false));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(pathsOf(state, PaneSide::Left), QStringList({A, QStringLiteral("/n1"), B}));
        QCOMPARE(activePath(state, PaneSide::Left), A);

        // The same folder again: always a new tab.
        QVERIFY(state.openInNewTab(PaneSide::Left, FolderTarget{QStringLiteral("/n1")}, false));
        QCOMPARE(pathsOf(state, PaneSide::Left),
                 QStringList({A, QStringLiteral("/n1"), QStringLiteral("/n1"), B}));

        // Ctrl+Shift+click: in front.
        QVERIFY(state.openInNewTab(PaneSide::Left, FolderTarget{QStringLiteral("/n2")}, true));
        QCOMPARE(activePath(state, PaneSide::Left), QStringLiteral("/n2"));
        QCOMPARE(state.activeTabIndex(PaneSide::Left), 1);
        QCOMPARE(changed.size(), 3);

        // A file is not shown in a tab.
        QVERIFY(!state.openInNewTab(PaneSide::Left, FileTarget{QStringLiteral("/f.txt")}, true));
        QCOMPARE(changed.size(), 3);
    }

    void swapPanesTakesTheClosedTabsAlong()
    {
        WindowLayoutState state(workspaceWith({A, B}, {R}));
        state.closeTab(PaneSide::Left, 1);
        state.swapPanes();
        QVERIFY(state.canReopenClosedTab(PaneSide::Right));
        QVERIFY(!state.canReopenClosedTab(PaneSide::Left));
    }

    // --- PaneList: the place of each tab ---------------------------------------------------

    void viewStateAndFocusAreRestoredOnSwitch()
    {
        QTemporaryDir dir;
        const QString one = dir.filePath(QStringLiteral("one"));
        const QString two = dir.filePath(QStringLiteral("two"));
        QVERIFY(QDir().mkpath(one));
        QVERIFY(QDir().mkpath(two));
        for (const char *name : {"a.txt", "b.txt", "c.txt"})
            QVERIFY(writeFile(one + QLatin1Char('/') + QLatin1String(name)));
        for (const char *name : {"x.txt", "y.txt"})
            QVERIFY(writeFile(two + QLatin1Char('/') + QLatin1String(name)));

        Watchers watchers;
        WindowLayoutState state(workspaceWith({one, two}, {dir.path()}));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        list.setWatcherFactory(watchers.factory());
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);

        // Tab 1: sorted by name descending, "b.txt" focused, scrolled.
        list.sortBy(FileListColumn::Name); // name is the default: reversed
        QCOMPARE(list.model()->sortState().direction, SortDirection::Descending);
        QVERIFY(list.model()->focusItemNamed(QStringLiteral("b.txt"), Qt::CaseInsensitive));
        list.setScrollOffset(17);

        // Tab 2: its own (default) view.
        QSignalSpy view(&list, &PaneList::viewChanged);
        state.setActiveTabIndex(PaneSide::Left, 1);
        QCOMPARE(view.size(), 1);
        QCOMPARE(list.model()->sortState().direction, SortDirection::Ascending);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(list.model()->rowCount(), 2);
        QVERIFY(list.model()->focusItemNamed(QStringLiteral("y.txt"), Qt::CaseInsensitive));
        list.setScrollOffset(3);

        // Back to tab 1: its rows at once (kept), its sort, its focus and scroll.
        QSignalSpy status(&list, &PaneList::statusChanged);
        state.setActiveTabIndex(PaneSide::Left, 0);
        QCOMPARE(list.status(), PaneList::Status::Ready); // no "Reading"
        QCOMPARE(list.model()->rowCount(), 3);
        QCOMPARE(list.model()->sortState().direction, SortDirection::Descending);
        QCOMPARE(focusedName(*list.model()), QStringLiteral("b.txt"));
        QCOMPARE(list.takeScrollToRestore(), std::optional<int>(17));
        QCOMPARE(list.takeScrollToRestore(), std::nullopt); // once
        QCOMPARE(status.size(), 1);
        QCOMPARE(list.model()->itemAt(0).name, QStringLiteral("c.txt"));

        // The background re-read finds nothing new: nothing more is notified.
        QTRY_VERIFY(!list.isReading());
        QCOMPARE(status.size(), 1);

        // And tab 2 again.
        state.setActiveTabIndex(PaneSide::Left, 1);
        QCOMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(focusedName(*list.model()), QStringLiteral("y.txt"));
        QCOMPARE(list.takeScrollToRestore(), std::optional<int>(3));
        QCOMPARE(state.activeTab(PaneSide::Left)->view().focusedName, QStringLiteral("y.txt"));
        QCOMPARE(state.tabs(PaneSide::Left)[0].view().focusedName, QStringLiteral("b.txt"));
        QCOMPARE(state.tabs(PaneSide::Left)[0].view().scrollOffset, 17);
    }

    void aKeptListingIsUpdatedByDifference()
    {
        QTemporaryDir dir;
        const QString one = dir.filePath(QStringLiteral("one"));
        const QString two = dir.filePath(QStringLiteral("two"));
        QVERIFY(QDir().mkpath(one));
        QVERIFY(QDir().mkpath(two));
        QVERIFY(writeFile(one + QStringLiteral("/a.txt")));

        Watchers watchers;
        WindowLayoutState state(workspaceWith({one, two}, {dir.path()}));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        list.setWatcherFactory(watchers.factory());
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        state.setActiveTabIndex(PaneSide::Left, 1);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);

        // Changed while its tab was not active (not watched).
        QVERIFY(writeFile(one + QStringLiteral("/b.txt")));
        QSignalSpy resets(list.model(), &QAbstractItemModel::modelReset);
        QSignalSpy inserted(list.model(), &QAbstractItemModel::rowsInserted);
        state.setActiveTabIndex(PaneSide::Left, 0);
        QCOMPARE(list.model()->rowCount(), 1); // the kept rows at once
        QTRY_COMPARE(list.model()->rowCount(), 2); // then merged
        QCOMPARE(inserted.size(), 1);
        const qsizetype resetsAfterSwitch = resets.size();
        QTRY_VERIFY(!list.isReading());
        QCOMPARE(resets.size(), resetsAfterSwitch);
    }

    void reopenedTabShowsItsFocusedItem()
    {
        QTemporaryDir dir;
        const QString one = dir.filePath(QStringLiteral("one"));
        QVERIFY(QDir().mkpath(one));
        for (const char *name : {"a.txt", "b.txt", "c.txt"})
            QVERIFY(writeFile(one + QLatin1Char('/') + QLatin1String(name)));

        Watchers watchers;
        WindowLayoutState state(workspaceWith({dir.path(), one}, {dir.path()}, 1));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        list.setWatcherFactory(watchers.factory());
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QVERIFY(list.model()->focusItemNamed(QStringLiteral("c.txt"), Qt::CaseInsensitive));

        state.closeTab(PaneSide::Left, 1);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QVERIFY(state.reopenClosedTab(PaneSide::Left));
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(list.folderPath(), one);
        QCOMPARE(focusedName(*list.model()), QStringLiteral("c.txt"));

        // A duplicate in the other pane focuses the same item after its own read.
        PaneList right(state, PaneSide::Right, settings, registry);
        right.setWatcherFactory(watchers.factory());
        state.duplicateToOtherPane(PaneSide::Left, 1);
        QTRY_COMPARE(right.status(), PaneList::Status::Ready);
        QCOMPARE(right.folderPath(), one);
        QCOMPARE(focusedName(*right.model()), QStringLiteral("c.txt"));
    }

    void keptListingsAreLimited()
    {
        QTemporaryDir dir;
        Workspace workspace = workspaceWith({dir.path()}, {dir.path()});
        WindowLayoutState state(std::move(workspace));
        for (int i = 0; i < PaneList::kKeptListings + 3; ++i)
            state.openInNewTab(PaneSide::Left, FolderTarget{dir.path()}, false);
        Watchers watchers;
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        list.setWatcherFactory(watchers.factory());
        for (int i = 0; i < static_cast<int>(state.tabs(PaneSide::Left).size()); ++i) {
            state.setActiveTabIndex(PaneSide::Left, i);
            QTRY_VERIFY(list.status() == PaneList::Status::Ready && !list.isReading());
        }
        QCOMPARE(list.keptListingCount(), PaneList::kKeptListings);
    }

    // --- Titles and the "All tabs" list -------------------------------------------------

    void titles()
    {
        QCOMPARE(tabTitle(Tab(FolderTarget{QStringLiteral("C:/")})), QStringLiteral("C:"));
        QCOMPARE(tabTitle(Tab(FolderTarget{QStringLiteral("C:/Users/Ann")})), QStringLiteral("Ann"));
        QCOMPARE(tabTitle(Tab(FolderTarget{QStringLiteral("/")})), QDir::toNativeSeparators(QStringLiteral("/")));
        QCOMPARE(tabTitle(Tab(FolderTarget{QStringLiteral("/home/ann/")})), QStringLiteral("ann"));
        QVERIFY(tabTitle(Tab(SearchTarget{QStringLiteral("/"), QStringLiteral("*")})).isEmpty());
        QCOMPARE(tabDisplayPath(Tab(FolderTarget{QStringLiteral("/home/ann")})),
                 QDir::toNativeSeparators(QStringLiteral("/home/ann")));
    }

    void allTabsListFiltersAndSelects()
    {
        Workspace workspace = workspaceWith({QStringLiteral("/data/Звіти"), QStringLiteral("/data/photos"),
                                             QStringLiteral("/home/ann/reports")},
                                            {R}, 1);
        WindowLayoutState state(std::move(workspace));
        TabListModel list(state, PaneSide::Left);
        QCOMPARE(list.rowCount(), 3);
        QVERIFY(!list.showsSearchField());
        QCOMPARE(list.selectedRow(), 1); // the active tab
        QVERIFY(list.index(1).data(TabListModel::IsActiveRole).toBool());
        QCOMPARE(list.index(0).data().toString(), QStringLiteral("Звіти"));

        QSignalSpy selection(&list, &TabListModel::selectionChanged);
        list.setFilter(QStringLiteral("REP"));
        QCOMPARE(list.rowCount(), 1);
        QCOMPARE(list.tabIndexAt(0), 2);
        QCOMPARE(list.selectedRow(), 0);
        QCOMPARE(selection.size(), 1);

        // NFC and case folding: a decomposed "З" + "в" ... still matches.
        list.setFilter(QStringLiteral("звіти").normalized(QString::NormalizationForm_D));
        QCOMPARE(list.rowCount(), 1);
        QCOMPARE(list.tabIndexAt(0), 0);

        list.setFilter(QStringLiteral("data")); // the path does not count
        QCOMPARE(list.rowCount(), 0);
        list.setFilter(QStringLiteral("o"));
        QCOMPARE(list.rowCount(), 2);
        list.moveSelection(5);
        QCOMPARE(list.selectedRow(), 1);
        list.moveSelection(-5);
        QCOMPARE(list.selectedRow(), 0);
        list.setFilter(QStringLiteral("nothing"));
        QCOMPARE(list.rowCount(), 0);
        QCOMPARE(list.selectedRow(), -1);
        QCOMPARE(list.tabIndexAt(0), -1);

        list.setFilter({});
        QCOMPARE(list.selectedRow(), 1); // the active tab again

        for (int i = 0; i < 10; ++i)
            state.openInNewTab(PaneSide::Left, FolderTarget{QStringLiteral("/t%1").arg(i)}, false);
        QVERIFY(TabListModel(state, PaneSide::Left).showsSearchField());
    }

    // --- The watcher and the tree follow the active tab --------------------------------

    void watcherAndTreeFollowTheActiveTabOnce()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        const QString one = root + QStringLiteral("/one");
        const QString two = root + QStringLiteral("/two");
        QVERIFY(QDir().mkpath(one));
        QVERIFY(QDir().mkpath(two));

        Watchers watchers;
        WindowLayoutState state(workspaceWith({one, two}, {root}));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        list.setWatcherFactory(watchers.factory());
        const auto roots = [root] {
            return QList<TreeRoot>{TreeRoot{TreeRootKind::Volume, QDir::cleanPath(root),
                                            QStringLiteral("T")}};
        };
        PaneTree tree(state, PaneSide::Left, settings, registry, roots);
        tree.setVisible(true);
        QTRY_VERIFY(tree.hasRoots() && tree.model()->isIdle());
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(tree.model()->selectedPath(), QDir::cleanPath(one));

        watchers.created.clear();
        QSignalSpy selection(tree.model(), &FolderTreeModel::selectionChanged);
        QSignalSpy changed(&state, &WindowLayoutState::changed);
        state.setActiveTabIndex(PaneSide::Left, 1);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(watchers.created, QStringList({QDir::cleanPath(two)}));
        QTRY_VERIFY(tree.model()->isIdle());
        QCOMPARE(tree.model()->selectedPath(), QDir::cleanPath(two));
        QCOMPARE(selection.size(), 1);

        // A new tab behind: nothing follows it.
        watchers.created.clear();
        selection.clear();
        state.openInNewTab(PaneSide::Left, FolderTarget{one}, false);
        QVERIFY(watchers.created.isEmpty());
        QCOMPARE(selection.size(), 0);
        QCOMPARE(list.folderPath(), two);
    }
};

QTEST_GUILESS_MAIN(TestTabs)
#include "tst_tabs.moc"
