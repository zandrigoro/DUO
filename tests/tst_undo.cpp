// Task 025: undo and redo of the file actions.

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QMap>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>
#include <memory>

#include "duo/core/actions/file_actions.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/transfers/transfer_queue.h"
#include "test_support.h"

using namespace duo::core;
using namespace duo::tests;
using duo::core::platform::LocalTransferFileSystem;

namespace {

constexpr int kWaitMs = 20000;

// The local disks with a fake Trash (a folder), a second "disk" (the folder disk2) and a gate
// before each object that goes to the Trash or is renamed.
class FakeFileSystem : public LocalTransferFileSystem
{
public:
    QString volumeId(const QString &path) override
    {
        return isOnSecond(path) ? QStringLiteral("second") : QStringLiteral("first");
    }
    bool rename(const QString &from, const QString &to, QString *detail) override
    {
        wait();
        if (isOnSecond(from) != isOnSecond(to)) {
            if (detail)
                *detail = QStringLiteral("another disk");
            return false;
        }
        return LocalTransferFileSystem::rename(from, to, detail);
    }
    bool hasTrash(const QString &) override { return trash.load(); }
    bool moveToTrash(const QString &path, QString *detail, QString *where) override
    {
        wait();
        const QString to = QDir(trashFolder).filePath(
            QStringLiteral("%1-%2").arg(trashed.fetch_add(1)).arg(QFileInfo(path).fileName()));
        if (refuseTrash.load() || !LocalTransferFileSystem::rename(path, to, nullptr)) {
            if (detail)
                *detail = QStringLiteral("the Trash did not take it");
            return false;
        }
        if (where)
            *where = to;
        return true;
    }
    bool restoreFromTrash(const QString &where, const QString &to, QString *detail) override
    {
        return LocalTransferFileSystem::rename(where, to, detail);
    }
    bool isOnSecond(const QString &path) const { return path == second || path.startsWith(second + QLatin1Char('/')); }
    void wait()
    {
        const int call = ++calls;
        while (gate.load() && call > allowed.load())
            QThread::msleep(5);
    }

    QString trashFolder;
    QString second;
    std::atomic<bool> trash = true;
    std::atomic<bool> refuseTrash = false;
    std::atomic<int> trashed = 0;
    std::atomic<int> calls = 0;
    std::atomic<bool> gate = false; // while on, only the first `allowed` calls go through
    std::atomic<int> allowed = 0;
};

bool writeFile(const QString &path, const QByteArray &data = "x")
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(none)");
}

using Tree = QMap<QString, QByteArray>;

Workspace workspaceWith(const QString &path)
{
    const auto pane = [](const QString &folder) {
        TabSet set;
        set.tabs.emplace_back(FolderTarget{folder});
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane(path);
    workspace.right = pane(path);
    return workspace;
}

} // namespace

