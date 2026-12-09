// Task 015: refresh by difference, watching, vanished-folder recovery.

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QPromise>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <atomic>
#include <memory>
#include <vector>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/list/folder_refresh.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/platform/folder_watcher.h"
#include "duo/core/tree/folder_tree_model.h"
#include "test_support.h"

using namespace duo::core;
using duo::core::platform::FolderWatcher;

namespace {

const QDateTime kT1(QDate(2024, 1, 1), QTime(10, 0), QTimeZone::UTC);

FolderItem file(const QString &name, qint64 size = 0)
{
    FolderItem item;
    item.name = name;
    item.size = size;
    item.lastModifiedUtc = kT1;
    return item;
}

QStringList namesOf(const FileListModel &model)
{
    QStringList names;
    for (int row = 0; row < model.rowCount(); ++row)
        names << model.itemAt(row).name;
    return names;
}

QString focusedName(const FileListModel &model)
{
    const int row = model.focusedRow();
    return row < 0 ? QString() : model.itemAt(row).name;
}

bool writeFile(const QString &path, const QByteArray &data = {})
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

Workspace workspaceWith(const QString &leftPath, const QString &rightPath)
{
    const auto pane = [](const QString &path) {
        TabSet set;
        set.tabs.emplace_back(FolderTarget{path});
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane(leftPath);
    workspace.right = pane(rightPath);
    return workspace;
}

// A watcher the test drives: it only emits what the test tells it to.
class FakeWatcher final : public FolderWatcher
{
public:
    FakeWatcher(QString path, std::vector<FakeWatcher *> &alive)
        : m_path(std::move(path)), m_alive(alive)
    {
        m_alive.push_back(this);
    }
    ~FakeWatcher() override { std::erase(m_alive, this); }
    bool isWatching() const override { return true; }
    const QString &path() const { return m_path; }
    void change() { emit changed(); }
    void rename(const QString &from, const QString &to) { emit renamed(from, to); }
    void fail() { emit failed(); }

private:
    QString m_path;
    std::vector<FakeWatcher *> &m_alive;
};

// Makes FakeWatchers and remembers them.
struct FakeWatchers
{
    std::vector<FakeWatcher *> alive;
    QStringList created;

    platform::FolderWatcherFactory factory()
    {
        return [this](const QString &path) {
            created << path;
            return std::make_unique<FakeWatcher>(path, alive);
        };
    }
    FakeWatcher *on(const QString &path) const
    {
        for (FakeWatcher *watcher : alive) {
            if (QDir::cleanPath(watcher->path()) == QDir::cleanPath(path))
                return watcher;
        }
        return nullptr;
    }
};

// Counts the model's change signals of every kind.
struct ModelSignals
{
    explicit ModelSignals(const QAbstractItemModel *model)
        : resets(model, &QAbstractItemModel::modelReset)
        , inserted(model, &QAbstractItemModel::rowsInserted)
        , removed(model, &QAbstractItemModel::rowsRemoved)
        , data(model, &QAbstractItemModel::dataChanged)
        , layout(model, &QAbstractItemModel::layoutChanged)
    {
    }
    qsizetype total() const
    {
        return resets.size() + inserted.size() + removed.size() + data.size() + layout.size();
    }
    QSignalSpy resets;
    QSignalSpy inserted;
    QSignalSpy removed;
    QSignalSpy data;
    QSignalSpy layout;
};

// A folder source whose reads the test finishes (or not).
class ManualSource final : public FolderSource
{
public:
    ManualSource(Target target, std::vector<std::shared_ptr<QPromise<FolderReadResult>>> &log)
        : m_target(std::move(target)), m_log(log)
    {
    }
    const Target &target() const override { return m_target; }
    FolderCapabilities capabilities() const override { return {}; }
    QFuture<FolderReadResult> read() override
    {
        auto promise = std::make_shared<QPromise<FolderReadResult>>();
        promise->start();
        m_log.push_back(promise);
        return promise->future();
    }
    QFuture<FolderReadResult> refresh() override { return read(); }

private:
    Target m_target;
    std::vector<std::shared_ptr<QPromise<FolderReadResult>>> &m_log;
};

class ManualProvider final : public FolderSourceProvider
{
public:
    mutable std::vector<std::shared_ptr<QPromise<FolderReadResult>>> reads;

    bool canOpen(const Target &target) const override
    {
        return target.kind() == TargetKind::Folder;
    }
    std::unique_ptr<FolderSource> open(const Target &target) const override
    {
        return std::make_unique<ManualSource>(target, reads);
    }
    void finishLast(QList<FolderItem> items) const
    {
        reads.back()->addResult(FolderReadResult::items(std::move(items)));
        reads.back()->finish();
    }
};

// Everything one pane needs, on a real folder, with fake watchers.
struct Pane
{
    explicit Pane(const QString &path, const QString &other = {})
        : state(workspaceWith(path, other.isEmpty() ? path : other))
        , registry(FolderSourceRegistry::withBuiltInProviders())
    {
        list = std::make_unique<PaneList>(state, PaneSide::Left, settings, registry);
        list->setWatcherFactory(watchers.factory());
    }
    FakeWatcher *watcher() const { return watchers.on(list->folderPath()); }

    FakeWatchers watchers; // first: the list's watchers are deleted before it
    WindowLayoutState state;
    ListSettings settings;
    FolderSourceRegistry registry;
    std::unique_ptr<PaneList> list;
};

} // namespace

class TestRefresh : public QObject
{
    Q_OBJECT

private slots:
    // --- FileListModel::applyRefresh ---------------------------------------------------

