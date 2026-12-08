// Task 018: the history journal (places visited in both panes) and its file (Core).

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <memory>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/history/history_journal.h"
#include "duo/core/history/history_store.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/navigation/pane_navigator.h"
#include "duo/core/state/saved_state.h"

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

QString native(const QString &path)
{
    return QDir::toNativeSeparators(QDir::cleanPath(path));
}

QStringList pathsOf(const HistoryJournal &journal)
{
    QStringList paths;
    for (const HistoryEntry &entry : journal.entries())
        paths << entry.displayPath;
    return paths;
}

QString topPath(const HistoryJournal &journal)
{
    return journal.entries().empty() ? QString() : journal.entries().front().displayPath;
}

TargetComparer comparerWith(Qt::CaseSensitivity sensitivity)
{
    return TargetComparer([sensitivity](const QString &) { return sensitivity; },
                          TargetComparer::LinkMode::Keep);
}

QJsonObject readJson(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

void writeText(const QString &path, const QByteArray &text)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(text);
}

// Two panes, as the app has them, recorded into one journal.
struct Panes
{
    explicit Panes(Workspace workspace)
        : state(std::move(workspace))
        , registry(FolderSourceRegistry::withBuiltInProviders())
    {
        left = std::make_unique<PaneList>(state, PaneSide::Left, settings, registry);
        right = std::make_unique<PaneList>(state, PaneSide::Right, settings, registry);
        journal.recordPlacesOf(*left);
        journal.recordPlacesOf(*right);
    }

    // Both panes show their folder, so both have recorded it. With the same folder in both
    // panes the journal has one entry after the first pane, and the second pane's visit still
    // notifies (the time changes): wait for both before counting notifications.
    bool bothShown() const
    {
        return left->status() == PaneList::Status::Ready
               && right->status() == PaneList::Status::Ready;
    }

    WindowLayoutState state;
    ListSettings settings;
    FolderSourceRegistry registry;
    HistoryJournal journal;
    std::unique_ptr<PaneList> left;
    std::unique_ptr<PaneList> right;
};

} // namespace

class TestHistory : public QObject
{
    Q_OBJECT

private slots:
    // --- Recording ---------------------------------------------------------------------------

    void theStartFoldersOfBothPanesAreRecorded()
    {
        QTemporaryDir dir;
        const QString a = dir.filePath(QStringLiteral("a"));
        const QString b = dir.filePath(QStringLiteral("b"));
        QVERIFY(QDir().mkpath(a) && QDir().mkpath(b));
        Panes panes(Workspace{QUuid::createUuid(), QStringLiteral("w"), paneWith({a}), paneWith({b})});
        QTRY_COMPARE(panes.journal.count(), 2);
        QVERIFY(pathsOf(panes.journal).contains(native(a)));
        QVERIFY(pathsOf(panes.journal).contains(native(b)));
    }

