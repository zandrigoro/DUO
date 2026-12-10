// Task 028: many objects at once, what does not fit in the Trash, long paths, names the target disk
// does not take, unfinished copies that stay behind, and the clusters of the target disk.

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSettings>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>

#include "duo/core/actions/file_actions.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/platform/directory_lister.h"
#include "duo/core/targets/path_set.h"
#include "duo/core/transfers/transfer_queue.h"
#include "test_support.h"

using namespace duo::core;
using namespace duo::tests;
using platform::CopyResult;
using platform::CopyStatus;
using platform::LocalTransferFileSystem;
using platform::NameRules;
using Kind = TransferErrorKind;

namespace {

constexpr int kWaitMs = 30000;

// The local disks with a Trash of our own (a folder), which may have a limit.
class FakeFileSystem : public LocalTransferFileSystem
{
public:
    bool hasTrash(const QString &) override { return true; }
    std::optional<qint64> trashLimit(const QString &) override { return limit; }
    bool trashTakesPath(const QString &path) override { return path.size() <= longestForTrash; }
    bool moveToTrash(const QString &path, QString *detail, QString *where) override
    {
        const QString to = QDir(trashFolder).filePath(QString::number(trashed++));
        if (where)
            *where = to;
        return LocalTransferFileSystem::rename(path, to, detail);
    }
    bool restoreFromTrash(const QString &where, const QString &to, QString *detail) override
    {
        return LocalTransferFileSystem::rename(where, to, detail);
    }
    QString volumeId(const QString &path) override
    {
        return isOther(path) ? QStringLiteral("other") : QStringLiteral("first");
    }
    bool rename(const QString &from, const QString &to, QString *detail) override
    {
        if (keepsTemporary && from.endsWith(QLatin1String(".tmp")))
            return false;
        return isOther(from) == isOther(to) && LocalTransferFileSystem::rename(from, to, detail);
    }
    NameRules nameRules(const QString &folder) override
    {
        return rules ? *rules : LocalTransferFileSystem::nameRules(folder);
    }
    qint64 clusterBytes(const QString &) override { return cluster; }
    std::optional<qint64> freeBytes(const QString &folder) override
    {
        return free ? free : LocalTransferFileSystem::freeBytes(folder);
    }
    QString realPath(const QString &path) override
    {
        ++realPaths;
        return LocalTransferFileSystem::realPath(path);
    }
    CopyResult copyFile(const QString &source, const QString &target,
                        const platform::CopyBlockCallback &onBlock) override
    {
        if (copiesFail) {
            CopyResult refused;
            refused.status = CopyStatus::ReadFailed;
            refused.detail = QStringLiteral("refused");
            return refused;
        }
        CopyResult result = LocalTransferFileSystem::copyFile(source, target, onBlock);
        if (!unplugAs.isEmpty()) { // the disk goes away with the unfinished file on it
            const QString folder = QFileInfo(target).absolutePath();
            if (!QDir().rename(folder, unplugAs))
                qWarning("the folder could not go away");
            unplugAs.clear();
            result.status = CopyStatus::WriteFailed;
            result.detail = QStringLiteral("gone");
        }
        return result;
    }
    bool removeFile(const QString &path, QString *detail) override
    {
        if (keepsTemporary && path.endsWith(QLatin1String(".tmp")))
            return false;
        return LocalTransferFileSystem::removeFile(path, detail);
    }
    bool isOther(const QString &path) const { return !other.isEmpty() && path.startsWith(other); }

    QString trashFolder;
    std::atomic<int> trashed = 0;
    std::atomic<int> realPaths = 0;
    QString other; // what is in it is on another disk
    QString unplugAs;
    std::atomic<bool> copiesFail = false;
    bool keepsTemporary = false; // an unfinished copy can neither get its name nor go
    std::optional<qint64> limit;
    qsizetype longestForTrash = 100000;
    std::optional<qint64> free;
    std::optional<NameRules> rules;
    qint64 cluster = 0;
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

// The names as the folder has them, also those Qt cannot open.
QStringList listed(const QString &folder)
{
    QList<FolderItem> items;
    platform::listDirectory(folder, items, 1000, [](qsizetype) { return false; });
    QStringList names;
    for (const FolderItem &item : std::as_const(items))
        names << item.name;
    names.sort();
    return names;
}

Workspace workspaceWith(const QString &path)
{
    const auto pane = [&path] {
        TabSet set;
        set.tabs.emplace_back(FolderTarget{path});
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane();
    workspace.right = pane();
    return workspace;
}

} // namespace

class TestHardening : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        m_root = QFileInfo(m_dir->path()).canonicalFilePath();
        for (const char *name : {"a", "b", "trash"})
            QVERIFY(QDir().mkpath(at(name)));
        m_fs = std::make_shared<FakeFileSystem>();
        m_fs->trashFolder = at("trash");
        use(m_fs);
    }
    void cleanup()
    {
        m_actions.reset();
        m_queue.reset();
        m_state.reset();
        // Names that Qt cannot remove by itself on Windows.
        for (const char *folder : {"a", "b"}) {
            for (const QString &name : listed(at(folder))) {
                LocalTransferFileSystem().removeFile(at(folder) + QLatin1Char('/') + name, nullptr);
            }
        }
        m_dir.reset();
    }

    // ---------------------------------------------------------------- many paths