    void addedRemovedAndChangedRowsKeepTheFocus()
    {
        const QLocale locale(QLocale::English);
        const QList<FolderItem> before{file("a"), file("b"), file("c"), file("d")};
        FileListModel model;
        model.setListing(prepareListing(before, locale));
        model.setFocusedRow(2); // "c"
        ModelSignals spies(&model);
        QSignalSpy refreshed(&model, &FileListModel::refreshed);

        const QList<FolderItem> after{file("a"), file("bb"), file("c", 5), file("e")};
        model.applyRefresh(prepareListing(after, locale), diffListings(before, after));

        QCOMPARE(namesOf(model), QStringList({"a", "bb", "c", "e"}));
        QCOMPARE(focusedName(model), QStringLiteral("c"));
        QCOMPARE(spies.resets.size(), 0);
        QCOMPARE(spies.layout.size(), 0);
        QVERIFY(spies.removed.size() >= 1);
        QVERIFY(spies.inserted.size() >= 1);
        QCOMPARE(spies.data.size(), 1); // "c": its size
        QCOMPARE(model.itemAt(2).size, std::optional<qint64>(5));
        QCOMPARE(refreshed.size(), 1);
    }

    void persistentIndexesFollowTheirItems()
    {
        const QLocale locale(QLocale::English);
        const QList<FolderItem> before{file("b"), file("d"), file("f")};
        FileListModel model;
        model.setListing(prepareListing(before, locale));
        const QPersistentModelIndex d(model.index(1, 0));
        const QList<FolderItem> after{file("a"), file("b"), file("c"), file("d"), file("f")};
        model.applyRefresh(prepareListing(after, locale), diffListings(before, after));
        QCOMPARE(d.row(), 3);
        QCOMPARE(d.data(FileListModel::FullNameRole).toString(), QStringLiteral("d"));
    }

    void reorderedRowsAreOneLayoutChangeAndKeepTheFocus()
    {
        const QLocale locale(QLocale::English);
        const QList<FolderItem> before{file("a", 1), file("b", 2), file("c", 3)};
        FileListModel model;
        model.setSort(SortState{QStringLiteral("size"), SortDirection::Ascending});
        model.setListing(prepareListing(before, locale));
        model.setFocusedRow(0); // "a"
        const QPersistentModelIndex a(model.index(0, 0));
        ModelSignals spies(&model);

        const QList<FolderItem> after{file("a", 10), file("b", 2), file("c", 3)};
        model.applyRefresh(prepareListing(after, locale), diffListings(before, after));

        QCOMPARE(namesOf(model), QStringList({"b", "c", "a"})); // the sort stays
        QCOMPARE(focusedName(model), QStringLiteral("a"));
        QCOMPARE(a.row(), 2);
        QCOMPARE(spies.layout.size(), 1);
        QCOMPARE(spies.resets.size(), 0);
    }