    void everyKindOfMoveAddsOrMovesUpOneEntry()
    {
        QTemporaryDir dir;
        const QString root = QDir::cleanPath(dir.path());
        const QString a = root + QStringLiteral("/a");
        const QString ab = a + QStringLiteral("/b");
        const QString c = root + QStringLiteral("/c");
        const QString d = root + QStringLiteral("/d");
        for (const QString &path : {ab, c, d})
            QVERIFY(QDir().mkpath(path));
        Panes panes(Workspace{QUuid::createUuid(), QStringLiteral("w"), paneWith({root}),
                              paneWith({root})});
        PaneNavigator navigator(panes.state, *panes.left);
        PaneNavigator rightNavigator(panes.state, *panes.right);
        QTRY_COMPARE(panes.left->status(), PaneList::Status::Ready);
        QTRY_COMPARE(panes.right->status(), PaneList::Status::Ready);
        QTRY_VERIFY(panes.bothShown());
        QTRY_COMPARE(panes.journal.count(), 1); // both panes show the same folder: one entry
        QSignalSpy changed(&panes.journal, &HistoryJournal::changed);

        // Each move: the place on top, one notification.
        int expected = 0;
        const auto moved = [&](const QString &path, int count) {
            ++expected;
            QTRY_COMPARE(topPath(panes.journal), native(path));
            QTRY_COMPARE(panes.left->status(), PaneList::Status::Ready);
            QCOMPARE(panes.journal.count(), count);
            QCOMPARE(changed.count(), expected);
        };
        navigator.openFolder(a); // list, tree, drop-downs: a folder in the current tab
        moved(a, 2);
        navigator.openFolder(ab);
        moved(ab, 3);
        navigator.goUp();
        moved(a, 3); // moved up, not added again
        navigator.goBack();
        moved(ab, 3);
        navigator.goForward();
        moved(a, 3);
        QCOMPARE(navigator.navigateToTypedPath(QDir::toNativeSeparators(c)), TypedPathResult::Folder);
        moved(c, 4);
        navigator.openSegment(static_cast<int>(navigator.segments().size()) - 2); // the parent
        moved(root, 4);
        rightNavigator.openFolder(d); // the other pane: the same journal
        ++expected;
        QTRY_COMPARE(topPath(panes.journal), native(d));
        QCOMPARE(panes.journal.count(), 5);
        QCOMPARE(changed.count(), expected);

        // A new tab in front is shown: recorded. A tab behind is not, until it is shown.
        QVERIFY(panes.state.openInNewTab(PaneSide::Left, FolderTarget{ab}, true));
        moved(ab, 5);
        QVERIFY(panes.state.openInNewTab(PaneSide::Left, FolderTarget{c}, false));
        QTest::qWait(300);
        QCOMPARE(topPath(panes.journal), native(ab));
        QCOMPARE(changed.count(), expected);
        panes.state.setActiveTabIndex(PaneSide::Left, panes.state.activeTabIndex(PaneSide::Left) + 1);
        moved(c, 5);

        // A refresh of the same place records nothing.
        panes.left->refresh();
        QTest::qWait(300);
        QCOMPARE(changed.count(), expected);
    }

    void aTypedPathThatDoesNotExistIsNotRecorded()
    {
        QTemporaryDir dir;
        Panes panes(Workspace{QUuid::createUuid(), QStringLiteral("w"), paneWith({dir.path()}),
                              paneWith({dir.path()})});
        PaneNavigator navigator(panes.state, *panes.left);
        QTRY_VERIFY(panes.bothShown());
        QTRY_COMPARE(panes.journal.count(), 1);
        QSignalSpy changed(&panes.journal, &HistoryJournal::changed);
        QCOMPARE(navigator.navigateToTypedPath(dir.filePath(QStringLiteral("nothing-here"))),
                 TypedPathResult::NotFound);
        QTest::qWait(300);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(panes.journal.count(), 1);
    }

    void aFolderThatCannotBeReadIsNotRecorded()
    {
        QTemporaryDir dir;
        Panes panes(Workspace{QUuid::createUuid(), QStringLiteral("w"), paneWith({dir.path()}),
                              paneWith({dir.path()})});
        QTRY_VERIFY(panes.bothShown());
        QTRY_COMPARE(panes.journal.count(), 1);
        // A move in the tab to a folder that is not there shows the reason only.
        panes.state.navigateActiveTab(PaneSide::Left,
                                      FolderTarget{dir.filePath(QStringLiteral("missing"))});
        QTRY_COMPARE(panes.left->status(), PaneList::Status::Unavailable);
        QTest::qWait(200);
        QCOMPARE(panes.journal.count(), 1);
    }

    void anUnavailableDriveIsNotRecordedUntilItIsBack()
    {
        QTemporaryDir dir;
        const QString drive = dir.filePath(QStringLiteral("drive"));
        const QString folder = QDir(drive).filePath(QStringLiteral("folder"));
        Panes panes(Workspace{QUuid::createUuid(), QStringLiteral("w"),
                              paneWith({dir.path(), folder}), paneWith({dir.path()})});
        QTRY_COMPARE(panes.left->status(), PaneList::Status::Ready);
        QTRY_VERIFY(panes.bothShown());
        QTRY_COMPARE(panes.journal.count(), 1);
        bool driveThere = false;
        panes.left->setVolumeChecks(VolumeChecks{[&](const QString &) { return driveThere; },
                                                 [&](const QString &) { return driveThere; }});
        panes.state.setActiveTabIndex(PaneSide::Left, 1);
        QTRY_VERIFY(panes.left->waitingForVolume());
        QTest::qWait(200);
        QCOMPARE(panes.journal.count(), 1);

        QVERIFY(QDir().mkpath(folder));
        driveThere = true;
        QTRY_COMPARE_WITH_TIMEOUT(topPath(panes.journal), native(folder),
                                  PaneList::kVolumeRetryMs * 3);
        QCOMPARE(panes.journal.count(), 2);
    }

