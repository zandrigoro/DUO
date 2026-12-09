// Task 023: the selection of several items in Core: its rules, what it survives, and what F5 and
// Delete make of it.

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "duo/core/actions/file_actions.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/transfers/transfer_queue.h"
#include "test_support.h"

using namespace duo::core;
using duo::core::platform::LocalTransferFileSystem;
using Mode = FileListModel::SelectMode;

namespace {

constexpr int kWaitMs = 20000;

FolderItem file(const QString &name, qint64 size, bool hidden = false)
{
    FolderItem item;
    item.name = name;
    item.size = size;
    item.isHidden = hidden;
    return item;
}

FolderItem folder(const QString &name)
{
    FolderItem item;
    item.name = name;
    item.isFolder = true;
    return item;
}

// Rows by name: 0 "dir", then a.txt (60 bytes) ... f.txt (10 bytes): by size the other way round.
QList<FolderItem> items()
{
    return {folder(QStringLiteral("dir")),      file(QStringLiteral("a.txt"), 60),
            file(QStringLiteral("b.txt"), 50),  file(QStringLiteral("c.txt"), 40),
            file(QStringLiteral("d.txt"), 30),  file(QStringLiteral("e.txt"), 20),
            file(QStringLiteral("f.txt"), 10)};
}

void show(FileListModel &model, const QList<FolderItem> &list)
{
    model.setListing(prepareListing(list, QLocale(QLocale::English)));
}

void refresh(FileListModel &model, const QList<FolderItem> &list, const QList<ReportedRename> &renames = {})
{
    const ListingDiff diff = diffListings(model.items(), list, renames);
    model.applyRefresh(prepareListing(list, QLocale(QLocale::English)), diff);
}

// The selected rows as letters of their names: "dir" is "D".
QString selected(const FileListModel &model)
{
    QString letters;
    for (int row = 0; row < model.rowCount(); ++row) {
        if (model.isRowSelected(row))
            letters += model.itemAt(row).isFolder ? QStringLiteral("D") : model.itemAt(row).name.left(1);
    }
    return letters;
}

bool writeFile(const QString &path, qsizetype size)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(QByteArray(size, 'x')) == size;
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

// The local disks with a Trash of our own.
class FakeTrash : public LocalTransferFileSystem
{
public:
    bool hasTrash(const QString &) override { return true; }
    bool moveToTrash(const QString &path, QString *detail, QString *where) override
    {
        const QString to = QDir(folder).filePath(QFileInfo(path).fileName());
        if (where)
            *where = to;
        return LocalTransferFileSystem::rename(path, to, detail);
    }
    QString folder;
};

} // namespace

class TestSelection : public QObject
{
    Q_OBJECT

private slots:
    // A new listing: the first row has the focus, nothing is selected.
    void startsEmpty()
    {
        FileListModel model;
        show(model, items());
        QCOMPARE(model.focusedRow(), 0);
        QCOMPARE(selected(model), QString());
        QCOMPARE(model.selection(), FileListModel::Selection{});
        QCOMPARE(model.namesToActOn(), QStringList{QStringLiteral("dir")}); // the focused one
    }

    void clickRules()
    {
        FileListModel model;
        show(model, items());
        model.selectRow(2, Mode::Only);
        QCOMPARE(selected(model), QStringLiteral("b"));
        model.selectRow(4, Mode::Only);
        QCOMPARE(selected(model), QStringLiteral("d"));
        QCOMPARE(model.focusedRow(), 4);

        model.selectRow(1, Mode::Toggle);
        QCOMPARE(selected(model), QStringLiteral("ad"));
        model.selectRow(4, Mode::Toggle);
        QCOMPARE(selected(model), QStringLiteral("a"));
        QCOMPARE(model.focusedRow(), 4);

        // From the anchor (the last toggled row), to both sides; the anchor stays.
        model.selectRow(6, Mode::Range);
        QCOMPARE(selected(model), QStringLiteral("def"));
        model.selectRow(3, Mode::Range);
        QCOMPARE(selected(model), QStringLiteral("cd"));

        // Adding a range keeps what was there.
        model.selectRow(0, Mode::Only);
        model.selectRow(3, Mode::Toggle);
        model.selectRow(5, Mode::AddRange);
        QCOMPARE(selected(model), QStringLiteral("Dcde"));

        // No such row: nothing.
        model.selectRow(7, Mode::Only);
        model.selectRow(-1, Mode::Toggle);
        QCOMPARE(selected(model), QStringLiteral("Dcde"));
    }