    void pathSet()
    {
        const PathSet set(QStringList{QStringLiteral("/d/one"), QStringLiteral("/d/two"), QStringLiteral("/e/x/three")});
        QVERIFY(set.holds(QStringLiteral("/d/one")));
        QVERIFY(set.holds(QStringLiteral("/d/one/deep/er")));
        QVERIFY(!set.holds(QStringLiteral("/d")));
        QVERIFY(!set.holds(QStringLiteral("/d/one more")));
        QVERIFY(!set.holds(QStringLiteral("/d/on")));
        QVERIFY(set.touches(QStringLiteral("/d")));
        QVERIFY(set.touches(QStringLiteral("/e")));
        QVERIFY(set.touches(QStringLiteral("/")));
        QVERIFY(!set.touches(QStringLiteral("/d/three")));
        QVERIFY(!set.touches(QStringLiteral("/f")));
        QCOMPARE(set.holds(QStringLiteral("/D/ONE")), !isLinux());

        const auto other = [](const char *path) { return PathSet(QStringList{QString::fromLatin1(path)}); };
        QVERIFY(set.touches(other("/d/two")));
        QVERIFY(set.touches(other("/d/two/inside")));
        QVERIFY(set.touches(other("/e/x")));
        QVERIFY(!set.touches(other("/d/three")));
        QVERIFY(!set.touches(PathSet()));
        QVERIFY(!PathSet().touches(QStringLiteral("/d")));


        const PathSet oneFolder =
            PathSet::ofFolder(QStringLiteral("/d"), {QStringLiteral("/d/two"), QStringLiteral("/d/one")});
        QVERIFY(oneFolder.holds(QStringLiteral("/d/one/deep")));
        QVERIFY(!oneFolder.holds(QStringLiteral("/d/three")));
        QVERIFY(oneFolder.touches(set));
        QVERIFY(oneFolder.sameAs(PathSet(QStringList{QStringLiteral("/d/one"), QStringLiteral("/d/two")})));
        QVERIFY(PathSet::ofFolder(QStringLiteral("/d"), {}).isEmpty());

        const PathSet again(QStringList{QStringLiteral("/d/two"), QStringLiteral("/e/x/three"), QStringLiteral("/d/one")});
        QVERIFY(set.sameAs(again));
        QVERIFY(!set.sameAs(other("/d/two")));
        PathSet both = other("/d/one");
        both.add(other("/d/two"));
        both.add(other("/e/x/three"));
        QVERIFY(both.sameAs(set));
        QVERIFY(both.holds(QStringLiteral("/d/two")));
    }

    // A root is an object too (a step of the history in it).
    void pathSetOfARoot_data()
    {
        QTest::addColumn<QString>("root");
        QTest::newRow("/") << QStringLiteral("/");
        if (isWindows()) // elsewhere "C:/" is no root but a folder "C:" in the current one
            QTest::newRow("C:/") << QStringLiteral("C:/");
    }
    void pathSetOfARoot()
    {
        QFETCH(QString, root);
        const PathSet set(QStringList{root});
        QVERIFY2(set.holds(root), qPrintable(root));
        QVERIFY2(set.holds(root + QStringLiteral("a")), qPrintable(root));
        QVERIFY2(set.holds(root + QStringLiteral("a/b")), qPrintable(root));
        const PathSet inRoot(QStringList{root + QStringLiteral("a")});
        QVERIFY2(inRoot.holds(root + QStringLiteral("a/b")), qPrintable(root));
        QVERIFY2(inRoot.touches(root) && inRoot.touches(set) && set.touches(inRoot), qPrintable(root));
        QVERIFY2(!inRoot.holds(root + QStringLiteral("b")), qPrintable(root));
        if (isWindows())
            QVERIFY2(!PathSet(QStringList{QStringLiteral("C:/")}).touches(QStringLiteral("D:/a")), "D:/");
    }

    // Linux and macOS allow "Notes:", which is no disk.
    void pathSetOfAFolderWithAColon()
    {
        const PathSet set(QStringList{QStringLiteral("/d/Notes:/one")});
        QVERIFY(set.holds(QStringLiteral("/d/Notes:/one")));
        QVERIFY(set.holds(QStringLiteral("/d/Notes:/one/deep")));
        QVERIFY(!set.holds(QStringLiteral("/d/Notes:/two")));
        QVERIFY(set.touches(QStringLiteral("/d/Notes:")));
        QVERIFY(PathSet(QStringList{QStringLiteral("/d/Notes:")}).holds(QStringLiteral("/d/Notes:/one")));
    }