    void aVanishedFolderRecordsItsParent()
    {
        QTemporaryDir dir;
        const QString gone = dir.filePath(QStringLiteral("gone/deeper"));
        Panes panes(Workspace{QUuid::createUuid(), QStringLiteral("w"), paneWith({gone}),
                              paneWith({dir.path()})});
        QTRY_COMPARE(panes.left->folderPath(), QDir::cleanPath(dir.path()));
        QTRY_COMPARE(panes.left->status(), PaneList::Status::Ready);
        QTRY_VERIFY(panes.bothShown());
        QTRY_COMPARE(panes.journal.count(), 1);
        QCOMPARE(topPath(panes.journal), native(dir.path()));
    }

    void goingToARememberedFolderThatVanishedOpensItsParent()
    {
        QTemporaryDir dir;
        const QString parent = QDir::cleanPath(dir.filePath(QStringLiteral("parent")));
        const QString gone = parent + QStringLiteral("/gone");
        QVERIFY(QDir().mkpath(gone));
        Panes panes(Workspace{QUuid::createUuid(), QStringLiteral("w"), paneWith({dir.path()}),
                              paneWith({dir.path()})});
        PaneNavigator navigator(panes.state, *panes.left);
        QTRY_VERIFY(panes.bothShown());
        QTRY_COMPARE(panes.journal.count(), 1);
        navigator.openFolder(gone);
        QTRY_COMPARE(topPath(panes.journal), native(gone));
        navigator.goBack();
        QTRY_COMPARE(topPath(panes.journal), native(dir.path()));
        QVERIFY(QDir(gone).removeRecursively());

        // A plain move to a missing folder only shows the reason (013) ...
        navigator.openFolder(gone);
        QTRY_COMPARE(panes.left->status(), PaneList::Status::Unavailable);
        navigator.goBack();
        QTRY_COMPARE(panes.left->status(), PaneList::Status::Ready);
        // ... a move to a remembered place follows the 015 rule and records the parent.
        navigator.openRememberedFolder(gone);
        QTRY_COMPARE(panes.left->folderPath(), parent);
        QTRY_COMPARE(panes.left->status(), PaneList::Status::Ready);
        QVERIFY(panes.left->vanishedNotice().has_value());
        QCOMPARE(topPath(panes.journal), native(parent));
        // The flag does not stay: the next plain move to a missing folder shows the reason.
        navigator.openFolder(gone);
        QTRY_COMPARE(panes.left->status(), PaneList::Status::Unavailable);
        QCOMPARE(panes.left->folderPath(), gone);
    }

    void otherTargetsAreNotKept()
    {
        HistoryJournal journal;
        QSignalSpy changed(&journal, &HistoryJournal::changed);
        QVERIFY(!journal.record(SearchTarget{QStringLiteral("/home"), QStringLiteral("*.pdf")}));
        QVERIFY(!journal.record(FileTarget{QStringLiteral("/home/a.txt")}));
        QVERIFY(!journal.record(FolderTarget{QString()}));
        QCOMPARE(journal.count(), 0);
        QCOMPARE(changed.count(), 0);
    }

    // --- No duplicates -----------------------------------------------------------------------

    void letterCaseFollowsTheDisk()
    {
        HistoryJournal insensitive(comparerWith(Qt::CaseInsensitive));
        insensitive.record(FolderTarget{QStringLiteral("C:/Data/Folder")});
        insensitive.record(FolderTarget{QStringLiteral("c:/data/FOLDER/")});
        QCOMPARE(insensitive.count(), 1);
        // The newest spelling is shown.
        QCOMPARE(insensitive.entries().front().displayPath,
                 QDir::toNativeSeparators(QStringLiteral("c:/data/FOLDER")));

        HistoryJournal sensitive(comparerWith(Qt::CaseSensitive));
        sensitive.record(FolderTarget{QStringLiteral("/data/Folder")});
        sensitive.record(FolderTarget{QStringLiteral("/data/FOLDER")});
        QCOMPARE(sensitive.count(), 2);
    }