    void reportedRenameKeepsTheFocus()
    {
        const QLocale locale(QLocale::English);
        const QList<FolderItem> before{file("a"), file("m"), file("z")};
        FileListModel model;
        model.setListing(prepareListing(before, locale));
        model.setFocusedRow(1); // "m"
        ModelSignals spies(&model);

        const QList<FolderItem> after{file("a"), file("y"), file("z")};
        model.applyRefresh(prepareListing(after, locale),
                           diffListings(before, after, {{QStringLiteral("m"), QStringLiteral("y")}}));
        QCOMPARE(focusedName(model), QStringLiteral("y"));
        QCOMPARE(spies.resets.size(), 0);

        // Without a reported rename it is a removal and an addition: the focus moves on to
        // the next remaining item.
        const QList<FolderItem> third{file("a"), file("b"), file("z")};
        model.applyRefresh(prepareListing(third, locale), diffListings(after, third));
        QCOMPARE(namesOf(model), QStringList({"a", "b", "z"}));
        QCOMPARE(focusedName(model), QStringLiteral("z"));
    }

    void removedFocusMovesToTheNextOrPreviousItem()
    {
        const QLocale locale(QLocale::English);
        const QList<FolderItem> before{file("a"), file("b"), file("c")};
        FileListModel model;
        model.setListing(prepareListing(before, locale));
        model.setFocusedRow(2); // "c", the last
        const QList<FolderItem> after{file("a"), file("b")};
        model.applyRefresh(prepareListing(after, locale), diffListings(before, after));
        QCOMPARE(focusedName(model), QStringLiteral("b"));
    }

    void noChangeMeansNoSignal()
    {
        const QLocale locale(QLocale::English);
        const QList<FolderItem> items{file("a"), file("b")};
        FileListModel model;
        model.setListing(prepareListing(items, locale));
        ModelSignals spies(&model);
        QSignalSpy refreshed(&model, &FileListModel::refreshed);
        const ListingDiff diff = diffListings(items, items);
        QVERIFY(!diff.anyChange);
        model.applyRefresh(prepareListing(items, locale), diff);
        QCOMPARE(spies.total(), 0);
        QCOMPARE(refreshed.size(), 0);
    }

    void manyScatteredChangesAreOneLayoutChange()
    {
        const QLocale locale(QLocale::English);
        QList<FolderItem> before;
        QList<FolderItem> after;
        for (int i = 0; i < 1000; ++i) {
            const QString name = QStringLiteral("f%1").arg(i, 4, 10, QLatin1Char('0'));
            before << file(name);
            if (i % 10 != 0) // every tenth removed: 100 separate runs
                after << file(name);
        }
        FileListModel model;
        model.setListing(prepareListing(before, locale));
        model.setFocusedRow(55);
        ModelSignals spies(&model);
        model.applyRefresh(prepareListing(after, locale), diffListings(before, after));
        QCOMPARE(model.rowCount(), 900);
        QCOMPARE(spies.layout.size(), 1);
        QCOMPARE(spies.removed.size(), 0);
        QCOMPARE(focusedName(model), QStringLiteral("f0055"));
    }

    // --- Vanished-folder plan -------------------------------------------------------------

    void vanishedFolderPlan()
    {
        const auto existing = [](const QStringList &folders) {
            VolumeChecks checks;
            checks.isVolumeReady = [](const QString &) { return true; };
            checks.isFolder = [folders](const QString &path) { return folders.contains(path); };
            return checks;
        };
        VanishedFolderPlan plan =
            planForVanishedFolder(QStringLiteral("/v/a/b/c"), QStringLiteral("/v/"),
                                  existing({QStringLiteral("/v/a"), QStringLiteral("/v")}));
        QVERIFY(!plan.volumeUnavailable);
        QCOMPARE(plan.openPath, QStringLiteral("/v/a"));

        VolumeChecks gone = existing({QStringLiteral("/v")});
        gone.isVolumeReady = [](const QString &) { return false; };
        plan = planForVanishedFolder(QStringLiteral("/v/a"), QStringLiteral("/v/"), gone);
        QVERIFY(plan.volumeUnavailable);
        QVERIFY(plan.openPath.isEmpty());

        // No parent at all (a drive letter that is gone, the volume root unknown).
        plan = planForVanishedFolder(QStringLiteral("X:/a"), QString(), existing({}));
        QVERIFY(plan.volumeUnavailable);
    }