    // Shift+click before any other click: from the focused row.
    void firstRangeStartsAtTheFocus()
    {
        FileListModel model;
        show(model, items());
        model.selectRow(2, Mode::Range);
        QCOMPARE(selected(model), QStringLiteral("Dab"));
    }

    // Ctrl+↓ moves the focus only.
    void focusMovesAlone()
    {
        FileListModel model;
        show(model, items());
        model.selectRow(1, Mode::Only);
        model.setFocusedRow(3);
        QCOMPARE(selected(model), QStringLiteral("a"));
        QCOMPARE(model.focusedRow(), 3);
        QCOMPARE(model.namesToActOn(), QStringList{QStringLiteral("a.txt")}); // the selection wins
    }

    void spaceTogglesAndStepsDown()
    {
        FileListModel model;
        show(model, items());
        for (int i = 0; i < 5; ++i)
            model.toggleFocusedRow();
        QCOMPARE(selected(model), QStringLiteral("Dabcd"));
        QCOMPARE(model.focusedRow(), 5);
        // On the last row the focus stays there: a second press takes it back.
        model.setFocusedRow(6);
        model.toggleFocusedRow();
        QCOMPARE(selected(model), QStringLiteral("Dabcdf"));
        QCOMPARE(model.focusedRow(), 6);
        model.toggleFocusedRow();
        QCOMPARE(selected(model), QStringLiteral("Dabcd"));
    }

    // A plain click, an arrow or DUO itself only comes to an item: Space marks it and keeps it.
    void spaceKeepsWhatWasNotMarked()
    {
        FileListModel model;
        show(model, items());
        model.selectRow(1, Mode::Only);
        for (int i = 0; i < 5; ++i)
            model.toggleFocusedRow();
        QCOMPARE(selected(model), QStringLiteral("abcde"));
        QCOMPARE(model.selection().items, 5);

        // Not marked by a Ctrl+click on another item, nor by a sort or a refresh.
        model.selectRow(1, Mode::Only);
        model.selectRow(3, Mode::Toggle);
        model.setSort({fileListColumnId(FileListColumn::Size), SortDirection::Ascending});
        model.setSort({fileListColumnId(FileListColumn::Name), SortDirection::Ascending});
        refresh(model, items());
        model.setFocusedRow(1);
        model.toggleFocusedRow();
        QCOMPARE(selected(model), QStringLiteral("ac"));
        // Now it is marked, and stays so.
        model.setSort({fileListColumnId(FileListColumn::Size), SortDirection::Ascending});
        model.setSort({fileListColumnId(FileListColumn::Name), SortDirection::Ascending});
        refresh(model, items());
        model.setFocusedRow(1);
        model.toggleFocusedRow();
        QCOMPARE(selected(model), QStringLiteral("c"));

        QCOMPARE(model.selectNames({QStringLiteral("b.txt"), QStringLiteral("c.txt")}, Qt::CaseSensitive), 2);
        model.toggleFocusedRow();
        QCOMPARE(selected(model), QStringLiteral("bc"));
    }

    void spaceTakesOffWhatWasMarked()
    {
        FileListModel model;
        show(model, items());
        const auto spaceOn = [&model](int row) {
            model.setFocusedRow(row);
            model.toggleFocusedRow();
            return selected(model);
        };
        // Each time the item was clicked first: the mark that comes later counts.
        model.selectRow(1, Mode::Only);
        model.selectRow(3, Mode::Range);
        QCOMPARE(spaceOn(1), QStringLiteral("bc"));
        model.selectRow(1, Mode::Only);
        model.selectRow(3, Mode::AddRange);
        QCOMPARE(spaceOn(1), QStringLiteral("bc"));
        model.selectRow(1, Mode::Only);
        model.selectAllRows();
        QCOMPARE(spaceOn(1), QStringLiteral("Dbcdef"));
        model.selectRow(1, Mode::Only);
        model.invertSelection();
        QCOMPARE(spaceOn(2), QStringLiteral("Dcdef"));
        model.selectRow(1, Mode::Only);
        model.beginBand(true);
        model.setBandRows({{1, 2}});
        model.endBand();
        QCOMPARE(spaceOn(1), QStringLiteral("b"));
        // The band went over the clicked item and back: it is not marked.
        model.selectRow(1, Mode::Only);
        model.beginBand(true);
        model.setBandRows({{1, 2}});
        model.setBandRows({});
        model.endBand();
        QCOMPARE(spaceOn(1), QStringLiteral("a"));
    }