    // The window asks the disk about the folders, never about each of the objects.
    void manyObjectsAskTheDiskOnce()
    {
        QStringList names;
        for (int i = 0; i < 20000; ++i)
            names << QStringLiteral("file %1").arg(i);
        const DeleteRequest request = m_actions->prepareDelete(at("a"), names, false, 7);
        QCOMPARE(request.paths.size(), names.size());
        QCOMPARE(request.folders, 7);
        QCOMPARE(request.files, names.size() - 7);

        // One task runs, so the next ones only wait in the queue.
        m_fs->limit = 1;
        QVERIFY(writeFile(at("b/large"), "12"));
        const quint64 first = m_queue->addDelete({at("b/large")}, false);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(first)->trashQuestion, kWaitMs);
        m_fs->realPaths = 0;
        const quint64 copy = m_queue->add(TransferKind::Copy, request.paths, at("b/large"), 7);
        QVERIFY(m_queue->task(copy)->waitsForFolders);
        QVERIFY2(m_fs->realPaths <= 2, qPrintable(QString::number(m_fs->realPaths)));
        QCOMPARE(m_queue->task(copy)->folderCount, 7);
        QCOMPARE(m_queue->task(copy)->fileCount, names.size() - 7);
        QStringList turned = request.paths; // the same objects in another order: the same task
        std::reverse(turned.begin(), turned.end());
        QCOMPARE(m_queue->add(TransferKind::Copy, turned, at("b/large"), 7), 0);
        QVERIFY2(m_fs->realPaths <= 4, qPrintable(QString::number(m_fs->realPaths)));
        m_queue->cancelAll();
    }

    // "Повторити" takes the objects that failed, each once, and does not look at very many of them in
    // the window's thread (task 029).
    void retryOfMany()
    {
        constexpr int kFiles = 150;
        QStringList sources{at("a/folder")};
        QVERIFY(writeFile(at("a/folder/inside")));
        for (int i = 0; i < kFiles; ++i) {
            sources << at("a/") + QString::number(i);
            QVERIFY(writeFile(sources.last()));
        }
        m_fs->copiesFail = true;
        const quint64 id = m_queue->add(TransferKind::Copy, sources, at("b"), 1);
        QVERIFY(m_queue->task(id)->kindsKnown);
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->task(id)->state, TransferState::Done, kWaitMs);
        QCOMPARE(m_queue->task(id)->failures.size(), kFiles + 1);
        m_fs->copiesFail = false;
        m_queue->retryFailed(id);
        TransferTaskInfo task = *m_queue->task(id);
        QVERIFY(!task.kindsKnown);
        QCOMPARE(task.items.size(), kFiles + 1);
        QCOMPARE(task.fileCount, kFiles + 1);
        QVERIFY(task.failures.isEmpty() && task.counting);
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->task(id)->state, TransferState::Done, kWaitMs);
        task = *m_queue->task(id);
        QVERIFY(task.kindsKnown && task.failures.isEmpty());
        QCOMPARE(task.doneObjects(), kFiles + 1);
        QCOMPARE(readFile(at("b/folder/inside")), QByteArray("x"));
    }

    // A link to nothing inside a folder, and a hidden file: each is an object like the others.
    void brokenLinkInAFolder()
    {
        QVERIFY(writeFile(at("a/folder/.hidden")) && QDir().mkpath(at("gone")));
        QVERIFY(makeFolderAlias(at("gone"), at("a/folder/link")));
        QVERIFY(QDir().rmdir(at("gone")));
        const quint64 id = m_queue->add(TransferKind::Copy, {at("a/folder")}, at("b"));
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->task(id)->state, TransferState::Done, kWaitMs);
        QVERIFY(m_queue->task(id)->failures.isEmpty());
        QCOMPARE(m_queue->task(id)->totalFiles, 2);
        const QFileInfo link(at("b/folder/link"));
        QVERIFY(link.isSymbolicLink() || link.isJunction());
        QVERIFY(QFileInfo::exists(at("b/folder/.hidden")));
    }

    // ---------------------------------------------------------------- too large for the Trash

    void tooLargeForTrash_data()
    {
        QTest::addColumn<bool>("agrees");
        QTest::newRow("yes") << true;
        QTest::newRow("no") << false;
    }
    void tooLargeForTrash()
    {
        QFETCH(bool, agrees);
        m_fs->limit = 10;
        QVERIFY(writeFile(at("a/fits"), QByteArray(10, 'x')));
        QVERIFY(writeFile(at("a/large"), QByteArray(11, 'x')));
        QVERIFY(writeFile(at("a/folder/1"), QByteArray(6, 'x'))); // only together too large
        QVERIFY(writeFile(at("a/folder/deep/2"), QByteArray(6, 'x')));
        QVERIFY(writeFile(at("a/small folder/3"), QByteArray(6, 'x')));
        const QStringList names = listed(at("a"));

        const DeleteRequest request = m_actions->prepareDelete(at("a"), names, false);
        QVERIFY(!request.ask); // known only when the task has looked
        const quint64 id = m_actions->startDelete(request);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->trashQuestion, kWaitMs);
        const TransferTaskInfo waiting = *m_queue->task(id);
        QCOMPARE(waiting.state, TransferState::DecisionNeeded);
        QStringList asked = waiting.trashQuestion->paths;
        asked.sort();
        QCOMPARE(asked, (QStringList{at("a/folder"), at("a/large")}));
        QCOMPARE(waiting.trashQuestion->files, 1);
        QCOMPARE(waiting.trashQuestion->folders, 1);
        QCOMPARE(listed(at("a")), names); // nothing goes before the answer
        const DeleteRequest question = FileActions::questionFor(waiting);
        QVERIFY(question.tooLarge && question.hasRest && !question.mayStopAsking);

        if (!agrees) {
            m_queue->cancel(id);
            QVERIFY(!m_queue->task(id)->trashQuestion);
            QVERIFY(!m_queue->agreeToDelete(id)); // too late
            const TransferTaskInfo task = done(id);
            QCOMPARE(task.state, TransferState::Cancelled);
            QCOMPARE(task.group(ResultGroup::Cancelled).objects(), 4);
            QCOMPARE(listed(at("a")), names);
            QCOMPARE(readFile(at("a/folder/deep/2")).size(), 6);
            QCOMPARE(m_fs->trashed.load(), 0);
            QVERIFY(!m_actions->history().next(false));
            return;
        }
        QVERIFY(m_queue->agreeToDelete(id));
        QVERIFY(!m_queue->agreeToDelete(id)); // once
        const TransferTaskInfo task = done(id);
        QCOMPARE(task.state, TransferState::Done);
        QVERIFY(task.failures.isEmpty());
        QCOMPARE(listed(at("a")), QStringList());
        QCOMPARE(m_fs->trashed.load(), 2); // the rest
        QCOMPARE(task.group(ResultGroup::Done).files, 1);
        QCOMPARE(task.group(ResultGroup::Done).folders, 1);
        QCOMPARE(task.group(ResultGroup::DeletedForGood).files, 1);
        QCOMPARE(task.group(ResultGroup::DeletedForGood).folders, 1);
        QCOMPARE(task.doneObjects(), task.totalObjects);
        QCOMPARE(task.doneFiles, task.totalFiles);

        // Ctrl+Z brings back what is in the Trash.
        const TransferTaskInfo undone = done(m_actions->history().start(m_actions->history().prepare(false)));
        QVERIFY(undone.failures.isEmpty());
        QCOMPARE(listed(at("a")), (QStringList{QStringLiteral("fits"), QStringLiteral("small folder")}));
    }

    // What fits is not asked about, and Shift+Delete has asked its own question already.
    void noQuestionWhenNotNeeded()
    {
        m_fs->limit = 10;
        QVERIFY(writeFile(at("a/fits"), QByteArray(10, 'x')));
        QCOMPARE(done(m_queue->addDelete({at("a/fits")}, false)).group(ResultGroup::Done).files, 1);
        QVERIFY(writeFile(at("a/large"), QByteArray(11, 'x')));
        QCOMPARE(done(m_queue->addDelete({at("a/large")}, true)).group(ResultGroup::Done).files, 1);
    }

    // Nothing else of DUO lets the Recycle Bin delete a file for good.
    void replacedAndUndoneStayWhenTooLarge()
    {
        QVERIFY(writeFile(at("a/1"), "new"));
        QVERIFY(writeFile(at("b/1"), QByteArray(11, 'o')));
        m_fs->limit = 10;
        const quint64 id = m_queue->add(TransferKind::Copy, {at("a/1")}, at("b"));
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->question, kWaitMs);
        QVERIFY(m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::Incoming)));
        const TransferTaskInfo task = done(id);
        QCOMPARE(task.failures.size(), 1);
        QCOMPARE(task.failures.first().kind, Kind::TooLargeForTrash);
        QCOMPARE(readFile(at("b/1")), QByteArray(11, 'o'));
        QCOMPARE(listed(at("b")).size(), 1); // no temporary file

        QVERIFY(writeFile(at("a/2"), QByteArray(11, 'x')));
        QVERIFY(done(m_queue->add(TransferKind::Copy, {at("a/2")}, at("b"))).failures.isEmpty());
        const TransferTaskInfo undone = done(m_actions->history().start(m_actions->history().prepare(false)));
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures.first().kind, Kind::TooLargeForTrash);
        QVERIFY(QFile::exists(at("b/2")));
    }

    void limitOfThisSystem()
    {
        LocalTransferFileSystem fs;
        const std::optional<qint64> limit = fs.trashLimit(m_root);
        if (isWindows())
            QVERIFY(limit && *limit > 0);
        else
            QVERIFY(!limit);
        QVERIFY(fs.clusterBytes(m_root) >= 512);
    }

    // The real Recycle Bin with room for 1 MB (the user's own setting of the disk, in the registry).
    void realSmallRecycleBin()
    {
        if (!isWindows())
            QSKIP("only the Recycle Bin of Windows has a limit");
        if (!qEnvironmentVariableIsSet("CI"))
            QSKIP("changes the size of the real Recycle Bin: only on the CI machines");
        auto fs = std::make_shared<LocalTransferFileSystem>();
        if (!fs->hasTrash(m_root))
            QSKIP("the disk of the temporary folder has no Recycle Bin here");
        const QString device = QString::fromLatin1(QStorageInfo(m_root).device()); // "\\?\Volume{...}\"
        const QString volume = device.mid(device.indexOf(QLatin1Char('{'))).chopped(1);
        QSettings bin(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\"
                                     "BitBucket\\Volume\\")
                          + volume,
                      QSettings::NativeFormat);
        const QVariant before = bin.value(QStringLiteral("MaxCapacity"));
        bin.setValue(QStringLiteral("MaxCapacity"), 1);
        bin.sync();
        const auto restore = qScopeGuard([&bin, &before] {
            if (before.isValid())
                bin.setValue(QStringLiteral("MaxCapacity"), before);
            else
                bin.remove(QStringLiteral("MaxCapacity"));
        });
        QCOMPARE(fs->trashLimit(m_root), std::optional<qint64>(1024 * 1024));

        // What the system itself does with a file that is too large, without the question.
        QVERIFY(writeFile(at("a/straight.bin"), QByteArray(3 * 1024 * 1024, 'x')));
        QString detail;
        QString where;
        const bool taken = fs->moveToTrash(at("a/straight.bin"), &detail, &where);
        qInfo("3 MB straight to a bin of 1 MB: taken %d, still there %d, in the bin %d, \"%s\"", taken,
              QFile::exists(at("a/straight.bin")), !where.isEmpty() && QFile::exists(where), qPrintable(detail));

        use(fs);
        QVERIFY(writeFile(at("a/large.bin"), QByteArray(3 * 1024 * 1024, 'x')));
        QVERIFY(writeFile(at("a/small.txt")));
        const quint64 id = m_queue->addDelete({at("a/large.bin"), at("a/small.txt")}, false);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->trashQuestion, kWaitMs);
        QCOMPARE(m_queue->task(id)->trashQuestion->paths, QStringList{at("a/large.bin")});
        QVERIFY(QFile::exists(at("a/small.txt")));
        QVERIFY(m_queue->agreeToDelete(id));
        const TransferTaskInfo task = done(id);
        QVERIFY2(task.failures.isEmpty(), qPrintable(task.failures.value(0).detail));
        QCOMPARE(task.group(ResultGroup::DeletedForGood).files, 1);
        QCOMPARE(task.group(ResultGroup::Done).files, 1);
        QVERIFY(!QFile::exists(at("a/large.bin")));
        QCOMPARE(task.journal.size(), 1);
        QVERIFY(QFile::exists(task.journal.first().trashed));
        QVERIFY(fs->restoreFromTrash(task.journal.first().trashed, at("a/small.txt"), &detail));
    }

    // ---------------------------------------------------------------- long paths

    void longPath()
    {
        // Folders of 50 characters, until every path in the last one is longer than 300.
        QString deep = at("a");
        QString deepTarget = at("b");
        while (deep.size() < 300) {
            const QString name = QLatin1Char('/') + QString(50, QLatin1Char('d'));
            deep += name;
            deepTarget += name;
        }
        QVERIFY(QDir().mkpath(deep));
        QVERIFY(QDir().mkpath(deepTarget));
        const auto in = [](const QString &folder, const char *name) {
            return folder + QLatin1Char('/') + QString::fromLatin1(name);
        };
        QVERIFY(writeFile(in(deep, "1.txt"), "one"));
        QVERIFY(writeFile(in(deep, "folder/2.txt"), "two"));
        const QStringList both{QStringLiteral("1.txt"), QStringLiteral("folder")};
        QCOMPARE(listed(deep), both);

        const auto undo = [this] {
            const TransferTaskInfo task = done(m_actions->history().start(m_actions->history().prepare(false)));
            return task.failures.isEmpty() && task.doneObjects() > 0;
        };
        const auto run = [this](quint64 id) {
            const TransferTaskInfo task = done(id);
            if (!task.failures.isEmpty())
                qWarning("%s: %s", qPrintable(task.failures.first().object()), qPrintable(task.failures.first().detail));
            return task.state == TransferState::Done && task.failures.isEmpty();
        };
        const QStringList sources{in(deep, "1.txt"), in(deep, "folder")};

        QVERIFY(run(m_queue->add(TransferKind::Copy, sources, deepTarget)));
        QCOMPARE(readFile(in(deepTarget, "folder/2.txt")), "two");
        QVERIFY(undo());
        QCOMPARE(listed(deepTarget), QStringList());

        for (const bool anotherDisk : {false, true}) {
            m_fs->other = anotherDisk ? at("b") : QString();
            QVERIFY(run(m_queue->add(TransferKind::Move, sources, deepTarget)));
            QCOMPARE(listed(deep), QStringList());
            QCOMPARE(readFile(in(deepTarget, "1.txt")), "one");
            QVERIFY(undo());
            QCOMPARE(listed(deep), both);
            QCOMPARE(listed(deepTarget), QStringList());
        }
        m_fs->other.clear();

        for (const QString &path : sources) {
            const QString name = QStringLiteral("new name");
            const FileActionResult renamed = m_actions->rename(path, name);
            QVERIFY2(renamed.ok, qPrintable(renamed.detail));
            QVERIFY(listed(deep).contains(name));
            QVERIFY(undo());
            QCOMPARE(listed(deep), both);
        }
        QVERIFY(m_actions->createFolder(deep, QStringLiteral("made")).ok);
        QVERIFY(m_actions->createFile(deep, QStringLiteral("made.txt")).ok);
        QVERIFY(undo());
        QVERIFY(undo());

        QVERIFY(run(m_queue->addDelete(sources, false)));
        QCOMPARE(listed(deep), QStringList());
        QVERIFY(undo());
        QCOMPARE(readFile(in(deep, "folder/2.txt")), "two");
        QVERIFY(run(m_queue->addDelete(sources, true)));
        QCOMPARE(listed(deep), QStringList());
    }

    // The system's own Trash. The Recycle Bin takes a long path only by its 8.3 form, which many
    // disks do not keep: then DUO asks, and nothing goes before the answer (028-fix-1).
    void longPathToTheRealTrash()
    {
        if (!qEnvironmentVariableIsSet("CI"))
            QSKIP("puts objects into the real Trash: only on the CI machines");
        auto fs = std::make_shared<LocalTransferFileSystem>();
        if (!fs->hasTrash(m_root))
            QSKIP("the disk of the temporary folder has no Trash here");
        use(fs);
        QString deep = at("a/top"); // a short path with a long one inside
        while (deep.size() < 300)
            deep += QLatin1Char('/') + QString(50, QLatin1Char('d'));
        const QString inside = deep + QStringLiteral("/1.txt");
        const QString alone = deep + QStringLiteral("/2.txt");
        QVERIFY(writeFile(inside, "one"));
        QVERIFY(writeFile(alone, "two"));
        QVERIFY(writeFile(at("a/short.txt"), "short"));
        const bool takes = fs->trashTakesPath(alone);
        if (isWindows()) {
            const QSettings system(QStringLiteral("HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Control\\FileSystem"),
                                   QSettings::NativeFormat);
            qInfo("LongPathsEnabled %s, disk %s, the Recycle Bin takes %d characters: %s",
                  qPrintable(system.value(QStringLiteral("LongPathsEnabled"), QStringLiteral("not set")).toString()),
                  qPrintable(QStorageInfo(m_root).rootPath()), int(alone.size()), takes ? "yes" : "no");
        } else {
            QVERIFY(takes);
        }

        const auto remove = [this, takes](const QStringList &paths, qsizetype tooLong) {
            const quint64 id = m_queue->addDelete(paths, false);
            if (!takes) {
                if (!QTest::qWaitFor([&] { return m_queue->task(id)->trashQuestion.has_value(); }, kWaitMs))
                    qWarning("no question");
                const TrashQuestion question = m_queue->task(id)->trashQuestion.value_or(TrashQuestion());
                const bool right = question.tooLong && !question.tooLarge && question.paths.size() == tooLong;
                for (const QString &path : paths) {
                    if (!right || !QFileInfo::exists(path))
                        qWarning("the question is wrong or came too late: %s", qPrintable(path));
                }
                m_queue->agreeToDelete(id);
            }
            return done(id);
        };
        // What says that it is in the Trash is there, and comes back by Ctrl+Z.
        for (const QStringList &paths : {QStringList{alone}, QStringList{at("a/top"), at("a/short.txt")}}) {
            const TransferTaskInfo task = remove(paths, 1);
            QVERIFY2(task.failures.isEmpty(), qPrintable(task.failures.value(0).detail));
            QCOMPARE(task.group(ResultGroup::DeletedForGood).objects(), takes ? 0 : 1);
            QCOMPARE(task.group(ResultGroup::Done).objects(), paths.size() - (takes ? 0 : 1));
            for (const QString &path : paths)
                QVERIFY2(!QFileInfo::exists(path), qPrintable(path));
            for (const DoneObject &object : task.journal) {
                if (object.trashed.isEmpty())
                    continue; // the system does not tell
                QVERIFY2(QFileInfo::exists(object.trashed), qPrintable(object.trashed));
                QString detail;
                QVERIFY2(fs->restoreFromTrash(object.trashed, object.path, &detail), qPrintable(detail));
                QVERIFY(QFileInfo::exists(object.path));
            }
        }
    }

    // The same question on every system, with a Trash that takes no long path.
    void tooLongForTrash()
    {
        m_fs->limit = 1000;
        m_fs->longestForTrash = at("a/a folder/inside").size();
        QVERIFY(writeFile(at("a/a folder/inside")));
        QVERIFY(writeFile(at("a/b folder/inside too")));
        QVERIFY(writeFile(at("a/c folder/another folder/x")));
        QVERIFY(writeFile(at("a/the file with the long name")));
        const QStringList names = listed(at("a"));
        const auto ask = [&] {
            const quint64 id = m_actions->startDelete(m_actions->prepareDelete(at("a"), names, false));
            return QTest::qWaitFor([&] { return m_queue->task(id)->trashQuestion.has_value(); }, kWaitMs) ? id : 0;
        };
        const quint64 refused = ask();
        QVERIFY(refused != 0);
        const DeleteRequest question = FileActions::questionFor(*m_queue->task(refused));
        QVERIFY(question.tooLong && !question.tooLarge && question.hasRest);
        QCOMPARE(question.paths.size(), 3);
        m_queue->cancel(refused);
        QCOMPARE(done(refused).state, TransferState::Cancelled);
        QCOMPARE(listed(at("a")), names);

        m_fs->limit = 5; // now one is too large as well
        QVERIFY(writeFile(at("a/a folder/inside"), "123456"));
        const quint64 agreed = ask();
        QVERIFY(agreed != 0);
        QVERIFY(m_queue->task(agreed)->trashQuestion->tooLarge && m_queue->task(agreed)->trashQuestion->tooLong);
        QVERIFY(m_queue->agreeToDelete(agreed));
        QVERIFY(done(agreed).failures.isEmpty());
        QCOMPARE(listed(at("a")), QStringList());
    }

    // A file that would be replaced stays when the Trash does not take its path.
    void replacedStaysWhenTooLong()
    {
        QVERIFY(writeFile(at("a/1"), "new"));
        QVERIFY(writeFile(at("b/1"), "the old one"));
        m_fs->longestForTrash = 1;
        const quint64 id = m_queue->add(TransferKind::Copy, {at("a/1")}, at("b"));
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->question, kWaitMs);
        QVERIFY(m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::Incoming)));
        const TransferTaskInfo task = done(id);
        QCOMPARE(task.failures.size(), 1);
        QCOMPARE(task.failures.first().kind, Kind::PathTooLongForTrash);
        QVERIFY(!task.canRetry());
        QCOMPARE(readFile(at("b/1")), "the old one");
    }

    // The unfinished copy of a file with the longest name has a name the disk takes too.
    void longestName()
    {
        const bool bytes = isLinux();
        const QString name = QString(bytes ? 127 : 255, QChar(0x0436)); // "ж": two bytes in UTF-8
        if (!writeFile(at("a/") + name, "long"))
            QSKIP("this disk does not take the name");
        const TransferTaskInfo task = done(m_queue->add(TransferKind::Copy, {at("a/") + name}, at("b")));
        QVERIFY2(task.failures.isEmpty(), qPrintable(task.failures.value(0).detail));
        QCOMPARE(readFile(at("b/") + name), "long");
        // " (2)" makes it too long: that copy fails, nothing is cut.
        const TransferTaskInfo second = done(m_queue->addCopyBeside({at("a/") + name}));
        QCOMPARE(second.failures.size(), 1);
        QCOMPARE(second.failures.first().kind, Kind::NameNotAllowed);
        QCOMPARE(listed(at("a")).size(), 1);
    }

    // ---------------------------------------------------------------- names

    void badNames_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<NameRules>("rules");
        for (const char c : {':', '*', '?', '"', '<', '>', '|', '\\'})
            QTest::addRow("character %d", c) << QStringLiteral("a%1b").arg(QLatin1Char(c)) << NameRules::Windows;
        for (const char *name : {"dot.", "space ", "CON", "nul.txt", "COM1"})
            QTest::newRow(name) << QString::fromLatin1(name) << NameRules::Windows;
        QTest::newRow("256 characters") << QString(256, QLatin1Char('n')) << NameRules::Windows;
        QTest::newRow("256 characters, macOS") << QString(256, QLatin1Char('n')) << NameRules::MacOs;
        QTest::newRow("256 bytes, Linux") << QString(128, QChar(0x0457)) << NameRules::Unix;
    }
    void badNames()
    {
        QFETCH(QString, name);
        QFETCH(NameRules, rules);
        m_fs->rules = rules;
        QVERIFY(writeFile(at("a/good")));
        const TransferTaskInfo task = done(m_queue->addCopyBeside({at("a/good")}, name));
        QCOMPARE(task.state, TransferState::Done);
        QCOMPARE(task.failures.size(), 1);
        QCOMPARE(task.failures.first().kind, Kind::NameNotAllowed);
        QCOMPARE(task.group(ResultGroup::Failed).objects(), 1);
        QVERIFY(!task.canRetry());
        QCOMPARE(listed(at("a")), QStringList{QStringLiteral("good")});
    }

    void badNamesFailAlone_data()
    {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("anotherDisk");
        QTest::newRow("copy") << false << false;
        QTest::newRow("move") << true << false;
        QTest::newRow("move to another disk") << true << true;
    }
    // Each one fails by itself, also deep inside; the rest arrives.
    void badNamesFailAlone()
    {
        QFETCH(bool, move);
        QFETCH(bool, anotherDisk);
        if (anotherDisk)
            m_fs->other = at("b");
        m_fs->rules = NameRules::Windows;
        QStringList bad{QStringLiteral("dot."), QStringLiteral("space "), QStringLiteral("CON")};
        if (!isWindows()) // NTFS cannot have them at all
            bad << QStringLiteral("a:b") << QStringLiteral("what?") << QStringLiteral("star*");
        // The neighbour that "dot." means to Windows without care.
        QVERIFY(writeFile(at("a/dot"), "the neighbour"));
        for (const QString &name : std::as_const(bad)) {
            QVERIFY(writeFile(at("temporary"), "bad"));
            QVERIFY(LocalTransferFileSystem().rename(at("temporary"), at("a/") + name, nullptr));
        }
        QVERIFY(writeFile(at("a/good folder/fine"), "fine"));
        QVERIFY(writeFile(at("temporary"), "bad"));
        QVERIFY(LocalTransferFileSystem().rename(at("temporary"), at("a/good folder/LPT1"), nullptr));

        QStringList sources{at("a/dot")};
        for (const QString &name : std::as_const(bad))
            sources << at("a/") + name;
        sources << at("a/good folder");
        const TransferTaskInfo task =
            done(m_queue->add(move ? TransferKind::Move : TransferKind::Copy, sources, at("b")));
        QCOMPARE(task.state, TransferState::Done);
        const bool whole = move && !anotherDisk; // the folder is renamed as it is
        QCOMPARE(task.failures.size(), bad.size() + (whole ? 0 : 1));
        for (const TransferFailure &failure : task.failures)
            QCOMPARE(failure.kind, Kind::NameNotAllowed);
        QCOMPARE(task.group(ResultGroup::Failed).objects(), task.failures.size());
        QCOMPARE(task.doneObjects() + task.failures.size(), task.totalObjects);
        QCOMPARE(listed(at("b")), (QStringList{QStringLiteral("dot"), QStringLiteral("good folder")}));
        QCOMPARE(readFile(at("b/dot")), "the neighbour");
        QCOMPARE(readFile(at("b/good folder/fine")), "fine");
        for (const QString &name : std::as_const(bad))
            QVERIFY2(listed(at("a")).contains(name), qPrintable(name));
        LocalTransferFileSystem().removeFile(at(whole ? "b/good folder/LPT1" : "a/good folder/LPT1"), nullptr);
    }

    void onlySpacesOnUnix()
    {
        if (isWindows())
            QSKIP("Windows takes no name of spaces only");
        QVERIFY(writeFile(at("a/  "), "spaces"));
        QVERIFY(done(m_queue->add(TransferKind::Copy, {at("a/  ")}, at("b"))).failures.isEmpty());
        QCOMPARE(readFile(at("b/  ")), "spaces");
    }

    // A whole folder under a bad name: its contents fail with it, once, and need no space.
    void badFolderName()
    {
        if (isWindows())
            QSKIP("no folder of this disk has a name it does not take");
        m_fs->rules = NameRules::Windows;
        m_fs->free = 10;
        QVERIFY(writeFile(at("a/bad:folder/1"), QByteArray(100, 'x')));
        QVERIFY(writeFile(at("a/bad:folder/deep/2"), QByteArray(100, 'x')));
        QVERIFY(writeFile(at("a/good"), "good"));
        const TransferTaskInfo task =
            done(m_queue->add(TransferKind::Copy, {at("a/bad:folder"), at("a/good")}, at("b")));
        QCOMPARE(task.state, TransferState::Done);
        QCOMPARE(task.failures.size(), 1);
        QCOMPARE(task.failures.first().kind, Kind::NameNotAllowed);
        QCOMPARE(task.group(ResultGroup::Failed).files, 2);
        QCOMPARE(listed(at("b")), QStringList{QStringLiteral("good")});
    }

    // Windows takes "dot." for "dot": the neighbour must never be deleted instead.
    void deletingADotNeverTakesTheNeighbour()
    {
        if (!isWindows())
            QSKIP("only Windows cuts the dot off");
        QVERIFY(writeFile(at("temporary"), "bad"));
        QVERIFY(LocalTransferFileSystem().rename(at("temporary"), at("a/dot."), nullptr));
        QVERIFY(writeFile(at("a/dot"), "the neighbour"));
        for (const bool forGood : {false, true}) {
            const TransferTaskInfo task = done(m_queue->addDelete({at("a/dot.")}, forGood));
            QCOMPARE(task.failures.size(), 1);
            QCOMPARE(task.failures.first().kind, Kind::NameNotAllowed);
            QCOMPARE(listed(at("a")), (QStringList{QStringLiteral("dot"), QStringLiteral("dot.")}));
        }
    }

    // ---------------------------------------------------------------- unfinished copies

    void unfinishedFileIsNamed_data()
    {
        QTest::addColumn<bool>("unplugged");
        QTest::newRow("the disk went away") << true;
        QTest::newRow("it cannot be removed") << false;
    }
    void unfinishedFileIsNamed()
    {
        QFETCH(bool, unplugged);
        QVERIFY(writeFile(at("a/1.txt"), "one"));
        if (unplugged)
            m_fs->unplugAs = at("unplugged");
        else
            m_fs->keepsTemporary = true;
        const TransferTaskInfo task = done(m_queue->add(TransferKind::Copy, {at("a/1.txt")}, at("b")));
        QCOMPARE(task.failures.size(), 1);
        const QString left = task.failures.first().leftOver;
        QVERIFY2(left.startsWith(at("b/1.txt.duo-")) && left.endsWith(QLatin1String(".tmp")), qPrintable(left));
        if (unplugged) // it is back
            QVERIFY(QDir().rename(at("unplugged"), at("b")));
        QVERIFY(QFile::exists(left));

        // The next copy does not mind it, nor does it touch it.
        m_fs->keepsTemporary = false;
        const TransferTaskInfo again = done(m_queue->add(TransferKind::Copy, {at("a/1.txt")}, at("b")));
        QCOMPARE(again.state, TransferState::Done);
        QVERIFY(again.failures.isEmpty());
        QCOMPARE(readFile(at("b/1.txt")), "one");
        QCOMPARE(listed(at("b")).size(), 2);
        // A failure that leaves nothing says nothing about it.
        QVERIFY(done(m_queue->add(TransferKind::Copy, {at("a/none")}, at("b"))).failures.first().leftOver.isEmpty());
    }

    // ---------------------------------------------------------------- clusters

    void eachFileNeedsACluster()
    {
        m_fs->cluster = 4096;
        for (const char *name : {"a/1", "a/folder/2", "a/folder/3"})
            QVERIFY(writeFile(at(name), QByteArray(10, 'x')));
        QVERIFY(writeFile(at("a/folder/empty"), {})); // takes none
        constexpr qint64 kNeeded = 3 * (10 + 4096);
        m_fs->free = kNeeded - 1;
        const quint64 id = m_queue->add(TransferKind::Copy, {at("a/1"), at("a/folder")}, at("b"));
        const TransferTaskInfo refused = done(id);
        QCOMPARE(refused.state, TransferState::Failed);
        QCOMPARE(refused.problem->neededBytes, kNeeded);
        QCOMPARE(refused.totalBytes, 30); // the progress goes by the data
        m_fs->free = kNeeded;
        m_queue->retry(id);
        QCOMPARE(done(id).state, TransferState::Done);
    }