class TestUndo : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        // Without links above it (macOS /var), so paths compare as written.
        m_root = QFileInfo(m_dir->path()).canonicalFilePath();
        for (const char *name : {"a", "b", "disk2", "trash"})
            QVERIFY(QDir().mkpath(at(name)));
        m_fs = std::make_shared<FakeFileSystem>();
        m_fs->trashFolder = at("trash");
        m_fs->second = at("disk2");
        m_queue = std::make_unique<TransferQueue>(m_fs);
        m_state = std::make_unique<WindowLayoutState>(workspaceWith(at("a")));
        m_actions = std::make_unique<FileActions>(m_fs, *m_queue, *m_state);
    }
    void cleanup()
    {
        m_fs->gate = false;
        m_actions.reset();
        m_queue.reset();
        m_state.reset();
        m_dir.reset();
    }

    // --- Each kind of step: undo gives the disk as it was, redo as it became, and again.

    void eachKind_data()
    {
        QTest::addColumn<QString>("action");
        for (const char *name :
             {"copy", "copy beside", "move", "move to another disk", "delete", "rename", "rename letter case",
              "rename folder", "new folder", "new folder with its name", "new file",
              "new file with its name", "copy replaces", "move replaces",
              "move to another disk replaces", "copy merges", "move merges", "move of the same file"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }
    void eachKind()
    {
        QFETCH(QString, action);
        QVERIFY(writeFile(at("a/1.txt"), "one"));
        QVERIFY(writeFile(at("a/2.txt"), "two"));
        QVERIFY(writeFile(at("a/folder/3.txt"), "three"));
        QVERIFY(writeFile(at("a/folder/deep/4.txt"), "four"));
        QVERIFY(QDir().mkpath(at("a/folder/empty")));
        const bool second = action.contains(QLatin1String("another disk"));
        const QString target = at(second ? "disk2" : "b");
        if (action.contains(QLatin1String("replaces")))
            QVERIFY(writeFile(target + QStringLiteral("/1.txt"), "the old one"));
        if (action.contains(QLatin1String("merges"))) {
            QVERIFY(writeFile(target + QStringLiteral("/folder/3.txt"), "the old three"));
            QVERIFY(writeFile(target + QStringLiteral("/folder/own.txt"), "own"));
        }
        if (action == QLatin1String("move of the same file")) {
            QCOMPARE(m_fs->copyFile(at("a/1.txt"), at("b/1.txt"), [](qint64) { return true; }).status,
                     platform::CopyStatus::Copied);
        }
        const QStringList sources{at("a/1.txt"), at("a/2.txt"), at("a/folder")};
        const Tree before = tree();
        ActionKind kind = ActionKind::Copy;
        qint64 objects = 5; // 4 files and the empty folder
        if (action == QLatin1String("copy beside")) {
            done(m_queue->addCopyBeside(sources));
        } else if (action.startsWith(QLatin1String("copy"))) {
            done(m_queue->add(TransferKind::Copy, sources, target));
        } else if (action.startsWith(QLatin1String("move"))) {
            kind = ActionKind::Move;
            if (!second && !action.contains(QLatin1String("merges")))
                objects = 3; // the folder goes whole
            done(m_queue->add(TransferKind::Move, sources, target));
        } else if (action == QLatin1String("delete")) {
            kind = ActionKind::Delete;
            objects = 3;
            done(m_queue->addDelete(sources, false));
        } else if (action.startsWith(QLatin1String("rename"))) {
            kind = ActionKind::Rename;
            objects = 1;
            const bool folder = action.endsWith(QLatin1String("folder"));
            const QString name = action.endsWith(QLatin1String("case")) ? QStringLiteral("1.TXT")
                                                                         : QStringLiteral("new name");
            QVERIFY(m_actions->rename(at(folder ? "a/folder" : "a/1.txt"), name).ok);
        } else if (action.startsWith(QLatin1String("new file"))) {
            kind = ActionKind::NewFile;
            objects = 1;
            const FileActionResult made = m_actions->createFile(at("a"), QStringLiteral("New file.txt"));
            QVERIFY(made.ok);
            if (action.endsWith(QLatin1String("name")))
                QVERIFY(m_actions->rename(made.path, QStringLiteral("notes.txt"), true).ok);
        } else {
            kind = ActionKind::NewFolder;
            objects = 1;
            const FileActionResult made = m_actions->createFolder(at("a"), QStringLiteral("New folder"));
            QVERIFY(made.ok);
            if (action.endsWith(QLatin1String("name")))
                QVERIFY(m_actions->rename(made.path, QStringLiteral("Photos"), true).ok);
        }
        const Tree after = tree();
        QVERIFY(after != before);
        QCOMPARE(history().undoSteps().size(), 1);
        QCOMPARE(history().next(false)->kind, kind);
        const ActionStep step = *history().next(false);
        QCOMPARE(step.files() + step.folders(), objects);

        for (int round = 0; round < 2; ++round) {
            TransferTaskInfo task = take(false);
            QCOMPARE(task.kind, TransferKind::Undo);
            QCOMPARE(reasons(task), QString());
            QCOMPARE(task.state, TransferState::Done);
            QCOMPARE(task.doneObjects(), objects);
            QCOMPARE(task.totalObjects, objects);
            QCOMPARE(tree(), before);
            QCOMPARE(history().undoSteps().size(), 0);
            QCOMPARE(history().redoSteps().size(), 1);

            task = take(true);
            QCOMPARE(task.kind, TransferKind::Redo);
            QCOMPARE(reasons(task), QString());
            QCOMPARE(task.doneObjects(), objects);
            QCOMPARE(tree(), after);
            QCOMPARE(history().undoSteps().size(), 1);
            QCOMPARE(history().redoSteps().size(), 0);
        }
    }

    void severalStepsInARow()
    {
        QVERIFY(writeFile(at("a/1.txt")));
        QList<Tree> trees{tree()};
        done(m_queue->add(TransferKind::Copy, {at("a/1.txt")}, at("b")));
        trees << tree();
        QVERIFY(m_actions->rename(at("b/1.txt"), QStringLiteral("2.txt")).ok);
        trees << tree();
        done(m_queue->add(TransferKind::Move, {at("b/2.txt")}, at("disk2")));
        trees << tree();
        done(m_queue->addDelete({at("disk2/2.txt")}, false));
        trees << tree();
        for (int i = 3; i >= 0; --i) {
            QCOMPARE(reasons(take(false)), QString());
            QCOMPARE(tree(), trees[i]);
        }
        QCOMPARE(history().prepare(false).state, StepRequest::State::Nothing);
        for (int i = 1; i <= 4; ++i) {
            QCOMPARE(reasons(take(true)), QString());
            QCOMPARE(tree(), trees[i]);
        }
        QCOMPARE(history().prepare(true).state, StepRequest::State::Nothing);
    }

    // --- What is recorded

    void onlyTheDonePartIsRecorded()
    {
        QVERIFY(writeFile(at("a/1.txt")));
        QVERIFY(writeFile(at("a/2.txt"), "new"));
        QVERIFY(writeFile(at("b/2.txt"), "older one"));
        const Tree before = tree();
        // One goes, one is skipped by the answer, one is not there.
        const quint64 id = m_queue->add(TransferKind::Copy, {at("a/1.txt"), at("a/2.txt"), at("a/none")}, at("b"));
        const TransferTaskInfo task = finish(id, ConflictOutcome::Existing);
        QCOMPARE(task.failures.size(), 1);
        QCOMPARE(history().undoSteps().size(), 1);
        QCOMPARE(history().next(false)->files(), 1);
        QCOMPARE(reasons(take(false)), QString());
        QCOMPARE(tree(), before);
    }

    void cancelledActionIsRecordedInPart()
    {
        QStringList sources;
        for (int i = 0; i < 4; ++i) {
            sources << at("a/%1.txt").arg(i);
            QVERIFY(writeFile(sources.last()));
        }
        const Tree before = tree();
        m_fs->calls = 0;
        m_fs->allowed = 2;
        m_fs->gate = true;
        const quint64 id = m_queue->addDelete(sources, false);
        QTRY_COMPARE_WITH_TIMEOUT(m_fs->calls.load(), 3, kWaitMs);
        m_queue->cancel(id);
        m_fs->gate = false;
        const TransferTaskInfo task = finish(id);
        QCOMPARE(task.state, TransferState::Cancelled);
        QCOMPARE(history().next(false)->files(), task.doneObjects());
        QVERIFY(task.doneObjects() < 4);
        QCOMPARE(reasons(take(false)), QString());
        QCOMPARE(tree(), before);
    }

    void failedActionIsNotRecorded()
    {
        const TransferTaskInfo task = finish(m_queue->add(TransferKind::Copy, {at("a/none")}, at("b")));
        QCOMPARE(task.failures.size(), 1);
        QVERIFY(history().undoSteps().isEmpty());
    }

    // Not a step, and it clears neither the steps nor what can be done again.
    void finalDeleteIsNotRecorded()
    {
        QVERIFY(writeFile(at("a/1.txt")));
        QVERIFY(writeFile(at("a/2.txt")));
        QVERIFY(m_actions->createFolder(at("b"), QStringLiteral("x")).ok);
        done(m_queue->add(TransferKind::Copy, {at("a/1.txt")}, at("b")));
        take(false);
        done(m_queue->addDelete({at("a/2.txt")}, true));
        QCOMPARE(history().undoSteps().size(), 1);
        QCOMPARE(history().redoSteps().size(), 1);
    }

    void fiftySteps()
    {
        QCOMPARE(ActionHistory::kMaxSteps, 50);
        for (int i = 0; i < 53; ++i)
            QVERIFY(m_actions->createFolder(at("a"), QStringLiteral("f%1").arg(i)).ok);
        QCOMPARE(history().undoSteps().size(), 50);
        QCOMPARE(history().undoSteps().first().name, QStringLiteral("f3"));
        QCOMPARE(history().undoSteps().last().name, QStringLiteral("f52"));
    }

    void newActionClearsRedo()
    {
        QVERIFY(m_actions->createFolder(at("a"), QStringLiteral("one")).ok);
        take(false);
        QCOMPARE(history().redoSteps().size(), 1);
        QVERIFY(m_actions->createFolder(at("a"), QStringLiteral("two")).ok);
        QCOMPARE(history().redoSteps().size(), 0);
        QCOMPARE(history().undoSteps().size(), 1);
    }

    // --- Checks before each object

    // The changed one stays and is named, the others go, nothing of it stays in the history.
    void changedObjectIsSkipped_data()
    {
        QTest::addColumn<bool>("move");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
    }
    void changedObjectIsSkipped()
    {
        QFETCH(bool, move);
        QStringList sources;
        for (int i = 0; i < 12; ++i) {
            sources << at("a/%1.txt").arg(i);
            QVERIFY(writeFile(sources.last()));
        }
        done(m_queue->add(move ? TransferKind::Move : TransferKind::Copy, sources, at("b")));
        QVERIFY(writeFile(at("b/5.txt"), "my new words"));
        const TransferTaskInfo task = take(false);
        QCOMPARE(task.doneObjects(), 11);
        QCOMPARE(task.totalObjects, 12);
        QCOMPARE(task.failures.size(), 1);
        QCOMPARE(task.failures[0].kind, TransferErrorKind::ChangedSince);
        QCOMPARE(task.failures[0].object(), at("b/5.txt"));
        QCOMPARE(readFile(at("b/5.txt")), QByteArray("my new words"));
        QCOMPARE(QDir(at("b")).entryList(QDir::Files).size(), 1);
        QCOMPARE(QDir(at("a")).entryList(QDir::Files).size(), move ? 11 : 12);
        QVERIFY(history().undoSteps().isEmpty());
        QCOMPARE(history().next(true)->files(), 11);
    }

    // The same size, another time.
    void touchedObjectIsSkipped()
    {
        QVERIFY(writeFile(at("a/1.txt"), "abc"));
        done(m_queue->add(TransferKind::Copy, {at("a/1.txt")}, at("b")));
        QFile file(at("b/1.txt"));
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-3600), QFileDevice::FileModificationTime));
        file.close();
        QCOMPARE(take(false).failures.value(0).kind, TransferErrorKind::ChangedSince);
        QCOMPARE(readFile(at("b/1.txt")), QByteArray("abc"));
    }

    void takenPlaceIsSkipped_data()
    {
        QTest::addColumn<QString>("action");
        QTest::newRow("move") << QStringLiteral("move");
        QTest::newRow("rename") << QStringLiteral("rename");
        QTest::newRow("delete") << QStringLiteral("delete");
    }
    void takenPlaceIsSkipped()
    {
        QFETCH(QString, action);
        QVERIFY(writeFile(at("a/1.txt"), "mine"));
        if (action == QLatin1String("move"))
            done(m_queue->add(TransferKind::Move, {at("a/1.txt")}, at("b")));
        else if (action == QLatin1String("rename"))
            QVERIFY(m_actions->rename(at("a/1.txt"), QStringLiteral("2.txt")).ok);
        else
            done(m_queue->addDelete({at("a/1.txt")}, false));
        QVERIFY(writeFile(at("a/1.txt"), "another"));
        const Tree before = tree();
        const TransferTaskInfo task = take(false);
        QCOMPARE(task.doneObjects(), 0);
        QCOMPARE(task.failures.value(0).kind, TransferErrorKind::PlaceTaken);
        QCOMPARE(tree(), before);
    }

    void missingThings()
    {
        // The object itself.
        QVERIFY(writeFile(at("a/1.txt")));
        done(m_queue->add(TransferKind::Copy, {at("a/1.txt")}, at("b")));
        QVERIFY(QFile::remove(at("b/1.txt")));
        QCOMPARE(take(false).failures.value(0).kind, TransferErrorKind::SourceMissing);
        // The folder it was in.
        QVERIFY(writeFile(at("a/sub/2.txt")));
        done(m_queue->add(TransferKind::Move, {at("a/sub/2.txt")}, at("b")));
        QVERIFY(QDir(at("a/sub")).removeRecursively());
        QCOMPARE(take(false).failures.value(0).kind, TransferErrorKind::PlaceMissing);
        QVERIFY(QFile::exists(at("b/2.txt")));
        // The Trash was emptied.
        done(m_queue->addDelete({at("a/1.txt")}, false));
        QVERIFY(QDir(at("trash")).removeRecursively());
        QCOMPARE(take(false).failures.value(0).kind, TransferErrorKind::NotInTrash);
    }

    void newFolderWithFilesStays()
    {
        QVERIFY(m_actions->createFolder(at("a"), QStringLiteral("x")).ok);
        QVERIFY(writeFile(at("a/x/1.txt")));
        const TransferTaskInfo task = take(false);
        QCOMPARE(task.failures.value(0).kind, TransferErrorKind::FolderNotEmpty);
        QCOMPARE(task.failures.value(0).object(), at("a/x"));
        QVERIFY(QFile::exists(at("a/x/1.txt")));
    }

    // Something was written into the new file: it stays.
    void newFileWithTextStays()
    {
        QVERIFY(m_actions->createFile(at("a"), QStringLiteral("x.txt")).ok);
        QVERIFY(writeFile(at("a/x.txt"), "my text"));
        QCOMPARE(take(false).failures.value(0).kind, TransferErrorKind::ChangedSince);
        QCOMPARE(readFile(at("a/x.txt")), QByteArray("my text"));
    }

    // A disk without a Trash: the question first; then it goes, and a redo makes it again.
    void newFileWithoutTrash()
    {
        m_fs->trash = false;
        QVERIFY(m_actions->createFile(at("a"), QStringLiteral("x.txt")).ok);
        const StepRequest request = history().prepare(false);
        QVERIFY(request.asks());
        QCOMPARE(request.files, 1);
        for (int round = 0; round < 2; ++round) {
            QCOMPARE(reasons(finish(history().start(history().prepare(false)))), QString());
            QVERIFY(!QFile::exists(at("a/x.txt")));
            QCOMPARE(reasons(take(true)), QString());
            QCOMPARE(readFile(at("a/x.txt")), QByteArray());
        }
        // Never over another file.
        QCOMPARE(reasons(finish(history().start(history().prepare(false)))), QString());
        QVERIFY(writeFile(at("a/x.txt"), "another"));
        QCOMPARE(take(true).failures.value(0).kind, TransferErrorKind::PlaceTaken);
        QCOMPARE(readFile(at("a/x.txt")), QByteArray("another"));
    }

    // A file added to a copied folder stays, with its folder; the copies go.
    void copiedFolderWithNewFile()
    {
        QVERIFY(writeFile(at("a/folder/1.txt")));
        QVERIFY(writeFile(at("a/folder/deep/2.txt")));
        done(m_queue->add(TransferKind::Copy, {at("a/folder")}, at("b")));
        QVERIFY(writeFile(at("b/folder/mine.txt"), "mine"));
        const TransferTaskInfo task = take(false);
        QCOMPARE(task.doneObjects(), 2);
        QCOMPARE(readFile(at("b/folder/mine.txt")), QByteArray("mine"));
        QCOMPARE(QDir(at("b/folder")).entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
                 QStringList{QStringLiteral("mine.txt")});
        QCOMPARE(reasons(take(true)), QString()); // and they come back beside it
        QVERIFY(QFile::exists(at("b/folder/deep/2.txt")) && QFile::exists(at("b/folder/mine.txt")));
    }

    // The unchanged copied folder goes to the Trash as one object, not file by file.
    void copiedFolderGoesWhole()
    {
        for (int i = 0; i < 5; ++i)
            QVERIFY(writeFile(at("a/folder/%1.txt").arg(i)));
        done(m_queue->add(TransferKind::Copy, {at("a/folder")}, at("b")));
        QCOMPARE(m_fs->trashed.load(), 0);
        QCOMPARE(take(false).doneObjects(), 5);
        QCOMPARE(m_fs->trashed.load(), 1);
    }

    // The old version is no longer in the Trash: the new one is not taken away.
    void replacedFileGoneFromTrash()
    {
        QVERIFY(writeFile(at("a/1.txt"), "new"));
        QVERIFY(writeFile(at("b/1.txt"), "older"));
        done(m_queue->add(TransferKind::Copy, {at("a/1.txt")}, at("b")));
        QVERIFY(QDir(at("trash")).removeRecursively());
        QCOMPARE(take(false).failures.value(0).kind, TransferErrorKind::ReplacedNotInTrash);
        QCOMPARE(readFile(at("b/1.txt")), QByteArray("new"));
    }

    // Redo checks the same: the source of the move was changed after the undo.
    void redoChecksToo()
    {
        QVERIFY(writeFile(at("a/1.txt"), "one"));
        done(m_queue->add(TransferKind::Move, {at("a/1.txt")}, at("b")));
        take(false);
        QVERIFY(writeFile(at("a/1.txt"), "changed"));
        const TransferTaskInfo task = take(true);
        QCOMPARE(task.failures.value(0).kind, TransferErrorKind::ChangedSince);
        QCOMPARE(readFile(at("a/1.txt")), QByteArray("changed"));
        QVERIFY(!QFile::exists(at("b/1.txt")));
    }

    // --- What can be done another time stays

    void refusedBySystemStays()
    {
        QVERIFY(writeFile(at("a/1.txt")));
        done(m_queue->add(TransferKind::Copy, {at("a/1.txt")}, at("b")));
        m_fs->refuseTrash = true;
        QCOMPARE(take(false).failures.value(0).kind, TransferErrorKind::CannotTrash);
        QCOMPARE(history().undoSteps().size(), 1);
        QCOMPARE(history().redoSteps().size(), 0);
        m_fs->refuseTrash = false;
        QCOMPARE(reasons(take(false)), QString());
        QVERIFY(!QFile::exists(at("b/1.txt")));
    }

    // Cancelled in the middle: both parts are steps. While it runs, another one is refused.
    void cancelledUndoAndBusy()
    {
        QStringList sources;
        for (int i = 0; i < 4; ++i) {
            sources << at("a/%1.txt").arg(i);
            QVERIFY(writeFile(sources.last()));
        }
        const Tree before = tree();
        done(m_queue->add(TransferKind::Move, sources, at("b")));
        const Tree after = tree();
        m_fs->calls = 0;
        m_fs->allowed = 2;
        m_fs->gate = true;
        const quint64 id = history().start(history().prepare(false));
        QVERIFY(id != 0);
        QTRY_COMPARE_WITH_TIMEOUT(m_fs->calls.load(), 3, kWaitMs);
        QCOMPARE(history().prepare(false).state, StepRequest::State::Busy);
        QCOMPARE(history().prepare(true).state, StepRequest::State::Busy);
        QCOMPARE(history().start(history().prepare(false)), 0u);
        m_queue->cancel(id);
        m_fs->gate = false;
        const TransferTaskInfo task = finish(id);
        QCOMPARE(task.state, TransferState::Cancelled);
        QCOMPARE(task.doneObjects(), 3);
        QCOMPARE(task.group(ResultGroup::Cancelled).files, 1);
        QCOMPARE(history().next(false)->files(), 1);
        QCOMPARE(history().next(true)->files(), 3);
        QCOMPARE(reasons(take(false)), QString());
        QCOMPARE(tree(), before);
        take(true);
        take(true);
        QCOMPARE(tree(), after);
    }

    // --- A disk without a Trash

    void noTrashAsksFirst()
    {
        m_fs->trash = false;
        QVERIFY(writeFile(at("a/1.txt")));
        QVERIFY(writeFile(at("a/folder/2.txt")));
        const Tree before = tree();
        done(m_queue->add(TransferKind::Copy, {at("a/1.txt"), at("a/folder")}, at("b")));
        const Tree after = tree();
        m_actions->setAsks(false, false); // "do not ask again" is about the Delete key
        const StepRequest request = history().prepare(false);
        QCOMPARE(request.state, StepRequest::State::Ready);
        QVERIFY(request.asks());
        QCOMPARE(request.forGood, (QStringList{at("b/1.txt"), at("b/folder")}));
        QCOMPARE(request.files, 2);
        const DeleteRequest question = FileActions::questionFor(request);
        QVERIFY(question.ask && question.forGood && !question.hasTrash && !question.mayStopAsking);
        QCOMPARE(tree(), after); // nothing before the answer

        const TransferTaskInfo task = finish(history().start(request));
        QCOMPARE(reasons(task), QString());
        QCOMPARE(tree(), before);
        QCOMPARE(m_fs->trashed.load(), 0);
        QCOMPARE(reasons(take(true)), QString()); // copied again from the originals
        QCOMPARE(tree(), after);
    }

    // Without the agreement the copies stay.
    void noTrashNeverWithoutAgreement()
    {
        m_fs->trash = false;
        QVERIFY(writeFile(at("a/1.txt")));
        done(m_queue->add(TransferKind::Copy, {at("a/1.txt")}, at("b")));
        const TransferTaskInfo task = finish(m_queue->addStep(*history().next(false), false, false));
        QCOMPARE(task.failures.value(0).kind, TransferErrorKind::NoTrash);
        QVERIFY(QFile::exists(at("b/1.txt")));
    }

    void noTrashMoveDoesNotAsk()
    {
        m_fs->trash = false;
        QVERIFY(writeFile(at("a/1.txt")));
        const Tree before = tree();
        done(m_queue->add(TransferKind::Move, {at("a/1.txt")}, at("b")));
        QVERIFY(!history().prepare(false).asks());
        take(false);
        QCOMPARE(tree(), before);
    }

    // The replaced file was deleted for good: taking the new one away would leave nothing.
    void noTrashReplaced()
    {
        m_fs->trash = false;
        QVERIFY(writeFile(at("a/1.txt"), "new"));
        QVERIFY(writeFile(at("b/1.txt"), "older"));
        done(m_queue->add(TransferKind::Copy, {at("a/1.txt")}, at("b")));
        const TransferTaskInfo task = finish(history().start(history().prepare(false)));
        QCOMPARE(task.failures.value(0).kind, TransferErrorKind::ReplacedForGood);
        QCOMPARE(readFile(at("b/1.txt")), QByteArray("new"));
    }

    // --- The window

    // A tab inside the renamed folder follows the undo.
    void tabsFollowUndoneRename()
    {
        QVERIFY(writeFile(at("a/folder/1.txt")));
        m_state->navigateActiveTab(PaneSide::Right, FolderTarget{at("a/folder")});
        QVERIFY(m_actions->rename(at("a/folder"), QStringLiteral("other")).ok);
        QCOMPARE(activeFolderPath(m_state->pane(PaneSide::Right)), at("a/other"));
        take(false);
        QCOMPARE(activeFolderPath(m_state->pane(PaneSide::Right)), at("a/folder"));
        take(true);
        QCOMPARE(activeFolderPath(m_state->pane(PaneSide::Right)), at("a/other"));
    }

    // Between disks: a folder whose files cannot come back is not left there empty, one that was
    // empty is.
    void foldersOfObjectsThatDidNotCome()
    {
        QVERIFY(writeFile(at("a/top/sub/1.txt")));
        QVERIFY(QDir().mkpath(at("a/top/empty")));
        done(m_queue->add(TransferKind::Move, {at("a/top")}, at("disk2")));
        QVERIFY(!QFile::exists(at("a/top")));
        QVERIFY(writeFile(at("disk2/top/sub/1.txt"), "changed"));
        const TransferTaskInfo task = take(false);
        QCOMPARE(task.failures.size(), 1);
        QVERIFY(QFileInfo(at("a/top/empty")).isDir());
        QVERIFY(!QFile::exists(at("a/top/sub")));
        QCOMPARE(readFile(at("disk2/top/sub/1.txt")), QByteArray("changed"));
    }

    // The real Trash of this machine: only on the CI machines, it is the user's otherwise.
    void realTrash()
    {
        if (!qEnvironmentVariableIsSet("CI"))
            QSKIP("puts objects into the real Trash: only on the CI machines");
        const auto fs = std::make_shared<LocalTransferFileSystem>();
        if (!fs->hasTrash(at("a")))
            QSKIP("the disk of the temporary folder has no Trash here");
        m_actions.reset();
        m_queue = std::make_unique<TransferQueue>(fs);
        m_actions = std::make_unique<FileActions>(fs, *m_queue, *m_state);
        QVERIFY(writeFile(at("a/duo-undo.txt"), "one"));
        QVERIFY(writeFile(at("a/duo-undo-folder/2.txt"), "two"));
        QVERIFY(writeFile(at("b/duo-undo.txt"), "the old one"));
        const QStringList sources{at("a/duo-undo.txt"), at("a/duo-undo-folder")};
        const Tree before = tree();
        done(m_queue->addDelete(sources, false));
        const Tree deleted = tree();
        QVERIFY(deleted != before);
        QCOMPARE(reasons(take(false)), QString());
        QCOMPARE(tree(), before);
        QCOMPARE(reasons(take(true)), QString());
        QCOMPARE(tree(), deleted);
        QCOMPARE(reasons(take(false)), QString());

        done(m_queue->add(TransferKind::Copy, sources, at("b")));
        const Tree copied = tree();
        QCOMPARE(reasons(take(false)), QString());
        QCOMPARE(tree(), before); // the replaced one is back from the Trash
        QCOMPARE(reasons(take(true)), QString());
        QCOMPARE(tree(), copied);
    }