    // --- PaneList ---------------------------------------------------------------------------

    void hintsUpdateTheListByDifference()
    {
        QTemporaryDir dir;
        for (const char *name : {"a.txt", "b.txt", "c.txt", "d.txt"})
            QVERIFY(writeFile(dir.filePath(QLatin1String(name))));
        Pane pane(dir.path());
        PaneList &list = *pane.list;
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QVERIFY(pane.watcher());
        list.model()->setFocusedRow(2); // c.txt
        ModelSignals spies(list.model());

        // Added.
        QVERIFY(writeFile(dir.filePath(QStringLiteral("e.txt"))));
        pane.watcher()->change();
        QTRY_COMPARE(list.model()->rowCount(), 5);
        QCOMPARE(focusedName(*list.model()), QStringLiteral("c.txt"));
        // Removed.
        QVERIFY(QFile::remove(dir.filePath(QStringLiteral("a.txt"))));
        pane.watcher()->change();
        QTRY_COMPARE(list.model()->rowCount(), 4);
        QCOMPARE(focusedName(*list.model()), QStringLiteral("c.txt"));
        // Changed.
        QVERIFY(writeFile(dir.filePath(QStringLiteral("b.txt")), QByteArray(300, 'x')));
        pane.watcher()->change();
        QTRY_COMPARE(list.model()->itemAt(0).size, std::optional<qint64>(300));
        QCOMPARE(focusedName(*list.model()), QStringLiteral("c.txt"));
        // Renamed (reported by the OS): the selection goes with it.
        QVERIFY(QFile::rename(dir.filePath(QStringLiteral("c.txt")),
                              dir.filePath(QStringLiteral("z.txt"))));
        pane.watcher()->rename(QStringLiteral("c.txt"), QStringLiteral("z.txt"));
        pane.watcher()->change();
        QTRY_COMPARE(namesOf(*list.model()),
                     QStringList({"b.txt", "d.txt", "e.txt", "z.txt"}));
        QCOMPARE(focusedName(*list.model()), QStringLiteral("z.txt"));

        QCOMPARE(spies.resets.size(), 0);
    }

    void aBurstOfHintsGivesAtMostTwoReads()
    {
        QTemporaryDir dir;
        Pane pane(dir.path());
        PaneList &list = *pane.list;
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        const int readsBefore = list.readsStarted();

        // The files are written first, then the hints come as one burst. Written in between,
        // a slow disk (a CI runner: 7 s for 5000 files) stretches the "burst" past
        // kMaxHintDelayMs, and a steady stream is read every kMaxHintDelayMs on purpose
        // (aSteadyStreamOfHintsStillReads), so a third read would be right there (020-fix-8).
        constexpr int kFiles = 5000;
        for (int i = 0; i < kFiles; ++i)
            QVERIFY(writeFile(dir.filePath(QStringLiteral("f%1").arg(i))));
        QElapsedTimer burst;
        burst.start();
        for (int i = 0; i < kFiles; ++i) {
            pane.watcher()->change();
            if (i % 500 == 0)
                QCoreApplication::processEvents(); // hints come in several groups
        }
        const qint64 burstMs = burst.elapsed();
        QVERIFY2(burstMs < PaneList::kMaxHintDelayMs, qPrintable(QString::number(burstMs)));
        QTRY_COMPARE(list.model()->rowCount(), kFiles);
        // Quiet for a while: no read is left to come.
        QTest::qWait(3 * PaneList::kCoalesceMs);
        QVERIFY(!list.isReading());
        const int reads = list.readsStarted() - readsBefore;
        QVERIFY2(reads >= 1 && reads <= 2, qPrintable(QString::number(reads)));
        QCOMPARE(list.model()->rowCount(), kFiles);
    }

    void aSteadyStreamOfHintsStillReads()
    {
        QTemporaryDir dir;
        Pane pane(dir.path());
        PaneList &list = *pane.list;
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        const int readsBefore = list.readsStarted();
        QElapsedTimer clock;
        clock.start();
        int i = 0;
        // A hint every 100 ms: never a quiet moment of kCoalesceMs.
        while (clock.elapsed() < PaneList::kMaxHintDelayMs + 1000) {
            QVERIFY(writeFile(dir.filePath(QStringLiteral("f%1").arg(i++))));
            pane.watcher()->change();
            QTest::qWait(100);
        }
        QVERIFY(list.readsStarted() > readsBefore);
    }