    void nfcAndNfdAreOnePlace()
    {
        const QString nfc = QStringLiteral("/home/Caf\u00e9");
        const QString nfd = QStringLiteral("/home/Cafe\u0301");
        QVERIFY(nfc != nfd);
        HistoryJournal journal(comparerWith(Qt::CaseSensitive));
        journal.record(FolderTarget{nfc});
        journal.record(FolderTarget{nfd});
        QCOMPARE(journal.count(), 1);
    }

    void aSecondVisitMovesThePlaceToTheTopWithTheNewTime()
    {
        HistoryJournal journal(comparerWith(Qt::CaseSensitive));
        const QDateTime t0 = QDateTime(QDate(2026, 1, 1), QTime(10, 0), QTimeZone::UTC);
        journal.record(FolderTarget{QStringLiteral("/a")}, t0);
        journal.record(FolderTarget{QStringLiteral("/b")}, t0.addSecs(1));
        journal.record(FolderTarget{QStringLiteral("/c")}, t0.addSecs(2));
        QSignalSpy changed(&journal, &HistoryJournal::changed);
        journal.record(FolderTarget{QStringLiteral("/a")}, t0.addSecs(3));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(pathsOf(journal), (QStringList{native(QStringLiteral("/a")), native(QStringLiteral("/c")),
                                                native(QStringLiteral("/b"))}));
        QCOMPARE(journal.entries().front().visited, t0.addSecs(3));
    }

    void theLimitDropsTheOldest()
    {
        HistoryJournal journal(comparerWith(Qt::CaseSensitive));
        for (int i = 0; i <= HistoryJournal::kLimit; ++i)
            journal.record(FolderTarget{QStringLiteral("/f/%1").arg(i)});
        QCOMPARE(journal.count(), HistoryJournal::kLimit);
        QCOMPARE(journal.entries().front().displayPath,
                 native(QStringLiteral("/f/%1").arg(HistoryJournal::kLimit)));
        QCOMPARE(journal.entries().back().displayPath, native(QStringLiteral("/f/1")));
        // Newest first all the way down.
        for (int i = 0; i < journal.count(); ++i) {
            QCOMPARE(journal.entries()[static_cast<std::size_t>(i)].displayPath,
                     native(QStringLiteral("/f/%1").arg(HistoryJournal::kLimit - i)));
        }
    }

    // --- Filter ------------------------------------------------------------------------------

    void theFilterPutsNameMatchesFirst()
    {
        HistoryJournal journal(comparerWith(Qt::CaseSensitive));
        // Recorded oldest first, so the journal is newest first: photos-x, old, photos, Photo.
        journal.record(FolderTarget{QStringLiteral("/data/Photos")});
        journal.record(FolderTarget{QStringLiteral("/photos/old")});
        journal.record(FolderTarget{QStringLiteral("/data/work")});
        journal.record(FolderTarget{QStringLiteral("/archive/photos-x")});
        const std::vector<int> rows = filterHistory(journal.entries(), QStringLiteral("PHOTO"));
        QStringList names;
        for (const int row : rows)
            names << journal.entries()[static_cast<std::size_t>(row)].name;
        // Name matches, newest first; then the path-only match.
        QCOMPARE(names, (QStringList{QStringLiteral("photos-x"), QStringLiteral("Photos"),
                                     QStringLiteral("old")}));
        QCOMPARE(filterHistory(journal.entries(), QString()).size(), std::size_t(4));
        QVERIFY(filterHistory(journal.entries(), QStringLiteral("nothing")).empty());
    }

    void theFilterIgnoresCaseAndNormalForm()
    {
        HistoryJournal journal(comparerWith(Qt::CaseSensitive));
        journal.record(FolderTarget{QStringLiteral("/home/Caf\u00e9 Docs")});
        journal.record(FolderTarget{QStringLiteral("/home/other")});
        QCOMPARE(filterHistory(journal.entries(), QStringLiteral("CAFE\u0301")).size(), std::size_t(1));
        QCOMPARE(filterHistory(journal.entries(), QStringLiteral("caf\u00e9 d")).size(), std::size_t(1));
        // The whole path, with either separator.
        QCOMPARE(filterHistory(journal.entries(), QStringLiteral("home/oth")).size(), std::size_t(1));
        QCOMPARE(filterHistory(journal.entries(), QDir::toNativeSeparators(QStringLiteral("/home/oth")))
                     .size(),
                 std::size_t(1));
    }