    void allInvertClear()
    {
        FileListModel model;
        show(model, items());
        QSignalSpy changed(&model, &FileListModel::selectionChanged);
        model.clearSelection(); // nothing to clear
        QCOMPARE(changed.count(), 0);
        model.selectAllRows();
        QCOMPARE(selected(model), QStringLiteral("Dabcdef"));
        QCOMPARE(model.selection(), (FileListModel::Selection{7, 1, 210}));
        model.invertSelection();
        QCOMPARE(selected(model), QString());
        model.selectRow(1, Mode::Only);
        model.selectRow(3, Mode::Toggle);
        model.invertSelection();
        QCOMPARE(selected(model), QStringLiteral("Dbdef"));
        QCOMPARE(model.selection(), (FileListModel::Selection{5, 1, 110}));
        model.clearSelection();
        QCOMPARE(selected(model), QString());
        QCOMPARE(model.focusedRow(), 3); // the focus stays
    }

    void rubberBand()
    {
        FileListModel model;
        show(model, items());
        model.selectRow(1, Mode::Only);
        model.beginBand(false);
        QCOMPARE(selected(model), QString());
        model.setBandRows({{3, 5}});
        QCOMPARE(selected(model), QStringLiteral("cde"));
        QSignalSpy changed(&model, &FileListModel::selectionChanged);
        model.setBandRows({{3, 5}}); // the mouse moved, the rows are the same
        QCOMPARE(changed.count(), 0);
        model.setBandRows({{4, 4}}); // the band got smaller
        QCOMPARE(selected(model), QStringLiteral("d"));
        model.endBand();
        QCOMPARE(model.focusedRow(), 4);

        // With Ctrl: together with what was selected; several runs (the icons).
        model.beginBand(true);
        model.setBandRows({{1, 2}, {5, 9}});
        QCOMPARE(selected(model), QStringLiteral("abdef"));
        // The folder is read again while the band is drawn: the band goes on.
        QList<FolderItem> less = items();
        less.removeAt(1); // a.txt
        refresh(model, less);
        QCOMPARE(selected(model), QStringLiteral("bdef"));
        model.setBandRows({});
        model.setBandRows({{0, 0}});
        QCOMPARE(selected(model), QStringLiteral("Dd"));
        model.endBand();
        model.setBandRows({{1, 1}}); // no band any more
        QCOMPARE(selected(model), QStringLiteral("Dd"));
    }

    void keptOnSort()
    {
        FileListModel model;
        show(model, items());
        model.selectRow(1, Mode::Only);
        model.selectRow(2, Mode::Toggle);
        model.setSort({fileListColumnId(FileListColumn::Size), SortDirection::Ascending});
        QCOMPARE(model.itemAt(1).name, QStringLiteral("f.txt"));
        QCOMPARE(selected(model), QStringLiteral("ba"));
        QCOMPARE(model.itemAt(model.focusedRow()).name, QStringLiteral("b.txt"));
        QCOMPARE(model.namesToActOn(), (QStringList{QStringLiteral("b.txt"), QStringLiteral("a.txt")}));
        // The range goes over the rows as they are shown now.
        model.selectRow(3, Mode::Range);
        QCOMPARE(selected(model), QStringLiteral("dcb"));
    }

    void keptOnRefresh()
    {
        FileListModel model;
        show(model, items());
        for (const int row : {0, 2, 4, 5})
            model.selectRow(row, Mode::Toggle);
        QCOMPARE(selected(model), QStringLiteral("Dbde"));
        QSignalSpy changed(&model, &FileListModel::selectionChanged);

        // b.txt is gone, d.txt grew, e.txt has another name, a new file came.
        QList<FolderItem> now = items();
        now[4].size = 1000;
        now[5].name = QStringLiteral("z.txt");
        now.removeAt(2);
        now.append(file(QStringLiteral("aa.txt"), 5));
        refresh(model, now, {{QStringLiteral("e.txt"), QStringLiteral("z.txt")}});
        QCOMPARE(selected(model), QStringLiteral("Ddz"));
        QCOMPARE(model.selection(), (FileListModel::Selection{3, 1, 1020}));
        QCOMPARE(changed.count(), 1);

        // Many separate changes: the way through one layout change.
        QList<FolderItem> many = now;
        for (int i = 0; i < 100; ++i)
            many.append(file(i % 2 ? QStringLiteral("a%1.txt").arg(i) : QStringLiteral("y%1.txt").arg(i), 1));
        model.setSort({fileListColumnId(FileListColumn::Size), SortDirection::Descending});
        many[3].size = 1; // d.txt: another place in the order
        refresh(model, many);
        QCOMPARE(model.selection().items, 3);
        QCOMPARE(model.namesToActOn().size(), 3);
        QVERIFY(model.namesToActOn().contains(QStringLiteral("d.txt")));

        // All the selected ones are gone.
        refresh(model, {file(QStringLiteral("a.txt"), 60)});
        QCOMPARE(model.selection(), FileListModel::Selection{});
    }