private:
    QString at(const char *name) const { return m_root + QLatin1Char('/') + QString::fromUtf8(name); }
    ActionHistory &history() { return m_actions->history(); }

    // Everything but the Trash: files with their content, folders.
    Tree tree() const
    {
        Tree result;
        for (const char *top : {"a", "b", "disk2"}) {
            QDirIterator it(at(top), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                            QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QFileInfo info = it.nextFileInfo();
                result.insert(info.filePath().mid(m_root.size()),
                              info.isDir() ? QByteArray("(folder)") : readFile(info.filePath()));
            }
        }
        return result;
    }

    // Waits until the task ends and is announced; a question gets `answer`.
    TransferTaskInfo finish(quint64 id, ConflictOutcome answer = ConflictOutcome::Incoming)
    {
        QSignalSpy spy(m_queue.get(), &TransferQueue::taskFinished);
        const bool ended = QTest::qWaitFor(
            [&] {
                const std::optional<TransferTaskInfo> task = m_queue->task(id);
                if (task && task->question && task->question->asks() && !isFinishedTransferState(task->state))
                    m_queue->answer(id, ConflictAnswer::all(answer));
                return !spy.isEmpty() && spy.last().first().toULongLong() == id;
            },
            kWaitMs);
        if (!ended)
            qWarning("the task did not finish");
        return m_queue->task(id).value_or(TransferTaskInfo{});
    }
    // An action that has to work.
    void done(quint64 id)
    {
        const TransferTaskInfo task = finish(id);
        QCOMPARE(task.state, TransferState::Done);
        QCOMPARE(reasons(task), QString());
    }
    TransferTaskInfo take(bool redo)
    {
        const StepRequest request = history().prepare(redo);
        if (request.asks())
            qWarning("a question that was not expected");
        return finish(history().start(request));
    }
    static QString reasons(const TransferTaskInfo &task)
    {
        QStringList list;
        for (const TransferFailure &failure : task.failures)
            list << QStringLiteral("%1: %2 %3").arg(failure.object()).arg(int(failure.kind)).arg(failure.detail);
        return list.join(QLatin1String("; "));
    }

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_root;
    std::shared_ptr<FakeFileSystem> m_fs;
    std::unique_ptr<TransferQueue> m_queue;
    std::unique_ptr<WindowLayoutState> m_state;
    std::unique_ptr<FileActions> m_actions;
};

QTEST_GUILESS_MAIN(TestUndo)
#include "tst_undo.moc"