    void theListModelSelectsAsTheListsDo()
    {
        HistoryJournal journal(comparerWith(Qt::CaseSensitive));
        journal.record(FolderTarget{QStringLiteral("/a/one")});
        journal.record(FolderTarget{QStringLiteral("/a/two")});
        HistoryListModel popup(journal.entries(), true);
        QCOMPARE(popup.rowCount(), 2);
        QCOMPARE(popup.selectedRow(), 0); // the first row when it opens
        QCOMPARE(popup.data(popup.index(0)).toString(), QStringLiteral("two"));
        QCOMPARE(popup.data(popup.index(0), HistoryListModel::PathRole).toString(),
                 native(QStringLiteral("/a/two")));
        popup.moveSelection(5);
        QCOMPARE(popup.selectedRow(), 1);
        popup.setFilter(QStringLiteral("one"));
        QCOMPARE(popup.rowCount(), 1);
        QCOMPARE(popup.selectedRow(), 0);
        popup.setFilter(QStringLiteral("zzz"));
        QCOMPARE(popup.selectedRow(), -1);

        // Under the address: no row selected until ↓.
        HistoryListModel typing(journal.entries(), false);
        typing.setFilter(QStringLiteral("/a"));
        QCOMPARE(typing.rowCount(), 2);
        QCOMPARE(typing.selectedRow(), -1);
        typing.moveSelection(1);
        QCOMPARE(typing.selectedRow(), 0);
        QVERIFY(typing.entryAt(0) != nullptr);
        typing.setSelectedRow(-1);
        QCOMPARE(typing.selectedRow(), -1);
    }

    void clearNotifiesOnce()
    {
        HistoryJournal journal;
        journal.record(FolderTarget{QDir::tempPath()});
        QSignalSpy changed(&journal, &HistoryJournal::changed);
        journal.clear();
        QCOMPARE(journal.count(), 0);
        QCOMPARE(changed.count(), 1);
        journal.clear();
        QCOMPARE(changed.count(), 1);
    }

    // --- Saving ------------------------------------------------------------------------------