    // What is not shown is not selected: nothing unseen is ever deleted.
    void hiddenItemsAreNeverSelected()
    {
        QList<FolderItem> list = items();
        list.append(file(QStringLiteral("g.txt"), 7, true));
        FileListModel model;
        show(model, list);
        model.selectAllRows();
        QCOMPARE(model.selection().items, 7);
        model.setShowHidden(true);
        QCOMPARE(selected(model), QStringLiteral("Dabcdef"));
        model.selectAllRows();
        QCOMPARE(model.selection().items, 8);
        model.setShowHidden(false);
        QCOMPARE(model.selection().items, 7);
        QVERIFY(!model.namesToActOn().contains(QStringLiteral("g.txt")));
        // A file that becomes hidden drops out too.
        list[1].isHidden = true;
        refresh(model, list);
        QCOMPARE(selected(model), QStringLiteral("Dbcdef"));
    }

    void selectByNames()
    {
        FileListModel model;
        show(model, items());
        model.selectRow(1, Mode::Only);
        QCOMPARE(model.selectNames({QStringLiteral("none")}, Qt::CaseSensitive), 0);
        QCOMPARE(selected(model), QStringLiteral("a"));
        QCOMPARE(model.selectNames({QStringLiteral("E.TXT"), QStringLiteral("c.txt")}, Qt::CaseSensitive), 1);
        QCOMPARE(selected(model), QStringLiteral("c"));
        QCOMPARE(model.selectNames({QStringLiteral("E.TXT"), QStringLiteral("c.txt")}, Qt::CaseInsensitive), 2);
        QCOMPARE(selected(model), QStringLiteral("ce"));
        QCOMPARE(model.focusedRow(), 3);
        // NFC and NFD are one name ("й").
        show(model, {file(QString::fromUtf8("й.txt"), 1)});
        QCOMPARE(model.selectNames({QString::fromUtf8("й.txt")}, Qt::CaseSensitive), 1);
    }

    // Another folder clears the selection; the same folder in the other view mode keeps it; a
    // folder inside another one has no ".." row that could be selected.
    void inThePane()
    {
        QTemporaryDir dir;
        const QString place = QDir(dir.path()).filePath(QStringLiteral("place"));
        for (const char *name : {"a.txt", "b.txt", "sub/c.txt"})
            QVERIFY(writeFile(QDir(place).filePath(QString::fromLatin1(name)), 10));
        WindowLayoutState state(workspaceWith(place, dir.path()));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        FileListModel *model = list.model();
        const auto ready = [&list] { return list.status() == PaneList::Status::Ready; };
        QTRY_VERIFY_WITH_TIMEOUT(ready(), kWaitMs);

        model->selectAllRows();
        QCOMPARE(model->namesToActOn(),
                 (QStringList{QStringLiteral("sub"), QStringLiteral("a.txt"), QStringLiteral("b.txt")}));
        list.toggleViewMode();
        QCOMPARE(list.viewMode(), ViewMode::Icons);
        QCOMPARE(model->selection().items, 3);
        list.sortBy(FileListColumn::Name); // descending
        QCOMPARE(model->selection().items, 3);
        QVERIFY(writeFile(QDir(place).filePath(QStringLiteral("new.txt")), 10));
        list.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 4, kWaitMs);
        QCOMPARE(model->selection().items, 3);