private:
    QString at(const char *name) const { return m_root + QLatin1Char('/') + QString::fromUtf8(name); }

    void use(const std::shared_ptr<LocalTransferFileSystem> &fs)
    {
        m_actions.reset();
        m_queue = std::make_unique<TransferQueue>(fs);
        m_state = std::make_unique<WindowLayoutState>(workspaceWith(at("a")));
        m_actions = std::make_unique<FileActions>(fs, *m_queue, *m_state);
    }

    // The task when it has ended and the history has heard of it.
    TransferTaskInfo done(quint64 id)
    {
        TransferTaskInfo info;
        const bool ended = QTest::qWaitFor(
            [&] {
                const auto task = m_queue->task(id);
                if (!task || !isFinishedTransferState(task->state))
                    return false;
                info = *task;
                return true;
            },
            kWaitMs);
        if (!ended)
            qWarning("task %llu did not end", id);
        QTest::qWait(2 * TransferQueue::kNotifyMs);
        return info;
    }

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_root;
    std::shared_ptr<FakeFileSystem> m_fs;
    std::unique_ptr<TransferQueue> m_queue;
    std::unique_ptr<WindowLayoutState> m_state;
    std::unique_ptr<FileActions> m_actions;
};

QTEST_GUILESS_MAIN(TestHardening)
#include "tst_hardening.moc"