    void theFileRoundTrips()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("history.json"));
        const QDateTime t0 = QDateTime(QDate(2026, 12, 1), QTime(9, 30, 15, 123), QTimeZone::UTC);
        {
            HistoryJournal journal;
            HistoryStore store(journal, file);
            store.setDelays(0, 0);
            store.startLoading();
            QTRY_VERIFY(store.isLoaded());
            journal.record(FolderTarget{dir.filePath(QStringLiteral("a"))}, t0);
            journal.record(FolderTarget{dir.filePath(QStringLiteral("\u0431"))}, t0.addSecs(60));
            store.flush();
            QVERIFY(QFile::exists(file));
        }
        const QJsonObject json = readJson(file);
        QCOMPARE(json.value(QStringLiteral("version")).toInt(), 1);
        QCOMPARE(json.value(QStringLiteral("entries")).toArray().size(), 2);

        HistoryJournal journal;
        HistoryStore store(journal, file);
        store.startLoading();
        QTRY_VERIFY(store.isLoaded());
        QVERIFY(!store.loadedBrokenFile());
        QCOMPARE(pathsOf(journal), (QStringList{native(dir.filePath(QStringLiteral("\u0431"))),
                                                native(dir.filePath(QStringLiteral("a")))}));
        QCOMPARE(journal.entries().front().visited, t0.addSecs(60));
        QCOMPARE(journal.entries().back().visited, t0);
        // Read and unchanged: not written again.
        store.flush();
        QCOMPARE(store.writeCount(), 0);
    }

    void aBrokenFileIsRenamedOnce_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::newRow("not json") << QByteArray("{ not json");
        QTest::newRow("not an object") << QByteArray("[1, 2]");
        QTest::newRow("no version") << QByteArray(R"({"entries": []})");
        QTest::newRow("entries not a list") << QByteArray(R"({"version": 1, "entries": 3})");
    }

    void aBrokenFileIsRenamedOnce()
    {
        QFETCH(QByteArray, content);
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("history.json"));
        writeText(file, content);
        {
            HistoryJournal journal;
            HistoryStore store(journal, file);
            store.startLoading();
            QTRY_VERIFY(store.isLoaded());
            QVERIFY(store.loadedBrokenFile());
            QCOMPARE(journal.count(), 0);
            QVERIFY(!QFile::exists(file));
            QVERIFY(store.brokenCopy().startsWith(file + QStringLiteral(".broken-")));
            QFile copy(store.brokenCopy());
            QVERIFY(copy.open(QIODevice::ReadOnly));
            QCOMPARE(copy.readAll(), content);
        }
        // The next start: no file, nothing broken, no second copy.
        HistoryJournal journal;
        HistoryStore store(journal, file);
        store.startLoading();
        QTRY_VERIFY(store.isLoaded());
        QVERIFY(!store.loadedBrokenFile());
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 1);
    }

    void aVisitBeforeTheFileIsReadIsKept()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("history.json"));
        const QString a = dir.filePath(QStringLiteral("a"));
        const QString b = dir.filePath(QStringLiteral("b"));
        const QString c = dir.filePath(QStringLiteral("c"));
        {
            HistoryJournal journal;
            HistoryStore store(journal, file);
            store.startLoading();
            QTRY_VERIFY(store.isLoaded());
            journal.record(FolderTarget{a});
            journal.record(FolderTarget{b});
            store.flush();
        }
        HistoryJournal journal;
        HistoryStore store(journal, file);
        store.setDelays(0, 0);
        // The start folders are shown before the file is read (after the first paint).
        journal.record(FolderTarget{c});
        journal.record(FolderTarget{a});
        QTest::qWait(50);
        QCOMPARE(store.writeCount(), 0); // nothing written before the file is read
        store.startLoading();
        QTRY_VERIFY(store.isLoaded());
        QCOMPARE(pathsOf(journal), (QStringList{native(a), native(c), native(b)}));
        store.flush();
        QCOMPARE(store.writeCount(), 1);
        const QJsonArray written = readJson(file).value(QStringLiteral("entries")).toArray();
        QCOMPARE(written.size(), 3);
    }

    void turningSavingOffDeletesClearsAndWritesNothing()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("history.json"));
        HistoryJournal journal;
        HistoryStore store(journal, file);
        store.setDelays(0, 0);
        store.startLoading();
        QTRY_VERIFY(store.isLoaded());
        journal.record(FolderTarget{dir.filePath(QStringLiteral("a"))});
        store.flush();
        QVERIFY(QFile::exists(file));
        const int writes = store.writeCount();

        QSignalSpy switched(&store, &HistoryStore::savingEnabledChanged);
        store.setSavingEnabled(false);
        store.setSavingEnabled(false);
        QCOMPARE(switched.count(), 1);
        QVERIFY(!QFile::exists(file));
        QCOMPARE(journal.count(), 0);

        // Still recorded in memory for this run, never written.
        const QString whileOff = dir.filePath(QStringLiteral("while-off"));
        journal.record(FolderTarget{whileOff});
        QCOMPARE(journal.count(), 1);
        store.flush();
        QTest::qWait(50);
        QVERIFY(!QFile::exists(file));
        QCOMPARE(store.writeCount(), writes);

        // On again: saving resumes from now; the place visited while off is not written.
        QTest::qWait(5); // a later millisecond than the visit while off
        store.setSavingEnabled(true);
        QTest::qWait(5);
        const QString after = dir.filePath(QStringLiteral("after"));
        journal.record(FolderTarget{after});
        store.flush();
        QVERIFY(QFile::exists(file));
        const QJsonArray written = readJson(file).value(QStringLiteral("entries")).toArray();
        QCOMPARE(written.size(), 1);
        QCOMPARE(written[0].toObject().value(QStringLiteral("target")).toObject()
                     .value(QStringLiteral("path")).toString(),
                 after);
        QCOMPARE(journal.count(), 2); // both still in the list of this run
    }

    void savingOffWritesEmptyClosedTabStacks()
    {
        SavedState state;
        state.workspace.left = paneWith({QStringLiteral("/a")});
        state.workspace.right = paneWith({QStringLiteral("/b")});
        state.workspace.left.closedTabs.push_back(ClosedTab{Tab(FolderTarget{QStringLiteral("/x")}), 0});
        state.workspace.right.closedTabs.push_back(ClosedTab{Tab(FolderTarget{QStringLiteral("/y")}), 0});

        const QJsonObject on = json::toJson(state);
        QCOMPARE(on.value(QStringLiteral("settings")).toObject().value(QStringLiteral("saveHistory")),
                 QJsonValue(true));
        QCOMPARE(on.value(QStringLiteral("workspace")).toObject().value(QStringLiteral("left")).toObject()
                     .value(QStringLiteral("closedTabs")).toArray().size(),
                 1);

        state.saveHistory = false;
        const QJsonObject off = json::toJson(state);
        QCOMPARE(off.value(QStringLiteral("settings")).toObject().value(QStringLiteral("saveHistory")),
                 QJsonValue(false));
        for (const QString &side : {QStringLiteral("left"), QStringLiteral("right")}) {
            QCOMPARE(off.value(QStringLiteral("workspace")).toObject().value(side).toObject()
                         .value(QStringLiteral("closedTabs")).toArray().size(),
                     0);
        }
        // Read back: off, and no closed tabs.
        const SavedState read = json::savedStateFromJson(off, SavedState{});
        QVERIFY(!read.saveHistory);
        QVERIFY(read.workspace.left.closedTabs.empty());
        // Missing in an older file: on.
        QJsonObject older = on;
        older.remove(QStringLiteral("settings"));
        QVERIFY(json::savedStateFromJson(older, SavedState{}).saveHistory);
    }

    void savingOffAtStartDeletesALeftOverFile()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("history.json"));
        writeText(file, R"({"version": 1, "entries": []})");
        HistoryJournal journal;
        HistoryStore store(journal, file, false);
        store.startLoading();
        QVERIFY(store.isLoaded());
        QVERIFY(!QFile::exists(file));
        journal.record(FolderTarget{dir.path()});
        store.flush();
        QVERIFY(!QFile::exists(file));
    }

    void clearHistoryDeletesTheFile()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("history.json"));
        HistoryJournal journal;
        HistoryStore store(journal, file);
        store.setDelays(0, 0);
        store.startLoading();
        QTRY_VERIFY(store.isLoaded());
        journal.record(FolderTarget{dir.path()});
        store.flush();
        QVERIFY(QFile::exists(file));
        store.clearHistory();
        QCOMPARE(journal.count(), 0);
        QVERIFY(!QFile::exists(file));
        // Still saving: the next visit is written.
        journal.record(FolderTarget{dir.filePath(QStringLiteral("next"))});
        store.flush();
        QCOMPARE(readJson(file).value(QStringLiteral("entries")).toArray().size(), 1);
    }

    void withoutAFileNothingIsReadOrWritten()
    {
        HistoryJournal journal;
        HistoryStore store(journal, QString());
        store.startLoading();
        QVERIFY(store.isLoaded());
        journal.record(FolderTarget{QDir::tempPath()});
        store.flush();
        QCOMPARE(store.writeCount(), 0);
        QCOMPARE(journal.count(), 1); // the journal works in memory
    }

    void readingAThousandEntriesIsQuick()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("history.json"));
        {
            HistoryJournal journal;
            for (int i = 0; i < HistoryJournal::kLimit; ++i)
                journal.record(FolderTarget{dir.filePath(QStringLiteral("folder number %1/inner").arg(i))});
            writeText(file, QJsonDocument(json::historyToJson(journal.entries())).toJson());
        }
        HistoryJournal journal;
        HistoryStore store(journal, file);
        QElapsedTimer timer;
        timer.start();
        store.startLoading();
        store.finishLoading();
        const qint64 ms = timer.elapsed();
        QCOMPARE(journal.count(), HistoryJournal::kLimit);
        qInfo("read and merged %d entries in %lld ms (worker thread + merge)", journal.count(), ms);

        timer.restart();
        int matches = 0;
        for (const QString &text : {QStringLiteral("f"), QStringLiteral("fo"), QStringLiteral("fol"),
                                    QStringLiteral("folder number 9"), QStringLiteral("inner")})
            matches += static_cast<int>(filterHistory(journal.entries(), text).size());
        qInfo("5 filters over %d entries in %lld ms (%d matches)", journal.count(),
              timer.elapsed(), matches);
        QVERIFY(matches > 0);
    }
};

QTEST_GUILESS_MAIN(TestHistory)
#include "tst_history.moc"