        QSignalSpy changed(model, &FileListModel::selectionChanged);
        state.navigateActiveTab(PaneSide::Left, FolderTarget{QDir(place).filePath(QStringLiteral("sub"))});
        QCOMPARE(model->selection().items, 0);
        QVERIFY(changed.count() >= 1);
        QTRY_VERIFY_WITH_TIMEOUT(ready(), kWaitMs);
        QCOMPARE(model->selection().items, 0);
        // Back up: the folder it came out of is focused, not selected.
        state.navigateActiveTab(PaneSide::Left, FolderTarget{place});
        QTRY_VERIFY_WITH_TIMEOUT(ready(), kWaitMs);
        QCOMPARE(model->selection().items, 0);
        QCOMPARE(model->namesToActOn(), QStringList{QStringLiteral("sub")});
    }

    // Three files and a folder: one copy with four sources; one Delete with the same four.
    void oneTaskForTheSelection()
    {
        QTemporaryDir dir;
        const QString from = QDir(dir.path()).filePath(QStringLiteral("from"));
        const QString to = QDir(dir.path()).filePath(QStringLiteral("to"));
        for (const char *name : {"a.txt", "b.txt", "c.txt", "stays.txt", "sub/d.txt"})
            QVERIFY(writeFile(QDir(from).filePath(QString::fromLatin1(name)), 10));
        auto fs = std::make_shared<FakeTrash>();
        fs->folder = QDir(dir.path()).filePath(QStringLiteral("trash"));
        QVERIFY(QDir().mkpath(to) && QDir().mkpath(fs->folder));
        WindowLayoutState state(workspaceWith(from, to));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        TransferQueue queue(fs);
        FileActions actions(fs, queue, state);
        QTRY_VERIFY_WITH_TIMEOUT(list.status() == PaneList::Status::Ready, kWaitMs);
        list.model()->selectAllRows();
        list.model()->selectRow(4, Mode::Toggle);
        const QStringList names = list.model()->namesToActOn();
        QCOMPARE(names, (QStringList{QStringLiteral("sub"), QStringLiteral("a.txt"), QStringLiteral("b.txt"),
                                     QStringLiteral("c.txt")}));
        const auto done = [&queue](quint64 id) {
            const auto task = queue.task(id);
            return task && isFinishedTransferState(task->state);
        };

        QStringList sources;
        for (const QString &name : names)
            sources << QDir(from).filePath(name);
        const quint64 copy = queue.add(TransferKind::Copy, sources, to);
        QVERIFY(copy != 0);
        QCOMPARE(queue.tasks().size(), 1);
        QCOMPARE(queue.task(copy)->items.size(), 4);
        QCOMPARE(queue.add(TransferKind::Copy, sources, to), quint64(0)); // F5 again
        QTRY_VERIFY_WITH_TIMEOUT(done(copy), kWaitMs);
        QCOMPARE(queue.task(copy)->state, TransferState::Done);
        QVERIFY(QFile::exists(to + QStringLiteral("/sub/d.txt")) && QFile::exists(to + QStringLiteral("/c.txt")));
        QVERIFY(!QFile::exists(to + QStringLiteral("/stays.txt")));
        queue.clearFinished();

        const DeleteRequest request = actions.prepareDelete(from, names, false);
        QCOMPARE(request.paths.size(), 4);
        QCOMPARE(request.files, 3);
        QCOMPARE(request.folders, 1);
        const quint64 remove = actions.startDelete(request, false);
        QCOMPARE(queue.tasks().size(), 1);
        QCOMPARE(queue.task(remove)->items.size(), 4);
        QTRY_VERIFY_WITH_TIMEOUT(done(remove), kWaitMs);
        QCOMPARE(QDir(from).entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
                 QStringList{QStringLiteral("stays.txt")});
    }

    // 100,000 items, every second one selected: no step may take time with the square of the
    // count. The limit is wide (a busy CI machine); the real times are in reports/023.md.
    void manyItems()
    {
        QList<FolderItem> list;
        for (int i = 0; i < 100000; ++i)
            list.append(file(QStringLiteral("file%1.txt").arg(i), i));
        FileListModel model;
        show(model, list);
        QElapsedTimer clock;
        clock.start();
        model.selectAllRows();
        model.invertSelection();
        QList<FileListModel::RowRun> runs;
        for (int row = 0; row < 100000; row += 2)
            runs.append({row, row});
        model.beginBand(false);
        model.setBandRows(runs);
        model.endBand();
        model.invertSelection();
        const QStringList names = model.namesToActOn();
        QCOMPARE(names.size(), 50000);
        QCOMPARE(model.selectNames(names, Qt::CaseInsensitive), 50000);
        QVERIFY2(clock.elapsed() < 5000, qPrintable(QString::number(clock.elapsed())));
    }
};

QTEST_GUILESS_MAIN(TestSelection)

#include "tst_selection.moc"