    void aWatcherFailureGivesAFullReadAndANewWatch()
    {
        QTemporaryDir dir;
        Pane pane(dir.path());
        PaneList &list = *pane.list;
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        const int readsBefore = list.readsStarted();
        const qsizetype createdBefore = pane.watchers.created.size();
        QVERIFY(writeFile(dir.filePath(QStringLiteral("new.txt"))));
        pane.watcher()->fail();
        QTRY_COMPARE(list.model()->rowCount(), 1);
        QCOMPARE(list.readsStarted() - readsBefore, 1);
        QCOMPARE(pane.watchers.created.size(), createdBefore + 1); // watched anew
        QCOMPARE(pane.watchers.alive.size(), std::size_t(1));
    }

    void manualRefreshWithoutChangesNotifiesNothing()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath(QStringLiteral("a.txt"))));
        Pane pane(dir.path());
        PaneList &list = *pane.list;
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        ModelSignals spies(list.model());
        QSignalSpy status(&list, &PaneList::statusChanged);
        QSignalSpy view(&list, &PaneList::viewChanged);
        const int readsBefore = list.readsStarted();
        list.refresh();
        QVERIFY(list.isReading());
        QTRY_VERIFY(!list.isReading());
        QCOMPARE(list.readsStarted() - readsBefore, 1);
        QCOMPARE(spies.total(), 0);
        QCOMPARE(status.size(), 0);
        QCOMPARE(view.size(), 0);

        // With a change: one notification.
        QVERIFY(writeFile(dir.filePath(QStringLiteral("b.txt"))));
        list.refresh();
        QTRY_COMPARE(list.model()->rowCount(), 2);
        QCOMPARE(status.size(), 1);
        QCOMPARE(spies.resets.size(), 0);
    }

    void stopKeepsTheOldList()
    {
        ManualProvider *provider = nullptr;
        FolderSourceRegistry registry;
        {
            auto owned = std::make_unique<ManualProvider>();
            provider = owned.get();
            registry.add(std::move(owned));
        }
        FakeWatchers watchers;
        WindowLayoutState state(workspaceWith(QStringLiteral("/x"), QStringLiteral("/y")));
        ListSettings settings;
        PaneList list(state, PaneSide::Left, settings, registry);
        list.setWatcherFactory(watchers.factory());
        provider->finishLast({file("a"), file("b")});
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        list.model()->setFocusedRow(1);

        ModelSignals spies(list.model());
        QSignalSpy canStop(&list, &PaneList::canStopChanged);
        list.refresh(); // never finishes on its own
        QVERIFY(list.isReading());
        QVERIFY(!list.canStop());
        QTRY_VERIFY(list.canStop()); // after kLongReadMs
        QCOMPARE(canStop.size(), 1);
        const auto running = provider->reads.back();
        list.stop();
        QVERIFY(running->isCanceled());
        QVERIFY(!list.isReading());
        QVERIFY(!list.canStop());
        QCOMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(namesOf(*list.model()), QStringList({"a", "b"}));
        QCOMPARE(focusedName(*list.model()), QStringLiteral("b"));
        QCOMPARE(spies.total(), 0);

        // Stopping a first read: Stopped, no rows; refresh() reads again.
        state.navigateActiveTab(PaneSide::Left, FolderTarget{QStringLiteral("/z")});
        QCOMPARE(list.status(), PaneList::Status::Reading);
        list.stop();
        QCOMPARE(list.status(), PaneList::Status::Stopped);
        QCOMPARE(list.model()->rowCount(), 0);
        list.refresh();
        QCOMPARE(list.status(), PaneList::Status::Reading);
        provider->finishLast({file("c")});
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(list.model()->rowCount(), 1);
    }

    void vanishedFolderOpensTheNearestParent()
    {
        QTemporaryDir dir;
        const QString a = dir.filePath(QStringLiteral("a"));
        const QString c = dir.filePath(QStringLiteral("a/b/c"));
        QVERIFY(QDir().mkpath(c));
        QVERIFY(writeFile(dir.filePath(QStringLiteral("a/x.txt"))));
        Pane pane(c);
        PaneList &list = *pane.list;
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        const qsizetype backBefore = pane.state.activeTab(PaneSide::Left)->history().backCount();
        QSignalSpy changed(&pane.state, &WindowLayoutState::changed);

        QVERIFY(QDir(dir.filePath(QStringLiteral("a/b"))).removeRecursively());
        pane.watcher()->fail(); // as the OS says when the watched folder is deleted
        QTRY_COMPARE(list.folderPath(), a);
        QCOMPARE(changed.size(), 1); // one move
        const Tab *tab = pane.state.activeTab(PaneSide::Left);
        QCOMPARE(tab->history().backCount(), backBefore + 1);
        QCOMPARE(tab->history().backTargets().front().as<FolderTarget>()->path, c);
        QVERIFY(list.vanishedNotice().has_value());
        QCOMPARE(list.vanishedNotice()->folderName, QStringLiteral("c"));
        QCOMPARE(list.vanishedNotice()->openedPath, a);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(focusedName(*list.model()), QStringLiteral("x.txt")); // b is gone: first row
        QVERIFY(pane.watchers.on(a)); // the watch moved along

        // The next navigation closes the message.
        QSignalSpy notice(&list, &PaneList::vanishedNoticeChanged);
        pane.state.navigateActiveTab(PaneSide::Left, FolderTarget{dir.path()});
        QVERIFY(!list.vanishedNotice().has_value());
        QCOMPARE(notice.size(), 1);
    }

    void vanishedFolderFocusesTheChildOnTheWayWhenItIsThere()
    {
        // a/b/c is shown; c is deleted and a file named "c" takes its place: b opens with
        // the file "c" focused.
        QTemporaryDir dir;
        const QString b = dir.filePath(QStringLiteral("a/b"));
        const QString c = dir.filePath(QStringLiteral("a/b/c"));
        QVERIFY(QDir().mkpath(c));
        QVERIFY(writeFile(dir.filePath(QStringLiteral("a/b/0.txt"))));
        Pane pane(c);
        PaneList &list = *pane.list;
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QVERIFY(QDir(c).removeRecursively());
        QVERIFY(writeFile(c));
        list.refresh();
        QTRY_COMPARE(list.folderPath(), b);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(focusedName(*list.model()), QStringLiteral("c"));
    }

    void vanishedNoticeClosesByItself()
    {
        QTemporaryDir dir;
        const QString c = dir.filePath(QStringLiteral("c"));
        QVERIFY(QDir().mkpath(c));
        Pane pane(c);
        PaneList &list = *pane.list;
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QVERIFY(QDir(c).removeRecursively());
        list.refresh();
        QTRY_VERIFY(list.vanishedNotice().has_value());
        QTRY_VERIFY_WITH_TIMEOUT(!list.vanishedNotice().has_value(), PaneList::kNoticeMs + 3000);
    }

    void unavailableVolumeDoesNotMoveAndRecovers()
    {
        QTemporaryDir dir;
        const QString shown = dir.filePath(QStringLiteral("shown"));
        QVERIFY(QDir().mkpath(shown));
        QVERIFY(writeFile(shown + QStringLiteral("/a.txt")));
        QVERIFY(writeFile(shown + QStringLiteral("/b.txt")));
        auto ready = std::make_shared<std::atomic_bool>(true);
        Pane pane(shown);
        PaneList &list = *pane.list;
        VolumeChecks checks = VolumeChecks::system();
        checks.isVolumeReady = [ready](const QString &) { return ready->load(); };
        list.setVolumeChecks(checks);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        list.model()->setFocusedRow(1); // b.txt
        const qsizetype backBefore = pane.state.activeTab(PaneSide::Left)->history().backCount();

        // The "drive" goes away: the folder cannot be read and its volume is not ready.
        ready->store(false);
        QVERIFY(QDir().rename(shown, dir.filePath(QStringLiteral("away"))));
        list.refresh();
        QTRY_VERIFY(list.waitingForVolume());
        QCOMPARE(list.status(), PaneList::Status::Unavailable);
        QCOMPARE(list.folderPath(), shown); // did not move
        QCOMPARE(pane.state.activeTab(PaneSide::Left)->history().backCount(), backBefore);
        QVERIFY(!list.vanishedNotice().has_value());
        QCOMPARE(list.model()->rowCount(), 2); // kept for when it comes back

        // Retries quietly.
        QSignalSpy status(&list, &PaneList::statusChanged);
        const int reads = list.readsStarted();
        QTRY_VERIFY_WITH_TIMEOUT(list.readsStarted() > reads, PaneList::kVolumeRetryMs + 3000);
        QTRY_VERIFY(!list.isReading());
        QVERIFY(list.waitingForVolume());
        QCOMPARE(status.size(), 0);

        // It comes back: read again, the focus is where it was.
        QVERIFY(QDir().rename(dir.filePath(QStringLiteral("away")), shown));
        ready->store(true);
        QTRY_COMPARE_WITH_TIMEOUT(list.status(), PaneList::Status::Ready,
                                  PaneList::kVolumeRetryMs + 3000);
        QVERIFY(!list.waitingForVolume());
        QCOMPARE(list.folderPath(), shown);
        QCOMPARE(list.model()->rowCount(), 2);
        QCOMPARE(focusedName(*list.model()), QStringLiteral("b.txt"));
    }

    void theWatchFollowsTheActiveTab()
    {
        QTemporaryDir dir;
        const QString one = dir.filePath(QStringLiteral("one"));
        const QString two = dir.filePath(QStringLiteral("two"));
        const QString three = dir.filePath(QStringLiteral("three"));
        for (const QString &path : {one, two, three})
            QVERIFY(QDir().mkpath(path));
        Workspace workspace = workspaceWith(one, dir.path());
        workspace.left.tabSets[0].tabs.emplace_back(FolderTarget{two});
        FakeWatchers watchers;
        WindowLayoutState state(std::move(workspace));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        list.setWatcherFactory(watchers.factory());
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(watchers.alive.size(), std::size_t(1));
        QVERIFY(watchers.on(one));

        state.setActiveTabIndex(PaneSide::Left, 1); // another tab
        QCOMPARE(watchers.alive.size(), std::size_t(1));
        QVERIFY(watchers.on(two));

        state.navigateActiveTab(PaneSide::Left, FolderTarget{three}); // a navigation
        QCOMPARE(watchers.alive.size(), std::size_t(1));
        QVERIFY(watchers.on(three));

        // A hint of a watcher that is gone does nothing: there is none.
        state.setActiveTabIndex(PaneSide::Left, 0);
        QVERIFY(watchers.on(one));
        QCOMPARE(watchers.alive.size(), std::size_t(1));
    }

    // --- Real watchers (Platform layer) ----------------------------------------------------

    void realWatcherReportsChanges()
    {
        QTemporaryDir dir;
        std::unique_ptr<FolderWatcher> watcher = platform::createFolderWatcher(dir.path());
        QVERIFY(watcher->isWatching());
        QSignalSpy changed(watcher.get(), &FolderWatcher::changed);
        QSignalSpy failed(watcher.get(), &FolderWatcher::failed);
        QVERIFY(writeFile(dir.filePath(QStringLiteral("new.txt"))));
        QTRY_VERIFY(changed.size() + failed.size() > 0);

        if (duo::tests::isWindows()) {
            // Windows names renames.
            QSignalSpy renamed(watcher.get(), &FolderWatcher::renamed);
            QVERIFY(QFile::rename(dir.filePath(QStringLiteral("new.txt")),
                                  dir.filePath(QStringLiteral("other.txt"))));
            QTRY_COMPARE(renamed.size(), 1);
            QCOMPARE(renamed[0][0].toString(), QStringLiteral("new.txt"));
            QCOMPARE(renamed[0][1].toString(), QStringLiteral("other.txt"));
        }
    }

    void realWatcherNoticesTheFolderItselfGoing()
    {
        QTemporaryDir dir;
        const QString shown = dir.filePath(QStringLiteral("shown"));
        QVERIFY(QDir().mkpath(shown));
        std::unique_ptr<FolderWatcher> watcher = platform::createFolderWatcher(shown);
        QVERIFY(watcher->isWatching());
        QSignalSpy changed(watcher.get(), &FolderWatcher::changed);
        QSignalSpy failed(watcher.get(), &FolderWatcher::failed);
        QVERIFY(QDir().rename(shown, dir.filePath(QStringLiteral("moved"))));
        QTRY_VERIFY(changed.size() + failed.size() > 0);
    }

    void listFollowsRealChangesAndAVanishedFolder()
    {
        QTemporaryDir dir;
        const QString shown = dir.filePath(QStringLiteral("shown"));
        QVERIFY(QDir().mkpath(shown));
        WindowLayoutState state(workspaceWith(shown, dir.path()));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QVERIFY(list.watcher() && list.watcher()->isWatching());

        QVERIFY(writeFile(shown + QStringLiteral("/a.txt")));
        QTRY_COMPARE(list.model()->rowCount(), 1);
        QVERIFY(QFile::remove(shown + QStringLiteral("/a.txt")));
        QTRY_COMPARE(list.model()->rowCount(), 0);

        QVERIFY(QDir(shown).removeRecursively());
        QTRY_COMPARE(list.folderPath(), QDir::cleanPath(dir.path()));
        QVERIFY(list.vanishedNotice().has_value());
    }

    // --- Tree ---------------------------------------------------------------------------------

    void treeNodesAreUpdatedByDifference()
    {
        QTemporaryDir dir;
        const QString root = QDir::cleanPath(dir.path());
        for (const char *path : {"a/a1", "b", "c"})
            QVERIFY(QDir(root).mkpath(QLatin1String(path)));
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        FolderTreeModel model(registry);
        FakeWatchers watchers;
        model.setWatcherFactory(watchers.factory());
        model.setRoots({TreeRoot{TreeRootKind::Volume, root, QStringLiteral("root")}});
        model.expandPath(root + QStringLiteral("/a"));
        QTRY_VERIFY(model.isIdle());
        QTRY_VERIFY(model.isExpanded(model.indexForPath(root + QStringLiteral("/a"))));
        QCOMPARE(model.watchedPaths(), QStringList({root, root + QStringLiteral("/a")}));
        model.select(model.indexForPath(root + QStringLiteral("/c")));
        const QPersistentModelIndex a(model.indexForPath(root + QStringLiteral("/a")));
        ModelSignals spies(&model);

        QVERIFY(QDir(root).mkpath(QStringLiteral("aa")));
        QVERIFY(QDir(root + QStringLiteral("/b")).removeRecursively());
        const int reads = model.readsStarted();
        watchers.on(root)->change();
        watchers.on(root)->change(); // coalesced
        QTRY_VERIFY(model.indexForPath(root + QStringLiteral("/aa")).isValid());
        QTRY_VERIFY(model.isIdle());
        QCOMPARE(model.readsStarted() - reads, 1);
        QVERIFY(!model.indexForPath(root + QStringLiteral("/b")).isValid());
        QVERIFY(a.isValid());
        QVERIFY(model.isExpanded(a)); // its branch stays
        QCOMPARE(model.selectedPath(), root + QStringLiteral("/c"));
        QCOMPARE(spies.resets.size(), 0);

        // A watched expanded child.
        QVERIFY(QDir(root).mkpath(QStringLiteral("a/a2")));
        watchers.on(root + QStringLiteral("/a"))->change();
        QTRY_VERIFY(model.indexForPath(root + QStringLiteral("/a/a2")).isValid());

        // Collapsing stops the watch.
        model.collapse(a);
        QCOMPARE(model.watchedPaths(), QStringList({root}));
    }

    void treeWatchesAtMostTheLimit()
    {
        QTemporaryDir dir;
        const QString root = QDir::cleanPath(dir.path());
        for (int i = 0; i < FolderTreeModel::kMaxWatches + 5; ++i)
            QVERIFY(QDir(root).mkpath(QStringLiteral("f%1/x").arg(i, 3, 10, QLatin1Char('0'))));
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        FolderTreeModel model(registry);
        FakeWatchers watchers;
        model.setWatcherFactory(watchers.factory());
        model.setRoots({TreeRoot{TreeRootKind::Volume, root, QStringLiteral("root")}});
        for (int i = 0; i < FolderTreeModel::kMaxWatches + 5; ++i)
            model.expandPath(root + QStringLiteral("/f%1").arg(i, 3, 10, QLatin1Char('0')));
        QTRY_VERIFY(model.isIdle());
        QCOMPARE(model.watchedPaths().size(), FolderTreeModel::kMaxWatches);
        QCOMPARE(watchers.alive.size(), std::size_t(FolderTreeModel::kMaxWatches));
    }
};

QTEST_GUILESS_MAIN(TestRefresh)
#include "tst_refresh.moc"
