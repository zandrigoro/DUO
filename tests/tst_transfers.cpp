// Task 020: the transfer queue (copy and move between panes).

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimeZone>

#include <atomic>
#include <cerrno>
#include <memory>
#include <mutex>

#include "duo/core/platform/path_case.h"
#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_names.h"
#include "duo/core/transfers/conflict_list_model.h"
#include "duo/core/transfers/transfer_queue.h"
#include "duo/core/transfers/transfer_times.h"
#include "test_support.h"

using namespace duo::core;
using duo::core::platform::CopyBlockCallback;
using duo::core::platform::CopyResult;
using duo::core::platform::CopyStatus;
using duo::core::platform::LocalTransferFileSystem;

namespace {

constexpr int kWaitMs = 20000;

// The local disks with a fake volume boundary, a fake free space, slow blocks, simulated read
// errors, and a log of what was published and removed.
class FakeFileSystem : public LocalTransferFileSystem
{
public:
    // 1 MB blocks, about the chunk size of the Windows copy call, so both paths stop alike.
    // Never shared data, which would come as one block.
    FakeFileSystem() : LocalTransferFileSystem(1024 * 1024, false) {}

    QString volumeId(const QString &path) override
    {
        if (!otherVolume.isEmpty() && QDir::cleanPath(path).startsWith(otherVolume))
            return QStringLiteral("other-volume");
        return LocalTransferFileSystem::volumeId(path);
    }
    // A fake file system type for the folders under a path (FAT32, exFAT), task 020-fix-9.
    QString fileSystemType(const QString &path) override
    {
        {
            const std::lock_guard lock(mutex);
            for (auto it = types.cbegin(); it != types.cend(); ++it) {
                if (QDir::cleanPath(path).startsWith(it.key()))
                    return it.value();
            }
        }
        return LocalTransferFileSystem::fileSystemType(path);
    }
    void setType(const QString &folder, const QString &type)
    {
        const std::lock_guard lock(mutex);
        types.insert(QDir::cleanPath(folder), type);
    }
    std::optional<qint64> freeBytes(const QString &folder) override
    {
        if (free)
            return free;
        return LocalTransferFileSystem::freeBytes(folder);
    }
    qint64 clusterBytes(const QString &) override { return 0; } // exact sums here; tst_hardening has them
    CopyResult copyFile(const QString &source, const QString &target,
                        const CopyBlockCallback &onBlock) override
    {
        ++copyCalls;
        {
            const std::lock_guard lock(mutex);
            if (unreadable.contains(QFileInfo(source).fileName())) {
                CopyResult result;
                result.status = CopyStatus::ReadFailed;
                result.detail = QStringLiteral("simulated");
                return result;
            }
        }
        return LocalTransferFileSystem::copyFile(source, target, [this, &onBlock](qint64 bytes) {
            ++blocks;
            if (const int delay = blockDelayMs.load(); delay > 0)
                QThread::msleep(static_cast<unsigned long>(delay));
            return onBlock(bytes);
        });
    }
    bool rename(const QString &from, const QString &to, QString *detail) override
    {
        const bool ok = LocalTransferFileSystem::rename(from, to, detail);
        if (ok)
            note(QStringLiteral("publish:") + QFileInfo(to).fileName());
        return ok;
    }
    bool replace(const QString &from, const QString &to, QString *detail) override
    {
        const bool ok = LocalTransferFileSystem::replace(from, to, detail);
        if (ok)
            note(QStringLiteral("publish:") + QFileInfo(to).fileName());
        return ok;
    }
    bool removeFile(const QString &path, QString *detail) override
    {
        const bool ok = LocalTransferFileSystem::removeFile(path, detail);
        if (ok && !path.endsWith(QLatin1String(".tmp")))
            note(QStringLiteral("remove:") + QFileInfo(path).fileName());
        return ok;
    }

    // A fake Trash (a folder on the same disk), so the tests never fill the real one; `trash`
    // false: the disk has none (020-fix-12).
    bool hasTrash(const QString &) override { return trash.load(); }
    bool moveToTrash(const QString &path, QString *detail, QString *where) override
    {
        const QString name = QStringLiteral("%1-%2").arg(trashed.fetch_add(1)).arg(QFileInfo(path).fileName());
        const bool ok = !trashFolder.isEmpty()
                        && LocalTransferFileSystem::rename(path, QDir(trashFolder).filePath(name), detail);
        if (ok && where)
            *where = QDir(trashFolder).filePath(name);
        if (ok)
            note(QStringLiteral("trash:") + QFileInfo(path).fileName());
        return ok;
    }

    void setUnreadable(const QStringList &names)
    {
        const std::lock_guard lock(mutex);
        unreadable = names;
    }
    QStringList takeLog()
    {
        const std::lock_guard lock(mutex);
        return std::exchange(log, {});
    }

    QString otherVolume; // paths under it are on another volume
    std::optional<qint64> free;
    std::atomic<int> blockDelayMs{0};
    std::atomic<int> copyCalls{0};
    std::atomic<int> blocks{0};
    std::atomic<bool> trash{true};
    std::atomic<int> trashed{0};
    QString trashFolder;

private:
    void note(const QString &entry)
    {
        const std::lock_guard lock(mutex);
        log.append(entry);
    }

    std::mutex mutex;
    QStringList unreadable;
    QStringList log;
    QHash<QString, QString> types;
};

QByteArray pattern(qint64 size, char seed = 'a')
{
    QByteArray data(size, Qt::Uninitialized);
    for (qint64 i = 0; i < size; ++i)
        data[i] = static_cast<char>(seed + (i % 23));
    return data;
}

bool writeFile(const QString &path, const QByteArray &data,
               const QDateTime &modified = QDateTime())
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    if (file.write(data) != data.size())
        return false;
    // The buffered data must reach the file before the time is set: on Linux and macOS a write
    // at close() would set the modification time to "now" again (task 020-fix-1).
    if (!file.flush())
        return false;
    if (modified.isValid() && !file.setFileTime(modified, QFileDevice::FileModificationTime))
        return false;
    file.close();
    // Check that the time really stuck, so a helper failure never looks like an engine one.
    return !modified.isValid() || QFileInfo(path).lastModified(QTimeZone::UTC) == modified;
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Every ".tmp" file under `folder`.
QStringList temporaryFiles(const QString &folder)
{
    QStringList found;
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (path.endsWith(QLatin1String(".tmp")))
            found << path;
    }
    return found;
}

TransferState stateOf(const TransferQueue &queue, quint64 id)
{
    const auto info = queue.task(id);
    return info ? info->state : TransferState::Cancelled;
}

const QDateTime kOld(QDate(2020, 1, 1), QTime(10, 0), QTimeZone::UTC);
const QDateTime kNew(QDate(2024, 6, 1), QTime(12, 0), QTimeZone::UTC);

} // namespace

class TestTransfers : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QString m_source;
    QString m_target;
    std::shared_ptr<FakeFileSystem> m_fs;
    std::unique_ptr<TransferQueue> m_queue;

    QString src(const QString &name) const { return QDir(m_source).filePath(name); }
    QString dst(const QString &name) const { return QDir(m_target).filePath(name); }
    // A path beside source and target (not inside either), 020-fix-9.
    QString beside(const QString &name) const { return QFileInfo(m_source).absolutePath() + QLatin1Char('/') + name; }
    // A folder beside source and target: a task into it overlaps neither (020-fix-7).
    QString apart(const QString &name) const
    {
        return QDir(QFileInfo(m_target).absolutePath() + QStringLiteral("/apart")).filePath(name);
    }

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        const QString base = m_dir.path() + QStringLiteral("/") + QString::number(QDateTime::currentMSecsSinceEpoch())
                             + QString::number(m_counter++);
        m_source = base + QStringLiteral("/source");
        m_target = base + QStringLiteral("/target");
        QVERIFY(QDir().mkpath(m_source));
        QVERIFY(QDir().mkpath(m_target));
        m_fs = std::make_shared<FakeFileSystem>();
        m_fs->trashFolder = base + QStringLiteral("/trash");
        QVERIFY(QDir().mkpath(m_fs->trashFolder));
        m_queue = std::make_unique<TransferQueue>(m_fs);
        // At every notification of every test: done never passes the total (020-fix-3).
        m_countProblem.clear();
        connect(m_queue.get(), &TransferQueue::changed, this, [this] {
            for (const TransferTaskInfo &task : m_queue->tasks()) {
                if (!task.counting && m_countProblem.isEmpty()
                    && (task.doneFiles > task.totalFiles || task.copiedFiles > task.totalFiles
                        || task.doneBytes > task.totalBytes))
                    m_countProblem = QStringLiteral("task %1: files %2 (copied %3) of %4, bytes %5 of %6")
                                         .arg(task.id)
                                         .arg(task.doneFiles)
                                         .arg(task.copiedFiles)
                                         .arg(task.totalFiles)
                                         .arg(task.doneBytes)
                                         .arg(task.totalBytes);
            }
        });
    }

    void cleanup()
    {
        // Every object of every finished task is in exactly one result group (section 7).
        if (m_queue) {
            for (const TransferTaskInfo &task : m_queue->tasks()) {
                if (task.state != TransferState::Done && task.state != TransferState::Cancelled)
                    continue;
                qint64 counted = 0;
                for (const ResultGroupInfo &group : task.groups)
                    counted += group.objects();
                QVERIFY2(counted == task.totalObjects,
                         qPrintable(QStringLiteral("task %1: %2 objects in groups, %3 chosen")
                                        .arg(task.id).arg(counted).arg(task.totalObjects)));
            }
        }
        m_queue.reset(); // cancels and waits
        m_fs.reset();
        QVERIFY2(m_countProblem.isEmpty(), qPrintable(m_countProblem));
    }

    // Waits for the task to end and answers its question with `answer`. Returns how many
    // questions were answered: 0 or 1 (a second question would be a bug), -1 on a timeout.
    int answerUntilDone(quint64 id, const ConflictAnswer &answer)
    {
        int given = 0;
        QElapsedTimer clock;
        clock.start();
        while (clock.elapsed() < kWaitMs * 3) {
            const auto info = m_queue->task(id);
            if (!info || isFinishedTransferState(info->state))
                return given;
            if (info->question && m_queue->answer(id, answer))
                ++given;
            QTest::qWait(20);
        }
        return -1;
    }

    // ---------------------------------------------------------------- names

    // The "from -> to" of a task line: last folder names, more parents while equal (020-fix-6).
    void shortFolderNamesOfATask_data()
    {
        QTest::addColumn<QString>("from");
        QTest::addColumn<QString>("to");
        QTest::addColumn<QString>("shortFrom");
        QTest::addColumn<QString>("shortTo");
        QTest::newRow("different") << "C:/Users/AZ/Downloads/Telegram Desktop" << "C:/Users/AZ"
                                   << "Telegram Desktop" << "AZ";
        QTest::newRow("same last name") << "D:/A/Photos" << "D:/B/Photos" << "A/Photos" << "B/Photos";
        QTest::newRow("same two names") << "D:/x/A/Photos" << "D:/y/A/Photos" << "x/A/Photos"
                                        << "y/A/Photos";
        QTest::newRow("drive root") << "C:/" << "D:/Copy" << "C:/" << "Copy";
        QTest::newRow("same name, one at the root") << "C:/Photos" << "D:/B/Photos" << "C:/Photos"
                                                    << "B/Photos";
        QTest::newRow("unix root") << "/" << "/home/az" << "/" << "az";
        QTest::newRow("unix same name") << "/mnt/a/docs" << "/home/b/docs" << "a/docs" << "b/docs";
    }

    void shortFolderNamesOfATask()
    {
        QFETCH(QString, from);
        QFETCH(QString, to);
        QFETCH(QString, shortFrom);
        QFETCH(QString, shortTo);
        const auto [a, b] = duo::core::shortFolderNames(from, to);
        QCOMPARE(a, QDir::toNativeSeparators(shortFrom));
        QCOMPARE(b, QDir::toNativeSeparators(shortTo));
    }

    void numberedNames()
    {
        QCOMPARE(numberedName(QStringLiteral("photo.jpg"), 2, false), QStringLiteral("photo (2).jpg"));
        QCOMPARE(numberedName(QStringLiteral("archive.tar.gz"), 3, false),
                 QStringLiteral("archive.tar (3).gz"));
        QCOMPARE(numberedName(QStringLiteral("README"), 2, false), QStringLiteral("README (2)"));
        QCOMPARE(numberedName(QStringLiteral(".profile"), 2, false), QStringLiteral(".profile (2)"));
        QCOMPARE(numberedName(QStringLiteral("my.folder"), 2, true), QStringLiteral("my.folder (2)"));
    }

    void keepBothSkipsTakenNumbers()
    {
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "1"));
        QVERIFY(writeFile(dst(QStringLiteral("a (2).txt")), "2"));
        QCOMPARE(keepBothName(m_target, QStringLiteral("a.txt"), false), QStringLiteral("a (3).txt"));
        QCOMPARE(keepBothName(m_target, QStringLiteral("b.txt"), false), QStringLiteral("b (2).txt"));
    }

    // ---------------------------------------------------------------- copy and move

    void copyFilesAndNestedFolders()
    {
        QVERIFY(writeFile(src(QStringLiteral("one.txt")), pattern(1000), kOld));
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), pattern(300 * 1024, 'k'), kNew));
        QVERIFY(writeFile(src(QStringLiteral("folder/inner.txt")), pattern(10, 'x'), kOld));
        QVERIFY(writeFile(src(QStringLiteral("folder/deep/deeper.txt")), pattern(20, 'y'), kNew));
        QVERIFY(QDir().mkpath(src(QStringLiteral("folder/empty"))));

        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("one.txt")), src(QStringLiteral("big.bin")),
                                         src(QStringLiteral("folder"))},
                                        m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);

        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(info.totalFiles, 4);
        QCOMPARE(info.totalBytes, 1000 + 300 * 1024 + 10 + 20);
        QCOMPARE(info.doneFiles, 4);
        QCOMPARE(info.doneBytes, info.totalBytes);
        QCOMPARE(info.copiedFiles, 4);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.publishedNames,
                 (QStringList{QStringLiteral("one.txt"), QStringLiteral("big.bin"), QStringLiteral("folder")}));

        QCOMPARE(readFile(dst(QStringLiteral("one.txt"))), pattern(1000));
        QCOMPARE(readFile(dst(QStringLiteral("big.bin"))), pattern(300 * 1024, 'k'));
        QCOMPARE(readFile(dst(QStringLiteral("folder/inner.txt"))), pattern(10, 'x'));
        QCOMPARE(readFile(dst(QStringLiteral("folder/deep/deeper.txt"))), pattern(20, 'y'));
        QVERIFY(QFileInfo(dst(QStringLiteral("folder/empty"))).isDir());
        // Sources stay.
        QVERIFY(QFileInfo::exists(src(QStringLiteral("one.txt"))));
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    void modificationTimesKept()
    {
        QVERIFY(writeFile(src(QStringLiteral("old.txt")), "old", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/new.txt")), "new", kNew));
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("old.txt")), src(QStringLiteral("dir"))},
                                        m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(QFileInfo(dst(QStringLiteral("old.txt"))).lastModified(QTimeZone::UTC), kOld);
        QCOMPARE(QFileInfo(dst(QStringLiteral("dir/new.txt"))).lastModified(QTimeZone::UTC), kNew);
        // The folder gets its time after its content is written.
        QCOMPARE(QFileInfo(dst(QStringLiteral("dir"))).lastModified(QTimeZone::UTC),
                 QFileInfo(src(QStringLiteral("dir"))).lastModified(QTimeZone::UTC));
    }

    void windowsAttributesKept()
    {
        if (!duo::tests::isWindows())
            QSKIP("Windows attributes");
        QVERIFY(writeFile(src(QStringLiteral("hidden.txt")), "h"));
        QVERIFY(duo::tests::runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("+h"), QStringLiteral("+r"),
                                               QDir::toNativeSeparators(src(QStringLiteral("hidden.txt")))}));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("hidden.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const QFileInfo copied(dst(QStringLiteral("hidden.txt")));
        QVERIFY(copied.isHidden());
        QVERIFY(!copied.isWritable());
        // Clean up so the temporary folder can be removed.
        duo::tests::runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("-r"),
                                       QDir::toNativeSeparators(copied.absoluteFilePath())});
        duo::tests::runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("-r"),
                                       QDir::toNativeSeparators(src(QStringLiteral("hidden.txt")))});
    }

    void sameVolumeMoveIsRename()
    {
        const qint64 size = 64LL * 1024 * 1024;
        QVERIFY(writeFile(src(QStringLiteral("large.bin")), pattern(size)));
        QVERIFY(writeFile(src(QStringLiteral("dir/a.txt")), "a"));
        m_fs->blockDelayMs = 50; // a data copy of 64 MB would take over 50 s
        QElapsedTimer clock;
        clock.start();
        const quint64 id = m_queue->add(TransferKind::Move,
                                        {src(QStringLiteral("large.bin")), src(QStringLiteral("dir"))},
                                        m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QVERIFY2(clock.elapsed() < 5000, qPrintable(QString::number(clock.elapsed())));
        QCOMPARE(m_fs->copyCalls.load(), 0);
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("large.bin"))));
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("dir"))));
        QCOMPARE(QFileInfo(dst(QStringLiteral("large.bin"))).size(), size);
        QCOMPARE(readFile(dst(QStringLiteral("dir/a.txt"))), QByteArray("a"));
        QCOMPARE(m_queue->task(id)->totalFiles, 2);
        QCOMPARE(m_queue->task(id)->doneFiles, 2);
    }

    void crossVolumeMoveRemovesSourceAfterCopy()
    {
        m_fs->otherVolume = QDir::cleanPath(m_target);
        QVERIFY(writeFile(src(QStringLiteral("f1.txt")), "1"));
        QVERIFY(writeFile(src(QStringLiteral("dir/f2.txt")), "22"));
        QVERIFY(writeFile(src(QStringLiteral("dir/sub/f3.txt")), "333"));
        const quint64 id = m_queue->add(TransferKind::Move,
                                        {src(QStringLiteral("f1.txt")), src(QStringLiteral("dir"))},
                                        m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(m_fs->copyCalls.load(), 3);
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("f1.txt"))));
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("dir"))));
        QCOMPARE(readFile(dst(QStringLiteral("dir/sub/f3.txt"))), QByteArray("333"));

        const QStringList log = m_fs->takeLog();
        for (const QString &name : {QStringLiteral("f1.txt"), QStringLiteral("f2.txt"), QStringLiteral("f3.txt")}) {
            const qsizetype published = log.indexOf(QStringLiteral("publish:") + name);
            const qsizetype removed = log.indexOf(QStringLiteral("remove:") + name);
            QVERIFY2(published >= 0 && removed > published, qPrintable(log.join(QLatin1Char(' '))));
        }
        QVERIFY(m_queue->task(id)->failures.isEmpty());
    }

    void crossVolumeMoveKeepsSourceOfFailedFile()
    {
        m_fs->otherVolume = QDir::cleanPath(m_target);
        QVERIFY(writeFile(src(QStringLiteral("dir/good.txt")), "g"));
        QVERIFY(writeFile(src(QStringLiteral("dir/bad.txt")), "b"));
        m_fs->setUnreadable({QStringLiteral("bad.txt")});
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("dir"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("dir/good.txt"))));
        QVERIFY(QFileInfo::exists(src(QStringLiteral("dir/bad.txt"))));
        QVERIFY(QFileInfo(src(QStringLiteral("dir"))).isDir()); // not empty: stays
        QCOMPARE(m_queue->task(id)->failures.size(), 1);
    }

    // Windows shortcut files (.lnk) are copied, moved and renamed as ordinary files: the same
    // bytes, never a symbolic link (020-fix-4).
    void shortcutsCopiedAsFiles_data()
    {
        QTest::addColumn<int>("kind"); // 0 copy, 1 move on one volume, 2 move to another volume
        QTest::newRow("copy") << 0;
        QTest::newRow("move-same-volume") << 1;
        QTest::newRow("move-other-volume") << 2;
    }

    void shortcutsCopiedAsFiles()
    {
        QFETCH(int, kind);
        if (!duo::tests::isWindows())
            QSKIP("Shortcut files (.lnk) are a Windows thing");
        QVERIFY(writeFile(src(QStringLiteral("app/program.txt")), "program"));
        const QString toFile = src(QStringLiteral("to-file.lnk"));
        const QString toFolder = src(QStringLiteral("to-folder.lnk"));
        QVERIFY(duo::tests::makeWindowsShortcut(src(QStringLiteral("app/program.txt")), toFile));
        QVERIFY(duo::tests::makeWindowsShortcut(src(QStringLiteral("app")), toFolder));
        // A broken shortcut: its target is gone.
        const QString broken = src(QStringLiteral("broken.lnk"));
        QVERIFY(writeFile(src(QStringLiteral("gone.txt")), "gone"));
        QVERIFY(duo::tests::makeWindowsShortcut(src(QStringLiteral("gone.txt")), broken));
        QVERIFY(QFile::remove(src(QStringLiteral("gone.txt"))));
        const QByteArray fileBytes = readFile(toFile);
        const QByteArray folderBytes = readFile(toFolder);
        const QByteArray brokenBytes = readFile(broken);
        QVERIFY(!fileBytes.isEmpty());
        QVERIFY(!folderBytes.isEmpty());
        QVERIFY(!brokenBytes.isEmpty());
        if (kind == 2)
            m_fs->otherVolume = QDir::cleanPath(m_target);

        const quint64 id = m_queue->add(kind == 0 ? TransferKind::Copy : TransferKind::Move,
                                        {toFile, toFolder, broken}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY2(info.failures.isEmpty(), qPrintable(info.failures.value(0).detail));
        QCOMPARE(info.totalFiles, 3);
        QCOMPARE(info.copiedFiles, 3);
        QCOMPARE(m_fs->copyCalls.load(), kind == 1 ? 0 : 3); // a rename on one volume
        for (const auto &[name, bytes] : {std::pair{QStringLiteral("to-file.lnk"), fileBytes},
                                         std::pair{QStringLiteral("to-folder.lnk"), folderBytes},
                                         std::pair{QStringLiteral("broken.lnk"), brokenBytes}}) {
            const QFileInfo copy(dst(name));
            QVERIFY2(copy.isShortcut(), qPrintable(name));
            QVERIFY(!copy.isSymbolicLink());
            QCOMPARE(readFile(dst(name)), bytes);
            QCOMPARE(QFileInfo(src(name)).isShortcut(), kind == 0); // the source went on a move
        }
        if (kind == 0)
            QCOMPARE(info.totalBytes,
                     qint64(fileBytes.size() + folderBytes.size() + brokenBytes.size()));
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    // A shortcut met again is a file met by a file: the same one, or a different one.
    void shortcutMetAgainIsAFile()
    {
        if (!duo::tests::isWindows())
            QSKIP("Shortcut files (.lnk) are a Windows thing");
        QVERIFY(QDir().mkpath(src(QStringLiteral("app"))));
        const QString shortcut = src(QStringLiteral("app.lnk"));
        QVERIFY(duo::tests::makeWindowsShortcut(src(QStringLiteral("app")), shortcut));
        const quint64 first = m_queue->add(TransferKind::Copy, {shortcut}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Done, kWaitMs);

        // Unchanged: the same file, nothing to do.
        const quint64 second = m_queue->add(TransferKind::Copy, {shortcut}, m_target);
        QCOMPARE(answerUntilDone(second, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        QCOMPARE(m_queue->task(second)->alreadyThere, 1);

        // Another size there: a different file. The shortcut's own size, not its target's (a
        // folder, which QFileInfo reports as 0).
        QFile there(dst(QStringLiteral("app.lnk")));
        QVERIFY(there.open(QIODevice::Append));
        QCOMPARE(there.write("x"), 1);
        there.close();
        const quint64 third = m_queue->add(TransferKind::Copy, {shortcut}, m_target);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(third)->question.has_value(), kWaitMs);
        const TransferConflict conflict = m_queue->task(third)->question->files.value(0);
        QCOMPARE(conflict.incoming.size, qint64(readFile(shortcut).size()));
        QCOMPARE(answerUntilDone(third, ConflictAnswer::all(ConflictOutcome::Incoming)), 1);
        QVERIFY(m_queue->task(third)->failures.isEmpty());
        QCOMPARE(readFile(dst(QStringLiteral("app.lnk"))), readFile(shortcut));
    }

    void symbolicLinksCopiedAsLinks()
    {
        QVERIFY(writeFile(src(QStringLiteral("real/file.txt")), "r"));
        QVERIFY(writeFile(src(QStringLiteral("dir/plain.txt")), "p")); // creates src/dir too
        const QString link = src(QStringLiteral("dir/link"));
        const QString loop = src(QStringLiteral("dir/loop"));
        if (!duo::tests::makeSymbolicLink(src(QStringLiteral("real")), link)) {
            // Only Windows without the right to create links (no Developer Mode, not admin).
            QVERIFY2(duo::tests::isWindows(), "Linux and macOS can always create a link");
            QSKIP("Windows does not let this account create a symbolic link");
        }
        // A link back up to its own folder: following it would loop.
        QVERIFY(duo::tests::makeSymbolicLink(src(QStringLiteral("dir")), loop));
        const auto rawTarget = [](const QString &path) {
            return QDir::cleanPath(QDir::fromNativeSeparators(QFileInfo(path).readSymLink()));
        };
        const QString linkTarget = rawTarget(link);
        const QString loopTarget = rawTarget(loop);
        QVERIFY(!linkTarget.isEmpty() && !loopTarget.isEmpty());

        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("dir"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.totalFiles, 3); // plain.txt and the two links, nothing behind them
        QCOMPARE(info.copiedFiles, 3);
        QCOMPARE(m_fs->copyCalls.load(), 1); // only plain.txt has data to copy

        // Both links are links in the target, with the same targets.
        QVERIFY(QFileInfo(dst(QStringLiteral("dir/link"))).isSymLink());
        QCOMPARE(rawTarget(dst(QStringLiteral("dir/link"))), linkTarget);
        QVERIFY(QFileInfo(dst(QStringLiteral("dir/loop"))).isSymLink());
        QCOMPARE(rawTarget(dst(QStringLiteral("dir/loop"))), loopTarget);
        // The copy did not go into the links: the target folder holds exactly the three
        // objects, and nothing under the target is a real folder or file reached through them.
        QCOMPARE(QDir(dst(QStringLiteral("dir")))
                     .entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                                QDir::Name),
                 (QStringList{QStringLiteral("link"), QStringLiteral("loop"), QStringLiteral("plain.txt")}));
        QStringList real;
        QDirIterator walk(m_target, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                          QDirIterator::Subdirectories); // does not follow links
        while (walk.hasNext()) {
            const QFileInfo entry = walk.nextFileInfo();
            if (!entry.isSymLink())
                real << QDir(m_target).relativeFilePath(entry.absoluteFilePath());
        }
        real.sort();
        QCOMPARE(real, (QStringList{QStringLiteral("dir"), QStringLiteral("dir/plain.txt")}));

        // The sources are unchanged.
        QVERIFY(QFileInfo(link).isSymLink());
        QCOMPARE(rawTarget(link), linkTarget);
        QVERIFY(QFileInfo(loop).isSymLink());
        QCOMPARE(rawTarget(loop), loopTarget);
        QCOMPARE(readFile(src(QStringLiteral("real/file.txt"))), QByteArray("r"));
        QCOMPARE(readFile(src(QStringLiteral("dir/plain.txt"))), QByteArray("p"));
    }

    void folderIntoItselfRefused()
    {
        QVERIFY(writeFile(src(QStringLiteral("dir/sub/a.txt")), "a"));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("dir"))},
                                        src(QStringLiteral("dir/sub")));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Failed, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.problem);
        QCOMPARE(info.problem->kind, TransferProblem::Kind::IntoItself);
        QCOMPARE(QDir(src(QStringLiteral("dir/sub"))).entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
                 QStringList{QStringLiteral("a.txt")});

        const quint64 self = m_queue->add(TransferKind::Move, {src(QStringLiteral("dir"))},
                                          src(QStringLiteral("dir")));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, self), TransferState::Failed, kWaitMs);
        QCOMPARE(m_queue->task(self)->problem->kind, TransferProblem::Kind::IntoItself);
    }

    // One of nine folders holds the target: the others are done (024-fix-2).
    void oneOfNineIntoItself()
    {
        for (const TransferKind kind : {TransferKind::Copy, TransferKind::Move}) {
            const QString base = kind == TransferKind::Copy ? QStringLiteral("copy/") : QStringLiteral("move/");
            QStringList sources;
            for (int i = 1; i <= 9; ++i) {
                sources << src(base + QString::number(i));
                QVERIFY(writeFile(sources.last() + QStringLiteral("/a.txt"), "a"));
            }
            const QString target = sources.at(2) + QStringLiteral("/to");
            QVERIFY(QDir().mkpath(target));
            const quint64 id = m_queue->add(kind, sources, target);
            QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
            const TransferTaskInfo info = *m_queue->task(id);
            QCOMPARE(info.doneObjects(), 8);
            QCOMPARE(info.totalObjects, 9);
            QCOMPARE(info.group(ResultGroup::IntoItself).objects(), 1);
            QCOMPARE(info.group(ResultGroup::IntoItself).paths, QStringList{sources.at(2)});
            QVERIFY(info.hasFailed() && !info.canRetry() && info.failures.isEmpty());
            QStringList expected;
            for (int i = 1; i <= 9; ++i) {
                if (i != 3)
                    expected << QString::number(i);
                QCOMPARE(QFile::exists(src(base + QString::number(i) + QStringLiteral("/a.txt"))),
                         kind == TransferKind::Copy || i == 3);
            }
            QCOMPARE(QDir(target).entryList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name), expected);

            // Once more: the eight are there already, and that is asked as without the ninth.
            if (kind == TransferKind::Copy) {
                const quint64 again = m_queue->add(kind, sources, target);
                QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, again), TransferState::DecisionNeeded, kWaitMs);
                QVERIFY(m_queue->task(again)->question->identical);
                m_queue->cancel(again);
                QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, again), TransferState::Cancelled, kWaitMs);
            }
        }
        // Every one of them holds the target: refused.
        QVERIFY(QDir().mkpath(src(QStringLiteral("outer/inner/to"))));
        const quint64 all = m_queue->add(TransferKind::Copy, {src(QStringLiteral("outer")), src(QStringLiteral("outer/inner"))},
                                         src(QStringLiteral("outer/inner/to")));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, all), TransferState::Failed, kWaitMs);
        QCOMPARE(m_queue->task(all)->problem->kind, TransferProblem::Kind::IntoItself);
    }

    void notEnoughSpace()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.bin")), pattern(5000)));
        m_fs->free = 100;
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.bin"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Failed, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.problem);
        QCOMPARE(info.problem->kind, TransferProblem::Kind::NotEnoughSpace);
        QCOMPARE(info.problem->neededBytes, 5000);
        QCOMPARE(info.problem->availableBytes, 100);
        QCOMPARE(m_fs->copyCalls.load(), 0);
        QVERIFY(QDir(m_target).isEmpty());

        // Retry once there is space.
        m_fs->free.reset();
        m_queue->retry(id);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QVERIFY(QFileInfo::exists(dst(QStringLiteral("a.bin"))));

        // "Cancel" on a task that did not start removes it.
        m_fs->free = 1;
        const quint64 again = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.bin"))}, src(QStringLiteral("x")));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, again), TransferState::Failed, kWaitMs);
        m_queue->cancel(again);
        QVERIFY(!m_queue->task(again));
    }

    // ---------------------------------------------------------------- states, pause, cancel

    void statesPauseResumeAndQueueOrder()
    {
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), pattern(32 * 1024 * 1024)));
        QVERIFY(writeFile(src(QStringLiteral("small.txt")), "s"));
        m_fs->blockDelayMs = 20; // 32 MB in blocks of about 1 MB: about 0.6 s

        const quint64 first = m_queue->add(TransferKind::Copy, {src(QStringLiteral("big.bin"))}, m_target);
        QVERIFY(QDir().mkpath(apart({})));
        // Into another folder: tasks in the same folders wait for each other (020-fix-7).
        const quint64 second = m_queue->add(TransferKind::Copy, {src(QStringLiteral("small.txt"))}, apart({}));
        QCOMPARE(stateOf(*m_queue, first), TransferState::Running);
        QCOMPARE(stateOf(*m_queue, second), TransferState::Queued);
        QVERIFY(m_queue->hasActiveTasks());

        QTRY_VERIFY_WITH_TIMEOUT(m_fs->blocks.load() > 2, kWaitMs);
        m_queue->pause(first);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Paused, kWaitMs);
        // A paused task lets the next one run.
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, second), TransferState::Done, kWaitMs);
        const int blocksWhilePaused = m_fs->blocks.load();
        QTest::qWait(200);
        QCOMPARE(m_fs->blocks.load(), blocksWhilePaused);
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("big.bin"))));

        m_queue->resume(first);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("big.bin"))), pattern(32 * 1024 * 1024));
        QVERIFY(temporaryFiles(m_target).isEmpty());
        QVERIFY(!m_queue->hasActiveTasks());
    }

    void speedAndTimeLeft()
    {
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), pattern(32 * 1024 * 1024)));
        m_fs->blockDelayMs = 150; // about 32 blocks: about 5 s
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("big.bin"))}, m_target);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->bytesPerSecond > 0, kWaitMs);
        QVERIFY(!m_queue->task(id)->secondsLeft); // not before 3 s
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->secondsLeft.has_value()
                                     || stateOf(*m_queue, id) == TransferState::Done,
                                 kWaitMs);
        if (stateOf(*m_queue, id) != TransferState::Done) {
            QVERIFY(m_queue->task(id)->currentFile.endsWith(QLatin1String("big.bin")));
        }
        m_fs->blockDelayMs = 0;
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
    }

    void cancelQueuedTask()
    {
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), pattern(1024 * 1024)));
        QVERIFY(writeFile(src(QStringLiteral("small.txt")), "s"));
        m_fs->blockDelayMs = 30;
        const quint64 first = m_queue->add(TransferKind::Copy, {src(QStringLiteral("big.bin"))}, m_target);
        const quint64 second = m_queue->add(TransferKind::Copy, {src(QStringLiteral("small.txt"))}, m_target);
        m_queue->cancel(second);
        QCOMPARE(stateOf(*m_queue, second), TransferState::Cancelled);
        m_fs->blockDelayMs = 0;
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Done, kWaitMs);
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("small.txt"))));
    }

    void cancelDuringBigFileKeepsPublished()
    {
        QVERIFY(writeFile(src(QStringLiteral("a_first.txt")), "first"));
        QVERIFY(writeFile(src(QStringLiteral("b_big.bin")), pattern(32 * 1024 * 1024)));
        QVERIFY(writeFile(src(QStringLiteral("c_last.txt")), "last"));
        m_fs->blockDelayMs = 20;
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("a_first.txt")), src(QStringLiteral("b_big.bin")),
                                         src(QStringLiteral("c_last.txt"))},
                                        m_target);
        QTRY_VERIFY_WITH_TIMEOUT(m_fs->blocks.load() > 4, kWaitMs);
        QCOMPARE(temporaryFiles(m_target).size(), 1); // the big file is being written
        m_queue->cancel(id);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Cancelled, kWaitMs);
        QVERIFY(temporaryFiles(m_target).isEmpty());
        QCOMPARE(readFile(dst(QStringLiteral("a_first.txt"))), QByteArray("first"));
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("b_big.bin"))));
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("c_last.txt"))));
        QCOMPARE(m_queue->task(id)->copiedFiles, 1);
        QCOMPARE(m_queue->task(id)->totalFiles, 3);
    }

    void cancelBetweenFilesAndWhilePaused()
    {
        for (int i = 0; i < 40; ++i)
            QVERIFY(writeFile(src(QStringLiteral("f%1.bin").arg(i, 2, 10, QLatin1Char('0'))), pattern(64 * 1024)));
        m_fs->blockDelayMs = 25; // one block per file
        const quint64 id = m_queue->add(TransferKind::Copy, {m_source}, m_target);
        QTRY_VERIFY_WITH_TIMEOUT(m_fs->blocks.load() > 5, kWaitMs);
        m_queue->pause(id);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Paused, kWaitMs);
        m_queue->cancel(id);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Cancelled, kWaitMs);
        const QString copied = QDir(m_target).filePath(QFileInfo(m_source).fileName());
        QVERIFY(temporaryFiles(m_target).isEmpty());
        const qint64 files = QDir(copied).entryList(QDir::Files).size();
        QVERIFY(files > 0 && files < 40);
        QCOMPARE(m_queue->task(id)->copiedFiles, files);
    }

    void cancelBeforeCountingEnds()
    {
        for (int i = 0; i < 200; ++i)
            QVERIFY(writeFile(src(QStringLiteral("d%1/f.txt").arg(i)), "x"));
        const quint64 id = m_queue->add(TransferKind::Copy, {m_source}, m_target);
        m_queue->cancel(id); // at once: while counting or before the first file
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Cancelled, kWaitMs);
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    void cancelAllAndWaitStopsEverything()
    {
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), pattern(32 * 1024 * 1024)));
        m_fs->blockDelayMs = 30;
        const quint64 a = m_queue->add(TransferKind::Copy, {src(QStringLiteral("big.bin"))}, m_target);
        const quint64 b = m_queue->add(TransferKind::Copy, {src(QStringLiteral("big.bin"))}, src(QStringLiteral("..")));
        QTRY_VERIFY_WITH_TIMEOUT(m_fs->blocks.load() > 1, kWaitMs);
        m_queue->cancelAllAndWait();
        QCOMPARE(stateOf(*m_queue, a), TransferState::Cancelled);
        QCOMPARE(stateOf(*m_queue, b), TransferState::Cancelled);
        QVERIFY(!m_queue->hasActiveTasks());
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    void moveUpClearAndKeptFinished()
    {
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), pattern(1024 * 1024)));
        QVERIFY(writeFile(src(QStringLiteral("s.txt")), "s"));
        m_fs->blockDelayMs = 40;
        const quint64 running = m_queue->add(TransferKind::Copy, {src(QStringLiteral("big.bin"))}, m_target);
        QVERIFY(QDir().mkpath(dst(QStringLiteral("b"))));
        QVERIFY(QDir().mkpath(dst(QStringLiteral("c"))));
        const quint64 b = m_queue->add(TransferKind::Copy, {src(QStringLiteral("s.txt"))}, dst(QStringLiteral("b")));
        const quint64 c = m_queue->add(TransferKind::Copy, {src(QStringLiteral("s.txt"))}, dst(QStringLiteral("c")));
        m_queue->moveUp(c);
        QList<quint64> order;
        for (const TransferTaskInfo &info : m_queue->tasks())
            order << info.id;
        QCOMPARE(order, (QList<quint64>{running, c, b}));
        m_queue->moveUp(c); // the running task is not passed
        order.clear();
        for (const TransferTaskInfo &info : m_queue->tasks())
            order << info.id;
        QCOMPARE(order, (QList<quint64>{running, c, b}));
        m_fs->blockDelayMs = 0;
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, b), TransferState::Done, kWaitMs);

        // At most 20 finished tasks are kept, and a failed one through all of them (024-fix-1).
        QVERIFY(writeFile(src(QStringLiteral("locked.txt")), "l"));
        m_fs->setUnreadable({QStringLiteral("locked.txt")});
        const quint64 failed = m_queue->add(TransferKind::Copy, {src(QStringLiteral("locked.txt"))}, dst(QStringLiteral("b")));
        QList<quint64> ids;
        for (int i = 0; i < TransferQueue::kKeptFinished + 5; ++i) {
            const QString folder = dst(QStringLiteral("k%1").arg(i));
            QVERIFY(QDir().mkpath(folder));
            ids << m_queue->add(TransferKind::Copy, {src(QStringLiteral("s.txt"))}, folder);
        }
        QTRY_VERIFY_WITH_TIMEOUT(!m_queue->hasActiveTasks(), kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->tasks().size(), TransferQueue::kKeptFinished + 1, kWaitMs);
        QVERIFY(m_queue->task(failed) && m_queue->task(failed)->hasFailed());
        QVERIFY(m_queue->task(ids.last()) && !m_queue->task(ids.last())->hasFailed());
        QVERIFY(!m_queue->task(running));

        m_queue->remove(failed); // "Закрити"
        QVERIFY(!m_queue->task(failed));
        QVERIFY(QFile::exists(src(QStringLiteral("locked.txt"))));

        m_queue->clearFinished();
        QVERIFY(m_queue->tasks().isEmpty());
    }

    // ---------------------------------------------------------------- conflicts (020-fix-8)
    // docs/design/transfer-conflicts.md: every object is classified while counting; only
    // different files ask, once per task; everything else goes on meanwhile.

    // Section 1, every row in one task, and section 2: the rest goes while the question waits.
    void everyKindClassifiedAndOnlyDifferentFilesWait()
    {
        QVERIFY(writeFile(src(QStringLiteral("new.txt")), "new", kOld));
        QVERIFY(writeFile(src(QStringLiteral("same.txt")), "same", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("same.txt")), "same", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/inner-new.txt")), "in", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/inner-same.txt")), "s", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("dir/inner-same.txt")), "s", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("dir/keep.txt")), "k", kOld));
        QVERIFY(writeFile(src(QStringLiteral("thing")), "a file", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("thing/inside.txt")), "i", kOld));
        QVERIFY(writeFile(src(QStringLiteral("diff.txt")), "incoming", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("diff.txt")), "existing!", kOld));
        const QStringList sources{src(QStringLiteral("new.txt")), src(QStringLiteral("same.txt")),
                                  src(QStringLiteral("dir")), src(QStringLiteral("thing")),
                                  src(QStringLiteral("diff.txt"))};
        const quint64 id = m_queue->add(TransferKind::Copy, sources, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);

        TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.question);
        QCOMPARE(info.question->files.size(), 1); // only the different file asks
        const TransferConflict conflict = info.question->files.first();
        QVERIFY(conflict.source.endsWith(QLatin1String("diff.txt")));
        QCOMPARE(QFileInfo(conflict.targetPath).fileName(), QStringLiteral("diff.txt"));
        QCOMPARE(conflict.incoming.size, 8);
        QCOMPARE(conflict.existing.size, 9);
        QCOMPARE(conflict.incoming.modifiedUtc, kNew);
        QCOMPARE(conflict.existing.modifiedUtc, kOld);
        QCOMPARE(info.question->sameFiles, 2);     // same.txt, dir/inner-same.txt
        QCOMPARE(info.question->mergedFolders, 1); // dir
        // Everything else is done already: new, merged, saved as "(2)", left alone.
        QCOMPARE(readFile(dst(QStringLiteral("new.txt"))), QByteArray("new"));
        QCOMPARE(readFile(dst(QStringLiteral("dir/inner-new.txt"))), QByteArray("in"));
        QCOMPARE(readFile(dst(QStringLiteral("dir/keep.txt"))), QByteArray("k"));
        QVERIFY(QFileInfo(dst(QStringLiteral("thing"))).isDir());
        QCOMPARE(readFile(dst(QStringLiteral("thing (2)"))), QByteArray("a file"));
        QCOMPARE(info.alreadyThere, 2);
        QCOMPARE(info.savedAsNumbered, 1);
        QCOMPARE(info.doneFiles, info.totalFiles - 1);
        // Nothing is replaced without an answer.
        QTest::qWait(300);
        QCOMPARE(stateOf(*m_queue, id), TransferState::DecisionNeeded);
        QCOMPARE(readFile(dst(QStringLiteral("diff.txt"))), QByteArray("existing!"));

        QVERIFY(m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::Incoming)));
        QVERIFY(!m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::Existing))); // once
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        info = *m_queue->task(id);
        QVERIFY(!info.question);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(readFile(dst(QStringLiteral("diff.txt"))), QByteArray("incoming"));
        QCOMPARE(info.totalFiles, 6); // new, same, inner-new, inner-same, thing, diff
        QCOMPARE(info.copiedFiles, 4); // new.txt, inner-new.txt, "thing (2)", diff.txt
        QCOMPARE(info.alreadyThere, 2);
        QCOMPARE(info.savedAsNumbered, 1);
        QCOMPARE(info.keptExisting, 0);
        QCOMPARE(info.doneFiles, info.totalFiles);
        QCOMPARE(info.doneBytes, info.totalBytes);
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    // No different file: no question at all, the task just runs (sections 1 and 7).
    void sameFilesNeverAsk()
    {
        for (int i = 0; i < 20; ++i) {
            QVERIFY(writeFile(src(QStringLiteral("pack/f%1.txt").arg(i)), "x", kOld));
            QVERIFY(writeFile(dst(QStringLiteral("pack/f%1.txt").arg(i)), "x", kOld));
        }
        QVERIFY(writeFile(src(QStringLiteral("pack/sub/n.txt")), "n", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("pack"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(info.state, TransferState::Done);
        QCOMPARE(info.alreadyThere, 20);
        QCOMPARE(info.copiedFiles, 1);
        QCOMPARE(m_fs->copyCalls.load(), 1);
        QCOMPARE(readFile(dst(QStringLiteral("pack/sub/n.txt"))), QByteArray("n"));
        QCOMPARE(info.doneFiles, info.totalFiles);
    }

    // Same name and size but another time is a different file; another size too.
    void sameNeedsSizeAndTime()
    {
        QVERIFY(writeFile(src(QStringLiteral("time.txt")), "abc", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("time.txt")), "abc", kOld));
        QVERIFY(writeFile(src(QStringLiteral("size.txt")), "abcd", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("size.txt")), "abc", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("time.txt")), src(QStringLiteral("size.txt"))},
                                        m_target);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->question.has_value(), kWaitMs);
        QCOMPARE(m_queue->task(id)->question->files.size(), 2);
        QCOMPARE(m_queue->task(id)->question->sameFiles, 0);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Existing)), 1);
        QCOMPARE(m_queue->task(id)->keptExisting, 2);
        QCOMPARE(m_queue->task(id)->copiedFiles, 0);
        QCOMPARE(readFile(dst(QStringLiteral("size.txt"))), QByteArray("abc"));
    }

    // A type clash both ways: never replaced, the incoming one is saved as " (2)".
    void typeClashKeepsBoth()
    {
        QVERIFY(writeFile(src(QStringLiteral("thing")), "file"));
        QVERIFY(writeFile(dst(QStringLiteral("thing/inside.txt")), "i"));
        QVERIFY(writeFile(src(QStringLiteral("folder/x.txt")), "x"));
        QVERIFY(writeFile(dst(QStringLiteral("folder")), "a file"));
        QVERIFY(writeFile(dst(QStringLiteral("folder (2)")), "taken"));
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("thing")), src(QStringLiteral("folder"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.savedAsNumbered, 2);
        QVERIFY(QFileInfo(dst(QStringLiteral("thing"))).isDir());
        QCOMPARE(readFile(dst(QStringLiteral("thing (2)"))), QByteArray("file"));
        QCOMPARE(readFile(dst(QStringLiteral("folder"))), QByteArray("a file"));
        QCOMPARE(readFile(dst(QStringLiteral("folder (3)/x.txt"))), QByteArray("x"));
        QCOMPARE(info.publishedNames, (QStringList{QStringLiteral("thing (2)"), QStringLiteral("folder (3)")}));
    }

    // Many different files in nested merged folders: one question with all of them.
    void differentFilesAskOnce()
    {
        const QStringList names{QStringLiteral("a.txt"), QStringLiteral("sub/b.txt"),
                                QStringLiteral("sub/deep/c.txt"), QStringLiteral("other/d.txt")};
        for (const QString &name : names) {
            QVERIFY(writeFile(src(QStringLiteral("pack/") + name), "incoming", kNew));
            QVERIFY(writeFile(dst(QStringLiteral("pack/") + name), "old", kOld));
        }
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("pack"))}, m_target);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->question.has_value(), kWaitMs);
        const TransferQuestion question = *m_queue->task(id)->question;
        QCOMPARE(question.files.size(), 4);
        QCOMPARE(question.mergedFolders, 4); // pack, sub, sub/deep, other
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 1);
        for (const QString &name : names)
            QCOMPARE(readFile(dst(QStringLiteral("pack/") + name)), QByteArray("incoming"));
        QCOMPARE(m_queue->task(id)->copiedFiles, 4);
    }

    // Section 3: the four answers for all different files.
    void outcomeForAll_data()
    {
        QTest::addColumn<int>("outcome");
        QTest::addColumn<QByteArray>("a");     // incoming newer
        QTest::addColumn<QByteArray>("b");     // incoming older
        QTest::addColumn<QByteArray>("aTwo");  // "a (2).txt", empty: none
        QTest::addColumn<QByteArray>("bTwo");
        QTest::addColumn<int>("copied");
        QTest::addColumn<int>("kept");
        QTest::addColumn<int>("numbered");
        QTest::newRow("new ones") << int(ConflictOutcome::Incoming) << QByteArray("in-a") << QByteArray("in-b")
                                  << QByteArray() << QByteArray() << 2 << 0 << 0;
        QTest::newRow("existing ones") << int(ConflictOutcome::Existing) << QByteArray("ex-a")
                                       << QByteArray("ex-b") << QByteArray() << QByteArray() << 0 << 2 << 0;
        QTest::newRow("the newer") << int(ConflictOutcome::Newer) << QByteArray("in-a") << QByteArray("ex-b")
                                   << QByteArray() << QByteArray() << 1 << 1 << 0;
        QTest::newRow("both") << int(ConflictOutcome::Both) << QByteArray("ex-a") << QByteArray("ex-b")
                              << QByteArray("in-a") << QByteArray("in-b") << 2 << 0 << 2;
    }

    void outcomeForAll()
    {
        QFETCH(int, outcome);
        QFETCH(QByteArray, a);
        QFETCH(QByteArray, b);
        QFETCH(QByteArray, aTwo);
        QFETCH(QByteArray, bTwo);
        QFETCH(int, copied);
        QFETCH(int, kept);
        QFETCH(int, numbered);
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "in-a", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "ex-a", kOld));
        QVERIFY(writeFile(src(QStringLiteral("b.txt")), "in-b", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("b.txt")), "ex-b", kNew));
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("a.txt")), src(QStringLiteral("b.txt"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(static_cast<ConflictOutcome>(outcome))), 1);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), a);
        QCOMPARE(readFile(dst(QStringLiteral("b.txt"))), b);
        QCOMPARE(readFile(dst(QStringLiteral("a (2).txt"))), aTwo);
        QCOMPARE(readFile(dst(QStringLiteral("b (2).txt"))), bTwo);
        QCOMPARE(info.copiedFiles, copied);
        QCOMPARE(info.keptExisting, kept);
        QCOMPARE(info.savedAsNumbered, numbered);
        QCOMPARE(info.doneFiles, info.totalFiles);
        QCOMPARE(info.doneBytes, info.totalBytes);
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    // "The newer of the two" with the same time (another size): the existing one stays.
    void newerWithEqualTimesKeepsExisting()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "longer", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "short", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Newer)), 1);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("short"));
        QCOMPARE(m_queue->task(id)->keptExisting, 1);
    }

    // Section 4: one row per different file, each with its own choice. A PerFile answer must
    // have one row per file.
    void decideForEach()
    {
        const QStringList names{QStringLiteral("1.txt"), QStringLiteral("2.txt"), QStringLiteral("3.txt")};
        for (const QString &name : names) {
            QVERIFY(writeFile(src(name), "in-" + name.toLatin1(), kNew));
            QVERIFY(writeFile(dst(name), "ex-" + name.toLatin1(), kOld));
        }
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(names[0]), src(names[1]), src(names[2])}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        const TransferQuestion question = *m_queue->task(id)->question;
        QCOMPARE(question.files.size(), 3);
        KeepVersions incoming;
        incoming.incoming = true;
        KeepVersions existing;
        existing.existing = true;
        KeepVersions both;
        both.incoming = both.existing = true;
        QHash<QString, KeepVersions> wanted{{names[0], incoming}, {names[1], existing}, {names[2], both}};
        QList<KeepVersions> rows;
        for (const TransferConflict &file : question.files)
            rows.append(wanted.value(QFileInfo(file.source).fileName()));
        QVERIFY(!m_queue->answer(id, ConflictAnswer::each(rows.mid(0, 2)))); // a row missing
        QVERIFY(m_queue->answer(id, ConflictAnswer::each(rows)));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(readFile(dst(QStringLiteral("1.txt"))), QByteArray("in-1.txt"));
        QCOMPARE(readFile(dst(QStringLiteral("2.txt"))), QByteArray("ex-2.txt"));
        QCOMPARE(readFile(dst(QStringLiteral("3.txt"))), QByteArray("ex-3.txt"));
        QCOMPARE(readFile(dst(QStringLiteral("3 (2).txt"))), QByteArray("in-3.txt"));
        QCOMPARE(info.copiedFiles, 2);
        QCOMPARE(info.keptExisting, 1);
        QCOMPARE(info.savedAsNumbered, 1);
        QCOMPARE(info.doneFiles, info.totalFiles);
    }

    void answerOnlyWhileAsked()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "a"));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QVERIFY(!m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::Incoming)));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QVERIFY(!m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::Incoming)));
        QVERIFY(!m_queue->answer(12345, ConflictAnswer::all(ConflictOutcome::Incoming)));
    }

    // The rest of the queue goes on while a task waits for its answer.
    void otherTasksGoOnWhileOneWaits()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "old", kOld));
        QVERIFY(writeFile(src(QStringLiteral("other.txt")), "o"));
        QVERIFY(QDir().mkpath(apart(QStringLiteral("elsewhere"))));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        const quint64 next = m_queue->add(TransferKind::Copy, {src(QStringLiteral("other.txt"))},
                                          apart(QStringLiteral("elsewhere")));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, next), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("old"));
        QVERIFY(m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::Incoming)));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("new"));
    }

    void cancelWhileWaitingForDecision()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "old", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        m_queue->cancel(id);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Cancelled, kWaitMs);
        QVERIFY(!m_queue->task(id)->question);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("old"));
    }

    // Names compare by the target disk's rules: case-insensitive on Windows and macOS.
    void namesCompareByTheDiskRules()
    {
        QVERIFY(writeFile(src(QStringLiteral("Photo.JPG")), "incoming", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("photo.jpg")), "existing", kOld));
        const bool insensitive = platform::defaultPathCaseSensitivity(m_target) == Qt::CaseInsensitive;
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("Photo.JPG"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), insensitive ? 1 : 0);
        const QStringList entries = QDir(m_target).entryList(QDir::Files);
        if (insensitive) {
            QCOMPARE(entries, QStringList{QStringLiteral("photo.jpg")}); // the existing name stays
            QCOMPARE(readFile(dst(QStringLiteral("photo.jpg"))), QByteArray("incoming"));
        } else {
            QCOMPARE(entries.size(), 2);
            QCOMPARE(readFile(dst(QStringLiteral("photo.jpg"))), QByteArray("existing"));
        }
    }

    // NFC and NFD spellings of one name are one name.
    void namesCompareInNormalizedUnicode()
    {
        const QString nfc = QStringLiteral("café.txt");
        const QString nfd = QStringLiteral("café.txt");
        QVERIFY(writeFile(src(nfc), "same", kOld));
        QVERIFY(writeFile(dst(nfd), "same", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(nfc)}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        QCOMPARE(m_queue->task(id)->alreadyThere, 1);
        QCOMPARE(m_queue->task(id)->copiedFiles, 0);
        QCOMPARE(QDir(m_target).entryList(QDir::Files).size(), 1);
    }

    // Section 6: F5 with the same folder on both sides. The window says so before adding a
    // task; the engine alone finds every file the same and changes nothing.
    void copyIntoTheSameFolderChangesNothing()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "a", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/b.txt")), "b", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("a.txt")), src(QStringLiteral("dir"))}, m_source);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.sameObject, 2); // the same file: nothing to do (020-fix-9)
        QCOMPARE(info.copiedFiles, 0);
        QCOMPARE(m_fs->copyCalls.load(), 0);
        QCOMPARE(QDir(m_source).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size(), 2);
    }

    // ---------------------------------------------------------------- folders in the result (020-fix-11)

    // An empty folder is one folder, never "0": copied, moved across volumes, renamed on one.
    void emptyFolderCountsAsOneFolder_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<bool>("otherVolume");
        QTest::newRow("copy") << int(TransferKind::Copy) << false;
        QTest::newRow("move on one volume") << int(TransferKind::Move) << false;
        QTest::newRow("move across volumes") << int(TransferKind::Move) << true;
    }
    void emptyFolderCountsAsOneFolder()
    {
        QFETCH(int, kind);
        QFETCH(bool, otherVolume);
        if (otherVolume)
            m_fs->otherVolume = QDir::cleanPath(m_target);
        QVERIFY(QDir().mkpath(src(QStringLiteral("empty"))));
        const quint64 id = m_queue->add(TransferKind(kind), {src(QStringLiteral("empty"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.copiedFiles, 0);
        QCOMPARE(info.copiedFolders, 1);
        QVERIFY(QFileInfo(dst(QStringLiteral("empty"))).isDir());
        QCOMPARE(QFileInfo::exists(src(QStringLiteral("empty"))), kind == int(TransferKind::Copy));
    }

    // A tree of 3 folders and 5 files into an empty target: 5 files, 3 folders. A move on one
    // volume renames the top folder only: 1 folder, its files not counted.
    void treeCountsFilesAndNewFolders_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<bool>("otherVolume");
        QTest::addColumn<int>("files");
        QTest::addColumn<int>("folders");
        QTest::newRow("copy") << int(TransferKind::Copy) << false << 5 << 3;
        QTest::newRow("move across volumes") << int(TransferKind::Move) << true << 5 << 3;
        QTest::newRow("move on one volume") << int(TransferKind::Move) << false << 0 << 1;
    }
    void treeCountsFilesAndNewFolders()
    {
        QFETCH(int, kind);
        QFETCH(bool, otherVolume);
        QFETCH(int, files);
        QFETCH(int, folders);
        if (otherVolume)
            m_fs->otherVolume = QDir::cleanPath(m_target);
        for (const char *name : {"tree/a.txt", "tree/b.txt", "tree/x/c.txt", "tree/x/y/d.txt", "tree/x/y/e.txt"})
            QVERIFY(writeFile(src(QLatin1String(name)), name));
        const quint64 id = m_queue->add(TransferKind(kind), {src(QStringLiteral("tree"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.copiedFiles, files);
        QCOMPARE(info.copiedFolders, folders);
        QCOMPARE(readFile(dst(QStringLiteral("tree/x/y/e.txt"))), QByteArray("tree/x/y/e.txt"));
    }

    // Into a target where the folders exist: they are merged, not new; the files count.
    void mergedFoldersAreNotNew()
    {
        for (const char *name : {"tree/a.txt", "tree/x/c.txt", "tree/x/y/d.txt", "tree/x/z/f.txt"})
            QVERIFY(writeFile(src(QLatin1String(name)), name));
        QVERIFY(QDir().mkpath(dst(QStringLiteral("tree/x/y"))));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("tree"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.copiedFiles, 4);
        QCOMPARE(info.copiedFolders, 1); // only "z" is new
    }

    // ---------------------------------------------------------------- data safety (020-fix-9)

    // A1: the folder the files are in, reached under another path (a junction on Windows, a
    // symbolic link elsewhere). Copy and move change nothing and delete nothing.
    void sameFileThroughAFolderAlias_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("copy") << int(TransferKind::Copy);
        QTest::newRow("move") << int(TransferKind::Move);
    }
    void sameFileThroughAFolderAlias()
    {
        QFETCH(int, kind);
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "a", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/b.txt")), "b", kOld));
        const QString alias = beside(QStringLiteral("alias"));
        QVERIFY(duo::tests::makeFolderAlias(m_source, alias));
        const quint64 id = m_queue->add(TransferKind(kind), {src(QStringLiteral("a.txt")), src(QStringLiteral("dir"))},
                                        alias);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.sameObject, 2);
        QCOMPARE(info.copiedFiles, 0);
        QCOMPARE(info.alreadyThere, 0);
        QCOMPARE(m_fs->copyCalls.load(), 0);
        QCOMPARE(m_fs->takeLog(), QStringList{});
        QCOMPARE(readFile(src(QStringLiteral("a.txt"))), QByteArray("a"));
        QCOMPARE(readFile(src(QStringLiteral("dir/b.txt"))), QByteArray("b"));
    }

    // A1: the same folder written in another letter case, on a disk that ignores case.
    void sameFileThroughAnotherLetterCase()
    {
        if (platform::defaultPathCaseSensitivity(m_source) != Qt::CaseInsensitive)
            QSKIP("this disk tells letter case apart: another case is another folder here");
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "a", kOld));
        const QString upper = beside(QStringLiteral("SOURCE")); // the folder is "source"
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("a.txt"))}, upper);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.sameObject, 1);
        QCOMPARE(m_fs->takeLog(), QStringList{});
        QCOMPARE(readFile(src(QStringLiteral("a.txt"))), QByteArray("a"));
    }

    // A1: a folder merged onto a folder of the same name that is an alias of the source. The
    // merge must not delete the "duplicates", which are the source files themselves.
    void mergeOntoAnAliasOfTheSourceChangesNothing_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("same");
        QTest::newRow("copy") << int(TransferKind::Copy) << 2;
        QTest::newRow("move") << int(TransferKind::Move) << 1; // a move on one volume counts objects
    }
    void mergeOntoAnAliasOfTheSourceChangesNothing()
    {
        QFETCH(int, kind);
        QFETCH(int, same);
        QVERIFY(writeFile(src(QStringLiteral("dir/a.txt")), "a", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/sub/b.txt")), "b", kOld));
        QVERIFY(duo::tests::makeFolderAlias(src(QStringLiteral("dir")), dst(QStringLiteral("dir"))));
        const quint64 id = m_queue->add(TransferKind(kind), {src(QStringLiteral("dir"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.sameObject, same);
        QCOMPARE(info.copiedFiles, 0);
        QCOMPARE(m_fs->takeLog(), QStringList{});
        QCOMPARE(readFile(src(QStringLiteral("dir/a.txt"))), QByteArray("a"));
        QCOMPARE(readFile(src(QStringLiteral("dir/sub/b.txt"))), QByteArray("b"));
    }

    // A1: the existing file is a symbolic link to the incoming one.
    void fileLinkToTheIncomingFileIsTheSameFile()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "a", kOld));
        if (!duo::tests::makeSymbolicLink(src(QStringLiteral("a.txt")), dst(QStringLiteral("a.txt")), false))
            QSKIP("the OS refused a file symbolic link (Windows needs Developer Mode or admin rights)");
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("a.txt"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.sameObject, 1);
        QCOMPARE(m_fs->takeLog(), QStringList{});
        QCOMPARE(readFile(src(QStringLiteral("a.txt"))), QByteArray("a"));
        QVERIFY(QFileInfo(dst(QStringLiteral("a.txt"))).isSymLink());
    }

    // A2: a target that is inside the source when links are followed is refused before the start.
    void intoItselfThroughALinkRefused()
    {
        QVERIFY(writeFile(src(QStringLiteral("dir/sub/a.txt")), "a"));
        const QString alias = beside(QStringLiteral("alias-of-sub"));
        QVERIFY(duo::tests::makeFolderAlias(src(QStringLiteral("dir/sub")), alias));
        // A loop: a link inside the folder back to the folder itself.
        QVERIFY(duo::tests::makeFolderAlias(src(QStringLiteral("dir")), src(QStringLiteral("dir/sub/back"))));
        for (const QString &target : {alias, src(QStringLiteral("dir/sub/back"))}) {
            for (const TransferKind kind : {TransferKind::Copy, TransferKind::Move}) {
                const quint64 id = m_queue->add(kind, {src(QStringLiteral("dir"))}, target);
                QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Failed, kWaitMs);
                const TransferTaskInfo info = *m_queue->task(id);
                QVERIFY(info.problem);
                QCOMPARE(info.problem->kind, TransferProblem::Kind::IntoItself);
                QCOMPARE(m_fs->copyCalls.load(), 0);
                QCOMPARE(m_fs->takeLog(), QStringList{});
                m_queue->remove(id);
            }
        }
        QCOMPARE(readFile(src(QStringLiteral("dir/sub/a.txt"))), QByteArray("a"));
    }

    // Tasks through an alias of the same folder wait for each other like tasks into one folder.
    void tasksThroughAnAliasOverlap()
    {
        m_fs->blockDelayMs = 30;
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), QByteArray(8 * 1024 * 1024, 'x')));
        QVERIFY(writeFile(src(QStringLiteral("s.txt")), "s"));
        const QString alias = beside(QStringLiteral("alias-of-target"));
        QVERIFY(duo::tests::makeFolderAlias(m_target, alias));
        const quint64 first = m_queue->add(TransferKind::Copy, {src(QStringLiteral("big.bin"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Running, kWaitMs);
        m_queue->pause(first);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Paused, kWaitMs);
        const quint64 second = m_queue->add(TransferKind::Copy, {src(QStringLiteral("s.txt"))}, alias);
        QTest::qWait(300);
        QCOMPARE(stateOf(*m_queue, second), TransferState::Queued);
        // The same task again under the other path is not added twice.
        QCOMPARE(m_queue->add(TransferKind::Copy, {src(QStringLiteral("big.bin"))}, alias), quint64(0));
        m_queue->resume(first);
        for (const quint64 id : {first, second})
            QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("s.txt"))), QByteArray("s"));
    }

    // A3: a move to another volume of a folder with a link to a folder outside it. The link
    // goes (it is moved as a link); the folder it points to and its files stay untouched.
    void crossVolumeMoveRemovesOnlyTheLink_data()
    {
        QTest::addColumn<bool>("junction");
        QTest::newRow("junction") << true;
        QTest::newRow("directory symbolic link") << false;
    }
    void crossVolumeMoveRemovesOnlyTheLink()
    {
        QFETCH(bool, junction);
        if (junction && !duo::tests::isWindows())
            QSKIP("junctions exist only on Windows");
        const QString outside = beside(QStringLiteral("outside"));
        QVERIFY(writeFile(outside + QStringLiteral("/keep1.txt"), "k1"));
        QVERIFY(writeFile(outside + QStringLiteral("/deep/keep2.txt"), "k2"));
        QVERIFY(writeFile(src(QStringLiteral("dir/own.txt")), "own"));
        const QString link = src(QStringLiteral("dir/link"));
        if (junction)
            QVERIFY(duo::tests::makeJunction(outside, link));
        else if (!duo::tests::makeSymbolicLink(outside, link))
            QSKIP("the OS refused a directory symbolic link (Windows needs Developer Mode or admin rights)");
        m_fs->otherVolume = QDir::cleanPath(m_target);
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("dir"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY2(info.failures.isEmpty(), qPrintable(info.failures.value(0).detail));
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("dir"))));
        QCOMPARE(readFile(outside + QStringLiteral("/keep1.txt")), QByteArray("k1"));
        QCOMPARE(readFile(outside + QStringLiteral("/deep/keep2.txt")), QByteArray("k2"));
        QCOMPARE(readFile(dst(QStringLiteral("dir/own.txt"))), QByteArray("own"));
        const QFileInfo moved(dst(QStringLiteral("dir/link")));
        QVERIFY(junction ? moved.isJunction() : moved.isSymLink());
        // The files behind the link are not counted as the task's own.
        QCOMPARE(info.totalFiles, 2);
        QCOMPARE(readFile(dst(QStringLiteral("dir/link/keep1.txt"))), QByteArray("k1"));
    }

    // A4: the precision rule.
    void timePrecisionFromTheFileSystem_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<int>("precision");
        QTest::addColumn<bool>("fat32");
        QTest::newRow("FAT32") << QStringLiteral("FAT32") << int(TimePrecision::Fat) << true;
        QTest::newRow("FAT") << QStringLiteral("FAT") << int(TimePrecision::Fat) << true;
        QTest::newRow("vfat") << QStringLiteral("vfat") << int(TimePrecision::Fat) << true;
        QTest::newRow("msdos") << QStringLiteral("msdos") << int(TimePrecision::Fat) << true;
        QTest::newRow("exFAT") << QStringLiteral("exFAT") << int(TimePrecision::ExFat) << false;
        QTest::newRow("exfat") << QStringLiteral("exfat") << int(TimePrecision::ExFat) << false;
        QTest::newRow("NTFS") << QStringLiteral("NTFS") << int(TimePrecision::Fine) << false;
        QTest::newRow("ext4") << QStringLiteral("ext4") << int(TimePrecision::Fine) << false;
        QTest::newRow("apfs") << QStringLiteral("apfs") << int(TimePrecision::Fine) << false;
        QTest::newRow("unknown") << QString() << int(TimePrecision::Fine) << false;
    }
    void timePrecisionFromTheFileSystem()
    {
        QFETCH(QString, type);
        QFETCH(int, precision);
        QFETCH(bool, fat32);
        QCOMPARE(int(timePrecisionOf(type)), precision);
        QCOMPARE(isFat32(type), fat32);
        QCOMPARE(coarser(TimePrecision::Fine, timePrecisionOf(type)), timePrecisionOf(type));
        QCOMPARE(coarser(timePrecisionOf(type), TimePrecision::Fat), TimePrecision::Fat);
    }

    void timesCompareToThePrecision_data()
    {
        QTest::addColumn<int>("precision");
        QTest::addColumn<qint64>("apartMs"); // a = b + apartMs
        QTest::addColumn<int>("order");
        QTest::addColumn<bool>("hourShift");
        QTest::newRow("NTFS same") << int(TimePrecision::Fine) << qint64(0) << 0 << false;
        QTest::newRow("NTFS 1 ms") << int(TimePrecision::Fine) << qint64(1) << 1 << false;
        QTest::newRow("NTFS -1 ms") << int(TimePrecision::Fine) << qint64(-1) << -1 << false;
        QTest::newRow("NTFS 1 h") << int(TimePrecision::Fine) << qint64(3600000) << 1 << false;
        QTest::newRow("exFAT 9 ms") << int(TimePrecision::ExFat) << qint64(9) << 0 << false;
        QTest::newRow("exFAT 10 ms") << int(TimePrecision::ExFat) << qint64(10) << 1 << false;
        QTest::newRow("exFAT -10 ms") << int(TimePrecision::ExFat) << qint64(-10) << -1 << false;
        QTest::newRow("exFAT 1 h") << int(TimePrecision::ExFat) << qint64(3600000) << 1 << true;
        QTest::newRow("exFAT 1 h 5 ms") << int(TimePrecision::ExFat) << qint64(3600005) << 1 << true;
        QTest::newRow("exFAT 1 h 20 ms") << int(TimePrecision::ExFat) << qint64(3600020) << 1 << false;
        QTest::newRow("FAT 1 s") << int(TimePrecision::Fat) << qint64(1000) << 0 << false;
        QTest::newRow("FAT 1.999 s") << int(TimePrecision::Fat) << qint64(1999) << 0 << false;
        QTest::newRow("FAT -1.999 s") << int(TimePrecision::Fat) << qint64(-1999) << 0 << false;
        QTest::newRow("FAT 2 s") << int(TimePrecision::Fat) << qint64(2000) << 1 << false;
        QTest::newRow("FAT -2 s") << int(TimePrecision::Fat) << qint64(-2000) << -1 << false;
        QTest::newRow("FAT 1 h") << int(TimePrecision::Fat) << qint64(3600000) << 1 << true;
        QTest::newRow("FAT -1 h") << int(TimePrecision::Fat) << qint64(-3600000) << -1 << true;
        QTest::newRow("FAT 1 h 1 s") << int(TimePrecision::Fat) << qint64(3601000) << 1 << true;
        QTest::newRow("FAT 1 h 3 s") << int(TimePrecision::Fat) << qint64(3603000) << 1 << false;
        QTest::newRow("FAT 2 h") << int(TimePrecision::Fat) << qint64(7200000) << 1 << false;
    }
    void timesCompareToThePrecision()
    {
        QFETCH(int, precision);
        QFETCH(qint64, apartMs);
        QFETCH(int, order);
        QFETCH(bool, hourShift);
        const QDateTime a = kOld.addMSecs(apartMs);
        QCOMPARE(compareTimes(a, kOld, TimePrecision(precision)), order);
        QCOMPARE(compareTimes(kOld, a, TimePrecision(precision)), -order);
        QCOMPARE(isHourShift(a, kOld, TimePrecision(precision)), hourShift);
        QCOMPARE(isHourShift(kOld, a, TimePrecision(precision)), hourShift);
    }

    // A4 in a task: a file 1 s apart on a FAT target is the same file; on exFAT it is not.
    void sameFileToTheTargetPrecision_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<bool>("same");
        QTest::newRow("FAT32") << QStringLiteral("FAT32") << true;
        QTest::newRow("exFAT") << QStringLiteral("exFAT") << false;
        QTest::newRow("own type") << QString() << false;
    }
    void sameFileToTheTargetPrecision()
    {
        QFETCH(QString, type);
        QFETCH(bool, same);
        if (!type.isEmpty())
            m_fs->setType(m_target, type);
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "same", kOld.addMSecs(1500)));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "same", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), same ? 0 : 1);
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(info.alreadyThere, same ? 1 : 0);
        QCOMPARE(info.copiedFiles, same ? 0 : 1);
    }

    // A4: "Новіші з двох" on FAT. An exact hour apart (a daylight-saving change) is never
    // replaced by itself; 3 s newer is replaced; 1 s newer is the same file.
    void newerOnFatKeepsAnHourShift()
    {
        m_fs->setType(m_target, QStringLiteral("FAT32"));
        QVERIFY(writeFile(src(QStringLiteral("hour.txt")), "in-h", kOld.addSecs(3600)));
        QVERIFY(writeFile(dst(QStringLiteral("hour.txt")), "ex-h", kOld));
        QVERIFY(writeFile(src(QStringLiteral("later.txt")), "in-l", kOld.addSecs(3)));
        QVERIFY(writeFile(dst(QStringLiteral("later.txt")), "ex-l", kOld));
        QVERIFY(writeFile(src(QStringLiteral("close.txt")), "in-c", kOld.addSecs(1)));
        QVERIFY(writeFile(dst(QStringLiteral("close.txt")), "in-c", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("hour.txt")), src(QStringLiteral("later.txt")),
                                         src(QStringLiteral("close.txt"))},
                                        m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Newer)), 1);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(readFile(dst(QStringLiteral("hour.txt"))), QByteArray("ex-h"));
        QCOMPARE(readFile(dst(QStringLiteral("later.txt"))), QByteArray("in-l"));
        QCOMPARE(info.alreadyThere, 1);
        QCOMPARE(info.copiedFiles, 1);
        QCOMPARE(info.keptExisting, 1);
    }

    // A5: a file of 4 GiB or more onto FAT32 is refused before any write; the rest is copied.
    void tooLargeForFat32Refused()
    {
        const qint64 size = 4LL * 1024 * 1024 * 1024 + 1;
        if (!duo::tests::makeSparseFile(src(QStringLiteral("big.bin")), size))
            QSKIP("this disk could not make a sparse file of 4 GiB + 1 byte");
        QVERIFY(writeFile(src(QStringLiteral("small.txt")), "small"));
        m_fs->setType(m_target, QStringLiteral("FAT32"));
        m_fs->free = 1024 * 1024; // enough for the small one: the big one never counts
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("big.bin")), src(QStringLiteral("small.txt"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(!info.problem);
        QCOMPARE(info.failures.size(), 1);
        QCOMPARE(info.failures.first().kind, TransferErrorKind::TooLargeForFat32);
        QCOMPARE(info.failures.first().item.source, src(QStringLiteral("big.bin")));
        QCOMPARE(info.copiedFiles, 1);
        QCOMPARE(readFile(dst(QStringLiteral("small.txt"))), QByteArray("small"));
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("big.bin"))));
        QVERIFY(temporaryFiles(m_target).isEmpty());
        QCOMPARE(m_fs->blocks.load(), 1); // only the small file was read
    }

    // Section 6: with "New ones" the replaced files free their space, so only the difference
    // is needed.
    void notEnoughSpaceCountsWhatReplacedFilesFree()
    {
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), pattern(5000), kNew));
        QVERIFY(writeFile(dst(QStringLiteral("big.bin")), pattern(4000), kOld));
        QVERIFY(writeFile(src(QStringLiteral("small.bin")), pattern(300), kNew));
        m_fs->free = 1200; // 1000 for big.bin, 300 for small.bin
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("big.bin")), src(QStringLiteral("small.bin"))},
                                        m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Failed, kWaitMs);
        QCOMPARE(m_queue->task(id)->problem->kind, TransferProblem::Kind::NotEnoughSpace);
        QCOMPARE(m_queue->task(id)->problem->neededBytes, 1300);
        QVERIFY(!m_queue->task(id)->question); // refused before any question
        QCOMPARE(m_fs->copyCalls.load(), 0);

        m_fs->free = 1300;
        m_queue->retry(id);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 1);
        QCOMPARE(QFileInfo(dst(QStringLiteral("big.bin"))).size(), 5000);
    }

    // ---------------------------------------------------------------- moves (section 5)

    // The same file on a move: the source copy goes and counts as moved. On one volume and
    // across volumes.
    void sameFileOnMoveRemovesSource_data()
    {
        QTest::addColumn<bool>("acrossVolumes");
        QTest::newRow("one volume") << false;
        QTest::newRow("across volumes") << true;
    }

    void sameFileOnMoveRemovesSource()
    {
        QFETCH(bool, acrossVolumes);
        if (acrossVolumes)
            m_fs->otherVolume = QDir::cleanPath(m_target);
        QVERIFY(writeFile(src(QStringLiteral("dir/same.txt")), "same", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("dir/same.txt")), "same", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/new.txt")), "new", kOld));
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("dir"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Existing)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.copiedFiles, 2); // both moved
        QCOMPARE(info.alreadyThere, 0);
        QCOMPARE(info.leftInSource, 0);
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("dir")))); // emptied, removed
        QCOMPARE(readFile(dst(QStringLiteral("dir/same.txt"))), QByteArray("same"));
        QCOMPARE(readFile(dst(QStringLiteral("dir/new.txt"))), QByteArray("new"));
        QCOMPARE(m_fs->copyCalls.load(), acrossVolumes ? 1 : 0);
        QCOMPARE(info.doneFiles, info.totalFiles);
    }

    // A same-volume move of a folder whose name is free is one rename, with no walk.
    void sameVolumeMoveOfANewFolderIsOneRename()
    {
        for (int i = 0; i < 30; ++i)
            QVERIFY(writeFile(src(QStringLiteral("dir/sub/f%1.txt").arg(i)), "x"));
        m_fs->takeLog();
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("dir"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(m_fs->takeLog(), QStringList{QStringLiteral("publish:dir")});
        QCOMPARE(m_fs->copyCalls.load(), 0);
        QCOMPARE(m_queue->task(id)->totalFiles, 1);
        QCOMPARE(m_queue->task(id)->copiedFiles, 0);
        QCOMPARE(m_queue->task(id)->copiedFolders, 1); // one folder renamed (020-fix-11)
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("dir"))));
    }

    // A same-volume move onto an existing folder merges; the emptied source folder goes.
    void sameVolumeMoveMerge()
    {
        QVERIFY(writeFile(src(QStringLiteral("dir/a.txt")), "a"));
        QVERIFY(writeFile(src(QStringLiteral("dir/sub/b.txt")), "b"));
        QVERIFY(writeFile(dst(QStringLiteral("dir/c.txt")), "c"));
        QVERIFY(writeFile(dst(QStringLiteral("dir/sub/d.txt")), "d"));
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("dir"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Existing)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(m_fs->copyCalls.load(), 0);
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("dir"))));
        QCOMPARE(QDir(dst(QStringLiteral("dir"))).entryList(QDir::Files),
                 (QStringList{QStringLiteral("a.txt"), QStringLiteral("c.txt")}));
        QCOMPARE(QDir(dst(QStringLiteral("dir/sub"))).entryList(QDir::Files),
                 (QStringList{QStringLiteral("b.txt"), QStringLiteral("d.txt")}));
        QCOMPARE(info.doneFiles, info.totalFiles);
        QCOMPARE(info.publishedNames, QStringList{QStringLiteral("dir")});
    }

    // "Existing ones" on a move: the incoming files stay in the source, with their folders,
    // and the result says how many (section 5).
    void keptExistingStayInTheSource_data()
    {
        QTest::addColumn<bool>("acrossVolumes");
        QTest::newRow("one volume") << false;
        QTest::newRow("across volumes") << true;
    }

    void keptExistingStayInTheSource()
    {
        QFETCH(bool, acrossVolumes);
        if (acrossVolumes)
            m_fs->otherVolume = QDir::cleanPath(m_target);
        QVERIFY(writeFile(src(QStringLiteral("dir/a.txt")), "in-a", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("dir/a.txt")), "ex-a", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/sub/b.txt")), "in-b", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("dir/sub/b.txt")), "ex-b", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/sub/c.txt")), "c", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/other/d.txt")), "d", kOld));
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("dir"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Existing)), 1);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.leftInSource, 2);
        QCOMPARE(info.keptExisting, 0);
        // c.txt, and other/: one renamed folder, or a new folder with other/d.txt (020-fix-11).
        QCOMPARE(info.copiedFiles, acrossVolumes ? 2 : 1);
        QCOMPARE(info.copiedFolders, 1);
        QCOMPARE(readFile(src(QStringLiteral("dir/a.txt"))), QByteArray("in-a"));
        QCOMPARE(readFile(src(QStringLiteral("dir/sub/b.txt"))), QByteArray("in-b"));
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("dir/sub/c.txt"))));
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("dir/other"))));
        QCOMPARE(readFile(dst(QStringLiteral("dir/a.txt"))), QByteArray("ex-a"));
        QCOMPARE(readFile(dst(QStringLiteral("dir/sub/c.txt"))), QByteArray("c"));
        QCOMPARE(readFile(dst(QStringLiteral("dir/other/d.txt"))), QByteArray("d"));
        QCOMPARE(info.doneFiles, info.totalFiles);
    }

    // The author's case (020-fix-3): a folder copied to B, edited there, moved back over the
    // original on one volume. One question for all 50 files; "New ones" renames them over.
    void moveBackOverOriginalNewOnes()
    {
        constexpr int kFiles = 50;
        const QString a = src(QStringLiteral("pack"));
        for (int i = 0; i < kFiles; ++i)
            QVERIFY(writeFile(QDir(a).filePath(QStringLiteral("f%1.txt").arg(i)), "original", kOld));
        const quint64 copy = m_queue->add(TransferKind::Copy, {a}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, copy), TransferState::Done, kWaitMs);
        for (int i = 0; i < kFiles; ++i)
            QVERIFY(writeFile(dst(QStringLiteral("pack/f%1.txt").arg(i)), "edited in B", kNew));

        const quint64 move = m_queue->add(TransferKind::Move, {dst(QStringLiteral("pack"))}, m_source);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(move)->question.has_value(), kWaitMs);
        QCOMPARE(m_queue->task(move)->question->files.size(), kFiles);
        QCOMPARE(answerUntilDone(move, ConflictAnswer::all(ConflictOutcome::Incoming)), 1);
        const TransferTaskInfo info = *m_queue->task(move);
        QCOMPARE(info.state, TransferState::Done);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.totalFiles, kFiles);
        QCOMPARE(info.doneFiles, kFiles);
        QCOMPARE(info.copiedFiles, kFiles);
        QCOMPARE(m_fs->copyCalls.load(), kFiles); // the first copy only; the move renamed
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("pack"))));
        for (int i = 0; i < kFiles; ++i)
            QCOMPARE(readFile(QDir(a).filePath(QStringLiteral("f%1.txt").arg(i))), QByteArray("edited in B"));
    }

    // The same with some files unchanged, a new one in B, a nested folder, and an answer per
    // file: what was kept stays in B, the rest moves, B's emptied folders go.
    void moveBackOverOriginalDecidedForEach()
    {
        const QString a = src(QStringLiteral("pack"));
        for (int i = 0; i < 6; ++i)
            QVERIFY(writeFile(QDir(a).filePath(QStringLiteral("f%1.txt").arg(i)), "o", kOld));
        QVERIFY(writeFile(QDir(a).filePath(QStringLiteral("sub/s.txt")), "o", kOld));
        const quint64 copy = m_queue->add(TransferKind::Copy, {a}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, copy), TransferState::Done, kWaitMs);
        QVERIFY(writeFile(dst(QStringLiteral("pack/only-in-b.txt")), "b"));
        QVERIFY(writeFile(dst(QStringLiteral("pack/f1.txt")), "B1", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("pack/f2.txt")), "B2", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("pack/sub/s.txt")), "Bs", kNew));

        const quint64 move = m_queue->add(TransferKind::Move, {dst(QStringLiteral("pack"))}, m_source);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(move)->question.has_value(), kWaitMs);
        const TransferQuestion question = *m_queue->task(move)->question;
        QCOMPARE(question.files.size(), 3);
        QCOMPARE(question.sameFiles, 4); // f0, f3, f4, f5
        QList<KeepVersions> rows;
        for (const TransferConflict &file : question.files) {
            KeepVersions keep;
            keep.incoming = QFileInfo(file.source).fileName() != QLatin1String("f2.txt");
            keep.existing = !keep.incoming;
            rows.append(keep);
        }
        QVERIFY(m_queue->answer(move, ConflictAnswer::each(rows)));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, move), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(move);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.totalFiles, 8); // 6 files, only-in-b.txt, sub/s.txt
        QCOMPARE(info.doneFiles, info.totalFiles);
        QCOMPARE(info.leftInSource, 1);
        QCOMPARE(info.copiedFiles, 7);
        QCOMPARE(readFile(QDir(a).filePath(QStringLiteral("f1.txt"))), QByteArray("B1"));
        QCOMPARE(readFile(QDir(a).filePath(QStringLiteral("f2.txt"))), QByteArray("o"));
        QCOMPARE(readFile(QDir(a).filePath(QStringLiteral("sub/s.txt"))), QByteArray("Bs"));
        QCOMPARE(readFile(QDir(a).filePath(QStringLiteral("only-in-b.txt"))), QByteArray("b"));
        // In B only what was kept: f2.txt in its folder.
        QCOMPARE(QDir(dst(QStringLiteral("pack"))).entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
                 QStringList{QStringLiteral("f2.txt")});
    }

    // The author's case (020-fix-7): folder "1" (50 files, some nested) copied twice; one
    // answer ("the newer of the two") covers everything inside.
    void folderMergeOneAnswerForEverythingInside()
    {
        const QString one = src(QStringLiteral("1"));
        for (int i = 0; i < 40; ++i)
            QVERIFY(writeFile(QDir(one).filePath(QStringLiteral("f%1.txt").arg(i)), "first", kOld));
        for (int i = 0; i < 10; ++i)
            QVERIFY(writeFile(QDir(one).filePath(QStringLiteral("sub/deeper/s%1.txt").arg(i)), "first", kOld));
        const quint64 first = m_queue->add(TransferKind::Copy, {one}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Done, kWaitMs);
        // Newer here: f0, f1 and one nested file. Newer there: f2.
        QVERIFY(writeFile(QDir(one).filePath(QStringLiteral("f0.txt")), "newer here", kNew));
        QVERIFY(writeFile(QDir(one).filePath(QStringLiteral("f1.txt")), "newer here", kNew));
        QVERIFY(writeFile(QDir(one).filePath(QStringLiteral("sub/deeper/s3.txt")), "newer here", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("1/f2.txt")), "newer there", kNew));
        QVERIFY(writeFile(QDir(one).filePath(QStringLiteral("only-here.txt")), "new"));

        const quint64 second = m_queue->add(TransferKind::Copy, {one}, m_target);
        QVERIFY(second != 0); // the first one is done: this is a new task
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(second)->question.has_value(), kWaitMs);
        const TransferQuestion question = *m_queue->task(second)->question;
        QCOMPARE(question.files.size(), 4);
        QCOMPARE(question.sameFiles, 46);
        QCOMPARE(question.mergedFolders, 3); // 1, sub, sub/deeper
        QCOMPARE(answerUntilDone(second, ConflictAnswer::all(ConflictOutcome::Newer)), 1);
        const TransferTaskInfo info = *m_queue->task(second);
        QCOMPARE(info.state, TransferState::Done);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(readFile(dst(QStringLiteral("1/f0.txt"))), QByteArray("newer here"));
        QCOMPARE(readFile(dst(QStringLiteral("1/f1.txt"))), QByteArray("newer here"));
        QCOMPARE(readFile(dst(QStringLiteral("1/sub/deeper/s3.txt"))), QByteArray("newer here"));
        QCOMPARE(readFile(dst(QStringLiteral("1/f2.txt"))), QByteArray("newer there"));
        QCOMPARE(readFile(dst(QStringLiteral("1/f5.txt"))), QByteArray("first"));
        QCOMPARE(readFile(dst(QStringLiteral("1/only-here.txt"))), QByteArray("new"));
        QCOMPARE(info.alreadyThere, 46);
        QCOMPARE(info.copiedFiles, 4); // f0, f1, s3, only-here
        QCOMPARE(info.keptExisting, 1); // f2
        QCOMPARE(info.doneFiles, info.totalFiles);
    }

    // ---------------------------------------------------------------- 020-fix-7

    // F5 pressed 8 times: one task.
    void sameTaskNotAddedTwice()
    {
        m_fs->blockDelayMs = 30;
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), QByteArray(8 * 1024 * 1024, 'x')));
        QVERIFY(writeFile(src(QStringLiteral("dir/a.txt")), "a"));
        const QStringList sources{src(QStringLiteral("big.bin")), src(QStringLiteral("dir"))};
        const quint64 first = m_queue->add(TransferKind::Copy, sources, m_target);
        QVERIFY(first != 0);
        for (int i = 0; i < 7; ++i)
            QCOMPARE(m_queue->add(TransferKind::Copy, sources, m_target), quint64(0));
        // The same sources in another order are the same task; a paused one counts too.
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Running, kWaitMs);
        m_queue->pause(first);
        QCOMPARE(m_queue->add(TransferKind::Copy, {sources[1], sources[0]}, m_target), quint64(0));
        QCOMPARE(m_queue->tasks().size(), 1);
        // A move of the same, or a copy elsewhere, is another task.
        QVERIFY(QDir().mkpath(apart({})));
        const quint64 elsewhere = m_queue->add(TransferKind::Copy, sources, apart({}));
        QVERIFY(elsewhere != 0);
        QCOMPARE(m_queue->tasks().size(), 2);
        m_queue->resume(first);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Done, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, elsewhere), TransferState::Done, kWaitMs);
        QVERIFY(m_queue->task(first)->failures.isEmpty());
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    // Tasks in the same folders never run at the same time; others still do.
    void overlappingTasksWaitForEachOther()
    {
        m_fs->blockDelayMs = 30;
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), QByteArray(8 * 1024 * 1024, 'x')));
        QVERIFY(writeFile(src(QStringLiteral("s.txt")), "s"));
        QVERIFY(writeFile(src(QStringLiteral("t.txt")), "t"));
        QVERIFY(writeFile(dst(QStringLiteral("there.txt")), "there"));
        QVERIFY(QDir().mkpath(dst(QStringLiteral("inner"))));
        QVERIFY(QDir().mkpath(apart({})));
        const quint64 first = m_queue->add(TransferKind::Copy, {src(QStringLiteral("big.bin"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Running, kWaitMs);
        m_queue->pause(first);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Paused, kWaitMs);
        const quint64 sameTarget = m_queue->add(TransferKind::Copy, {src(QStringLiteral("s.txt"))}, m_target);
        const quint64 inside = m_queue->add(TransferKind::Copy, {src(QStringLiteral("t.txt"))},
                                            dst(QStringLiteral("inner")));
        const quint64 fromTarget = m_queue->add(TransferKind::Copy, {dst(QStringLiteral("there.txt"))}, apart({}));
        const quint64 unrelated = m_queue->add(TransferKind::Copy, {src(QStringLiteral("t.txt"))}, apart({}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, unrelated), TransferState::Done, kWaitMs);
        QTest::qWait(300);
        QCOMPARE(stateOf(*m_queue, sameTarget), TransferState::Queued);
        QCOMPARE(stateOf(*m_queue, inside), TransferState::Queued);
        QCOMPARE(stateOf(*m_queue, fromTarget), TransferState::Queued);
        m_queue->resume(first);
        for (const quint64 id : {first, sameTarget, inside, fromTarget})
            QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        for (const quint64 id : {first, sameTarget, inside, fromTarget})
            QVERIFY(m_queue->task(id)->failures.isEmpty());
    }

    // Windows marks folders read-only (a custom view or icon); a move must still remove them.
    void readOnlyFolderMovedOnOneVolume()
    {
        if (!duo::tests::isWindows())
            QSKIP("the read-only attribute of folders is a Windows thing");
        QVERIFY(writeFile(src(QStringLiteral("01/a.txt")), "a"));
        QVERIFY(writeFile(src(QStringLiteral("02/b.txt")), "b"));
        QVERIFY(writeFile(dst(QStringLiteral("01/c.txt")), "c"));
        for (const QString &name : {QStringLiteral("01"), QStringLiteral("02")})
            QVERIFY(duo::tests::runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("+r"),
                                                   QDir::toNativeSeparators(src(name))}));
        QVERIFY(duo::tests::hasWindowsReadOnlyAttribute(src(QStringLiteral("01"))));
        // "01" is merged (its emptied source must go), "02" is renamed.
        const quint64 id = m_queue->add(TransferKind::Move,
                                        {src(QStringLiteral("01")), src(QStringLiteral("02"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Newer)), 0); // no different file
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY2(info.failures.isEmpty(), qPrintable(info.failures.value(0).detail));
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("01"))));
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("02"))));
        QCOMPARE(readFile(dst(QStringLiteral("01/a.txt"))), QByteArray("a"));
        QCOMPARE(readFile(dst(QStringLiteral("02/b.txt"))), QByteArray("b"));
        duo::tests::runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("-r"),
                                       QDir::toNativeSeparators(dst(QStringLiteral("02")))});
    }

    void readOnlyFolderAndFileMovedAcrossVolumes()
    {
        if (!duo::tests::isWindows())
            QSKIP("the read-only attribute of folders is a Windows thing");
        m_fs->otherVolume = QDir::cleanPath(m_target);
        QVERIFY(writeFile(src(QStringLiteral("ro/inside.txt")), "i"));
        QVERIFY(writeFile(src(QStringLiteral("ro.txt")), "r"));
        for (const QString &name : {QStringLiteral("ro"), QStringLiteral("ro.txt")})
            QVERIFY(duo::tests::runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("+r"),
                                                   QDir::toNativeSeparators(src(name))}));
        const quint64 id = m_queue->add(TransferKind::Move,
                                        {src(QStringLiteral("ro")), src(QStringLiteral("ro.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY2(info.failures.isEmpty(), qPrintable(info.failures.value(0).detail));
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("ro"))));
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("ro.txt"))));
        QCOMPARE(readFile(dst(QStringLiteral("ro/inside.txt"))), QByteArray("i"));
        for (const QString &name : {QStringLiteral("ro"), QStringLiteral("ro.txt")})
            duo::tests::runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("-r"),
                                           QDir::toNativeSeparators(dst(name))});
    }

    // A source folder that cannot go (it is this program's current folder) is collected with
    // a reason that says what happened, and keeps its read-only attribute.
    void heldSourceFolderCollectedWithTheRightReason()
    {
        if (!duo::tests::isWindows())
            QSKIP("Windows refuses to remove a folder that is a current folder; Unix allows it");
        QVERIFY(writeFile(src(QStringLiteral("held/a.txt")), "a"));
        QVERIFY(writeFile(dst(QStringLiteral("held/b.txt")), "b"));
        QVERIFY(duo::tests::runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("+r"),
                                               QDir::toNativeSeparators(src(QStringLiteral("held")))}));
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(src(QStringLiteral("held"))));
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("held"))}, m_target);
        const int answers = answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Existing));
        QVERIFY(QDir::setCurrent(before));
        QCOMPARE(answers, 0); // no different file
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(info.failures.size(), 1);
        QCOMPARE(info.failures.first().kind, TransferErrorKind::CannotRemoveMovedFolder);
        QVERIFY(!info.failures.first().detail.isEmpty());
        QVERIFY(QFileInfo(src(QStringLiteral("held"))).isDir());
        QVERIFY(QDir(src(QStringLiteral("held"))).isEmpty());
        QCOMPARE(readFile(dst(QStringLiteral("held/a.txt"))), QByteArray("a"));
        QVERIFY(duo::tests::hasWindowsReadOnlyAttribute(src(QStringLiteral("held"))));
        duo::tests::runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("-r"),
                                       QDir::toNativeSeparators(src(QStringLiteral("held")))});
    }

    // "Remove" on a row: a finished task leaves the queue, an active one stays (020-fix-5).
    void removeFinishedTask()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "a"));
        m_fs->blockDelayMs = 50;
        QVERIFY(writeFile(src(QStringLiteral("big.bin")), QByteArray(8 * 1024 * 1024, 'x')));
        const quint64 done = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, done), TransferState::Done, kWaitMs);
        const quint64 running = m_queue->add(TransferKind::Copy, {src(QStringLiteral("big.bin"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, running), TransferState::Running, kWaitMs);
        m_queue->remove(running);
        QVERIFY(m_queue->task(running).has_value());
        m_queue->remove(done);
        QVERIFY(!m_queue->task(done).has_value());
        m_queue->cancel(running);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, running), TransferState::Cancelled, kWaitMs);
        QTRY_VERIFY_WITH_TIMEOUT((m_queue->remove(running), !m_queue->task(running).has_value()), kWaitMs);
    }

    // What the counts count, so the window never calls a folder a file (020-fix-3).
    void countsSayWhatTheyCount()
    {
        QVERIFY(writeFile(src(QStringLiteral("pack/a.txt")), "a"));
        QVERIFY(writeFile(src(QStringLiteral("pack/b.txt")), "b"));
        QVERIFY(writeFile(src(QStringLiteral("one.txt")), "1"));
        QVERIFY(writeFile(src(QStringLiteral("two.txt")), "2"));

        // A copy of one folder counts the files inside.
        const quint64 copy = m_queue->add(TransferKind::Copy, {src(QStringLiteral("pack"))}, m_target);
        QCOMPARE(m_queue->task(copy)->folderCount, 1); // what was chosen, before the counting
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, copy), TransferState::Done, kWaitMs);
        QVERIFY(!m_queue->task(copy)->countsObjects);
        QCOMPARE(m_queue->task(copy)->totalFiles, 2);
        QCOMPARE(m_queue->task(copy)->folderCount, 1);
        QCOMPARE(m_queue->task(copy)->fileCount, 2);
        QVERIFY(QDir(dst(QStringLiteral("pack"))).removeRecursively());

        // A move on one volume counts the objects chosen: here one folder.
        const quint64 move = m_queue->add(TransferKind::Move, {src(QStringLiteral("pack"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, move), TransferState::Done, kWaitMs);
        TransferTaskInfo info = *m_queue->task(move);
        QCOMPARE(info.folderCount, 1);
        QVERIFY(info.countsObjects);
        QCOMPARE(info.totalFiles, 1);
        QCOMPARE(info.copiedFiles, 0);
        QCOMPARE(info.copiedFolders, 1); // the folder, renamed (020-fix-11)

        // Two files moved: objects, not one folder.
        const quint64 files = m_queue->add(TransferKind::Move,
                                           {src(QStringLiteral("one.txt")), src(QStringLiteral("two.txt"))},
                                           m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, files), TransferState::Done, kWaitMs);
        info = *m_queue->task(files);
        QCOMPARE(info.folderCount, 0);
        QCOMPARE(info.fileCount, 2);
        QVERIFY(info.countsObjects);
        QCOMPARE(info.totalFiles, 2);

        // A move to another volume copies, so it counts files again.
        m_fs->otherVolume = QDir::cleanPath(m_target);
        QVERIFY(writeFile(src(QStringLiteral("pack2/a.txt")), "a"));
        const quint64 across = m_queue->add(TransferKind::Move, {src(QStringLiteral("pack2"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, across), TransferState::Done, kWaitMs);
        QVERIFY(!m_queue->task(across)->countsObjects);
    }

    // Done never passes the total and ends equal to it: copy, move on one volume and across
    // volumes, every answer, with failures inside (020-fix-3).
    void countsStayWithinTotals_data()
    {
        QTest::addColumn<int>("kind");      // 0 copy, 1 same-volume move, 2 cross-volume move
        QTest::addColumn<int>("outcome");   // ConflictOutcome for the different files
        QTest::addColumn<bool>("failures"); // one unreadable file inside
        const QList<std::pair<const char *, ConflictOutcome>> outcomes{
            {"new", ConflictOutcome::Incoming},
            {"existing", ConflictOutcome::Existing},
            {"newer", ConflictOutcome::Newer},
            {"both", ConflictOutcome::Both},
            {"each", ConflictOutcome::PerFile}};
        for (int kind = 0; kind < 3; ++kind) {
            for (const auto &[name, outcome] : outcomes) {
                for (const bool failures : {false, true}) {
                    QTest::addRow("kind%d-%s-%s", kind, name, failures ? "fail" : "ok")
                        << kind << static_cast<int>(outcome) << failures;
                }
            }
        }
    }

    void countsStayWithinTotals()
    {
        QFETCH(int, kind);
        QFETCH(int, outcome);
        QFETCH(bool, failures);
        // pack/{a,b,c}.txt, pack/sub/{d,e}.txt, pack/sub/deep/f.txt, pack/new.txt; the target
        // has the same pack without new.txt, a different file everywhere else.
        const QStringList common{QStringLiteral("a.txt"), QStringLiteral("b.txt"), QStringLiteral("c.txt"),
                                 QStringLiteral("sub/d.txt"), QStringLiteral("sub/e.txt"),
                                 QStringLiteral("sub/deep/f.txt")};
        for (const QString &name : common) {
            QVERIFY(writeFile(src(QStringLiteral("pack/") + name), "incoming", kNew));
            QVERIFY(writeFile(dst(QStringLiteral("pack/") + name), "existing", kOld));
        }
        QVERIFY(writeFile(src(QStringLiteral("pack/new.txt")), "new", kNew));
        if (failures && kind != 1)
            m_fs->setUnreadable({QStringLiteral("b.txt")});
        if (kind == 2)
            m_fs->otherVolume = QDir::cleanPath(m_target);

        const quint64 id = m_queue->add(kind == 0 ? TransferKind::Copy : TransferKind::Move,
                                        {src(QStringLiteral("pack"))}, m_target);
        ConflictAnswer answer = ConflictAnswer::all(static_cast<ConflictOutcome>(outcome));
        if (answer.outcome == ConflictOutcome::PerFile) {
            QList<KeepVersions> rows;
            for (int i = 0; i < 6; ++i) { // new, existing, both in turn
                KeepVersions keep;
                keep.incoming = i % 3 != 1;
                keep.existing = i % 3 != 0;
                rows.append(keep);
            }
            answer = ConflictAnswer::each(rows);
        }
        QCOMPARE(answerUntilDone(id, answer), 1);
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(info.state, TransferState::Done);
        QCOMPARE(info.totalFiles, 7);
        QCOMPARE(info.doneFiles, info.totalFiles);
        QVERIFY(info.copiedFiles <= info.totalFiles);
        if (kind != 1)
            QCOMPARE(info.doneBytes, info.totalBytes);
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    // ---------------------------------------------------------------- failures

    void unreadableSourceCollectedAndRetried()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "a"));
        QVERIFY(writeFile(src(QStringLiteral("bad.txt")), "b"));
        QVERIFY(writeFile(src(QStringLiteral("c.txt")), "c"));
        m_fs->setUnreadable({QStringLiteral("bad.txt")});
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("a.txt")), src(QStringLiteral("bad.txt")),
                                         src(QStringLiteral("c.txt"))},
                                        m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(info.failures.size(), 1);
        QCOMPARE(info.failures.first().kind, TransferErrorKind::CannotRead);
        QCOMPARE(info.failures.first().item.source, QFileInfo(src(QStringLiteral("bad.txt"))).absoluteFilePath());
        QCOMPARE(info.copiedFiles, 2);
        QCOMPARE(info.doneFiles, 3);
        QVERIFY(QFileInfo::exists(dst(QStringLiteral("c.txt"))));
        QVERIFY(temporaryFiles(m_target).isEmpty());

        m_fs->setUnreadable({});
        m_queue->retryFailed(id);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(info.totalFiles, 1);
        QCOMPARE(readFile(dst(QStringLiteral("bad.txt"))), QByteArray("b"));
    }

    void realUnreadableSourceOnUnix()
    {
        if (duo::tests::isWindows())
            QSKIP("permissions: Linux and macOS");
        QVERIFY(writeFile(src(QStringLiteral("secret.txt")), "s"));
        QFile::setPermissions(src(QStringLiteral("secret.txt")), QFileDevice::Permissions());
        if (QFile(src(QStringLiteral("secret.txt"))).open(QIODevice::ReadOnly))
            QSKIP("running with rights that read everything");
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("secret.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(m_queue->task(id)->failures.size(), 1);
        QCOMPARE(m_queue->task(id)->failures.first().kind, TransferErrorKind::CannotRead);
        QFile::setPermissions(src(QStringLiteral("secret.txt")), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }

    // Replace replaces a read-only file too, and the new file keeps the source's attributes
    // (020-fix-3). Windows needs the attribute cleared first; Linux and macOS rename over it.
    void readOnlyTargetReplaced()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "old", kOld));
        QVERIFY(QFile::setPermissions(dst(QStringLiteral("a.txt")),
                                      QFileDevice::ReadOwner | QFileDevice::ReadUser));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 1);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY2(info.failures.isEmpty(), qPrintable(info.failures.value(0).detail));
        QCOMPARE(info.copiedFiles, 1);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("new"));
        QVERIFY(QFileInfo(dst(QStringLiteral("a.txt"))).isWritable()); // the source's attributes
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    // The author's case: a read-only file copied twice, Replace the second time. The copy
    // stays read-only like its source. The same for a move on one volume.
    void readOnlySourceCopiedTwice()
    {
        const QString file = src(QStringLiteral("ro.txt"));
        QVERIFY(writeFile(file, "first"));
        QVERIFY(QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::ReadUser));
        const quint64 first = m_queue->add(TransferKind::Copy, {file}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Done, kWaitMs);
        QVERIFY(!QFileInfo(dst(QStringLiteral("ro.txt"))).isWritable());

        QVERIFY(QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QVERIFY(writeFile(file, "second"));
        QVERIFY(QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::ReadUser));
        const quint64 second = m_queue->add(TransferKind::Copy, {file}, m_target);
        QCOMPARE(answerUntilDone(second, ConflictAnswer::all(ConflictOutcome::Incoming)), 1);
        QVERIFY2(m_queue->task(second)->failures.isEmpty(),
                 qPrintable(m_queue->task(second)->failures.value(0).detail));
        QCOMPARE(readFile(dst(QStringLiteral("ro.txt"))), QByteArray("second"));
        QVERIFY(!QFileInfo(dst(QStringLiteral("ro.txt"))).isWritable());

        // Moved back over the original on one volume: the same file, so the read-only copy in
        // the target goes.
        const quint64 back = m_queue->add(TransferKind::Move, {dst(QStringLiteral("ro.txt"))}, m_source);
        QCOMPARE(answerUntilDone(back, ConflictAnswer::all(ConflictOutcome::Incoming)), 0);
        QVERIFY2(m_queue->task(back)->failures.isEmpty(),
                 qPrintable(m_queue->task(back)->failures.value(0).detail));
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("ro.txt"))));
        QCOMPARE(readFile(file), QByteArray("second"));

        QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }

    // What cannot be written is still collected and the task goes on. Windows: a read-only
    // file held open by another program (a sharing violation), which keeps its attribute.
    // Linux and macOS: a folder without write permission.
    // With a Trash the held file cannot go there; without one it cannot be replaced. Either
    // way it stays as it was (020-fix-12).
    void readOnlyTargetCollected_data()
    {
        QTest::addColumn<bool>("trash");
        QTest::newRow("trash") << true;
        QTest::newRow("no trash") << false;
    }

    void readOnlyTargetCollected()
    {
        QFETCH(bool, trash);
        m_fs->trash = trash;
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new", kNew));
        QVERIFY(writeFile(src(QStringLiteral("b.txt")), "b"));
        QString readOnlyThing;
        QFile holder;
        if (duo::tests::isWindows()) {
            readOnlyThing = dst(QStringLiteral("a.txt"));
            QVERIFY(writeFile(readOnlyThing, "old", kOld));
            QVERIFY(QFile::setPermissions(readOnlyThing, QFileDevice::ReadOwner | QFileDevice::ReadUser));
            // Qt opens files on Windows without FILE_SHARE_DELETE, so nothing can replace it.
            holder.setFileName(readOnlyThing);
            QVERIFY(holder.open(QIODevice::ReadOnly));
        } else {
            readOnlyThing = dst(QStringLiteral("locked"));
            QVERIFY(QDir().mkpath(readOnlyThing));
            QFile::setPermissions(readOnlyThing, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
            if (QFile(readOnlyThing + QStringLiteral("/probe")).open(QIODevice::WriteOnly))
                QSKIP("running with rights that write everywhere");
        }
        const QString target = duo::tests::isWindows() ? m_target : readOnlyThing;
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("a.txt")), src(QStringLiteral("b.txt"))}, target);
        if (duo::tests::isWindows())
            QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 1);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(!info.failures.isEmpty());
        QCOMPARE(info.failures.first().kind,
                 !duo::tests::isWindows() ? TransferErrorKind::CannotWrite
                 : trash                  ? TransferErrorKind::CannotMoveToTrash
                                          : TransferErrorKind::CannotReplace);
        QVERIFY(!info.failures.first().detail.isEmpty()); // the system's text
        if (duo::tests::isWindows()) {
            holder.close();
            QCOMPARE(readFile(readOnlyThing), QByteArray("old"));
            QVERIFY(!QFileInfo(readOnlyThing).isWritable()); // the attribute came back
            QCOMPARE(readFile(dst(QStringLiteral("b.txt"))), QByteArray("b")); // the task went on
            QFile::setPermissions(readOnlyThing, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        } else {
            QCOMPARE(info.failures.size(), 2); // both, the task went on
            QFile::setPermissions(readOnlyThing, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                                     | QFileDevice::ExeOwner);
        }
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    void missingSourceCollected()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "a"));
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("gone.txt")), src(QStringLiteral("a.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(m_queue->task(id)->failures.size(), 1);
        QCOMPARE(m_queue->task(id)->failures.first().kind, TransferErrorKind::SourceMissing);
        QVERIFY(QFileInfo::exists(dst(QStringLiteral("a.txt"))));
    }

    // ---------------------------------------------------------------- notifications

    void notificationsCoalesced()
    {
        constexpr int kFiles = 10000;
        for (int i = 0; i < kFiles; ++i) {
            QFile file(src(QStringLiteral("f%1.txt").arg(i)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("x");
        }
        QSignalSpy spy(m_queue.get(), &TransferQueue::changed);
        QList<qint64> times;
        QElapsedTimer clock;
        clock.start();
        connect(m_queue.get(), &TransferQueue::changed, this, [&] { times << clock.elapsed(); });
        const quint64 id = m_queue->add(TransferKind::Copy, {m_source}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, 300000);
        const qint64 elapsed = clock.elapsed();
        QCOMPARE(m_queue->task(id)->copiedFiles, kFiles);
        qInfo("10,000 small files: %lld ms, %lld notifications", elapsed, static_cast<qint64>(spy.count()));
        QVERIFY(spy.count() <= elapsed / TransferQueue::kNotifyMs + 2);
        for (qsizetype i = 1; i < times.size(); ++i)
            QVERIFY2(times[i] - times[i - 1] >= TransferQueue::kNotifyMs - 1,
                     qPrintable(QStringLiteral("%1 ms apart").arg(times[i] - times[i - 1])));
    }

    // ---------------------------------------------------------------- 020-fix-12
    // Safe folder conflicts (design sections 2, 3, 4, 7, 8).

    static qint64 objectsIn(const TransferTaskInfo &task, ResultGroup group)
    {
        return task.group(group).objects();
    }

    static QStringList filesIn(const QString &folder)
    {
        return QDir(folder).entryList(QDir::Files | QDir::Hidden, QDir::Name);
    }

    // The photographer: "Мальви/9.12.2026" has 1.png-20.png; "Маки/9.12.2026" (1.png-50.png)
    // goes into "Мальви" by mistake. Copy, a move on one disk and a move across disks; each
    // answer gives the numbers on its button, and cancel changes nothing.
    void photographer_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<bool>("otherDisk");
        QTest::addColumn<int>("outcome"); // -1: cancel
        const QList<std::pair<const char *, int>> answers{
            {"separate", int(ConflictOutcome::Separate)}, {"replace", int(ConflictOutcome::Incoming)},
            {"keep existing", int(ConflictOutcome::Existing)}, {"keep both", int(ConflictOutcome::Both)},
            {"cancel", -1}};
        for (const auto &[name, outcome] : answers) {
            QTest::addRow("copy, %s", name) << int(TransferKind::Copy) << false << outcome;
            QTest::addRow("move one disk, %s", name) << int(TransferKind::Move) << false << outcome;
            QTest::addRow("move other disk, %s", name) << int(TransferKind::Move) << true << outcome;
        }
    }

    void photographer()
    {
        QFETCH(int, kind);
        QFETCH(bool, otherDisk);
        QFETCH(int, outcome);
        const bool move = kind == int(TransferKind::Move);
        if (otherDisk)
            m_fs->otherVolume = QDir::cleanPath(m_target);
        const QString date = QStringLiteral("9.12.2026");
        const QString mallows = dst(date);
        const QString poppies = src(date);
        for (int i = 1; i <= 20; ++i)
            QVERIFY(writeFile(QDir(mallows).filePath(QStringLiteral("%1.png").arg(i)),
                              "mallow " + QByteArray::number(i), kOld));
        for (int i = 1; i <= 50; ++i)
            QVERIFY(writeFile(QDir(poppies).filePath(QStringLiteral("%1.png").arg(i)),
                              "poppy " + QByteArray::number(i) + "!", kNew));
        QVERIFY(writeFile(src(QStringLiteral("note.txt")), "n", kOld)); // goes at once
        const quint64 id = m_queue->add(static_cast<TransferKind>(kind),
                                        {poppies, src(QStringLiteral("note.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);

        // Before the answer nothing is in the folder but the 20 mallows; the rest went.
        const TransferTaskInfo asked = *m_queue->task(id);
        QVERIFY(asked.question);
        QCOMPARE(asked.question->folders.size(), 1);
        const ConflictFolder folder = asked.question->folders.first();
        QVERIFY(folder.merged());
        QCOMPARE(folder.fileCount, 20);
        QCOMPARE(folder.newFiles, 30);
        QCOMPARE(folder.sameFiles, 0);
        QCOMPARE(folder.existingFiles, 20);
        QCOMPARE(folder.incomingFiles, 50);
        QCOMPARE(folder.separateName, QStringLiteral("9.12.2026 (2)"));
        QVERIFY(asked.question->trash);
        QCOMPARE(filesIn(mallows).size(), 20);
        for (int i = 1; i <= 20; ++i)
            QCOMPARE(readFile(QDir(mallows).filePath(QStringLiteral("%1.png").arg(i))),
                     "mallow " + QByteArray::number(i));
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("9.12.2026 (2)"))));
        QCOMPARE(readFile(dst(QStringLiteral("note.txt"))), QByteArray("n"));
        QTest::qWait(200);
        QCOMPARE(filesIn(mallows).size(), 20);
        QCOMPARE(filesIn(poppies).size(), 50); // a move took nothing from the source yet

        if (outcome < 0) {
            m_queue->cancel(id);
            QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Cancelled, kWaitMs);
            QCOMPARE(filesIn(mallows).size(), 20);
            QCOMPARE(filesIn(poppies).size(), 50);
            QVERIFY(filesIn(m_fs->trashFolder).isEmpty());
            const TransferTaskInfo info = *m_queue->task(id);
            QCOMPARE(objectsIn(info, ResultGroup::Cancelled), 50);
            QCOMPARE(objectsIn(info, ResultGroup::Done), 1); // note.txt
            return;
        }
        QVERIFY(m_queue->answer(id, ConflictAnswer::all(static_cast<ConflictOutcome>(outcome))));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY2(info.failures.isEmpty(), qPrintable(info.failures.isEmpty() ? QString() : info.failures.first().item.source));
        QCOMPARE(info.totalObjects, 51);
        const QStringList inMallows = filesIn(mallows);
        int mallowCount = 0;
        int poppyCount = 0;
        for (const QString &name : inMallows) {
            const QByteArray data = readFile(QDir(mallows).filePath(name));
            mallowCount += data.startsWith("mallow") ? 1 : 0;
            poppyCount += data.startsWith("poppy") ? 1 : 0;
        }
        const int trashed = static_cast<int>(filesIn(m_fs->trashFolder).size());
        switch (static_cast<ConflictOutcome>(outcome)) {
        case ConflictOutcome::Separate:
            QCOMPARE(mallowCount, 20);
            QCOMPARE(poppyCount, 0);
            QCOMPARE(filesIn(dst(QStringLiteral("9.12.2026 (2)"))).size(), 50);
            QCOMPARE(trashed, 0);
            QCOMPARE(objectsIn(info, ResultGroup::Separate), 50);
            QCOMPARE(objectsIn(info, ResultGroup::Done), 1); // note.txt
            QCOMPARE(info.doneObjects(), 51);
            QCOMPARE(info.separateFolders, QStringList{QStringLiteral("9.12.2026 (2)")});
            break;
        case ConflictOutcome::Incoming:
            QCOMPARE(mallowCount, 0);
            QCOMPARE(poppyCount, 50);
            QCOMPARE(trashed, 20);
            QCOMPARE(objectsIn(info, ResultGroup::ReplacedToTrash), 20);
            QCOMPARE(objectsIn(info, ResultGroup::Done), 31);
            break;
        case ConflictOutcome::Existing:
            QCOMPARE(mallowCount, 20);
            QCOMPARE(poppyCount, 30);
            QCOMPARE(trashed, 0);
            QCOMPARE(objectsIn(info, ResultGroup::KeptExisting), 20);
            QCOMPARE(objectsIn(info, ResultGroup::Done), 31);
            break;
        case ConflictOutcome::Both:
            QCOMPARE(mallowCount, 20);
            QCOMPARE(poppyCount, 50);
            QCOMPARE(inMallows.size(), 70);
            QCOMPARE(trashed, 0);
            QCOMPARE(objectsIn(info, ResultGroup::Numbered), 20);
            QCOMPARE(objectsIn(info, ResultGroup::Done), 31);
            break;
        default:
            QFAIL("no such answer here");
        }
        if (move) { // what went is gone from the source; what the user kept there stays
            const bool kept = static_cast<ConflictOutcome>(outcome) == ConflictOutcome::Existing;
            QCOMPARE(filesIn(poppies).size(), kept ? 20 : 0);
            QCOMPARE(QFileInfo::exists(poppies), kept);
        } else {
            QCOMPARE(filesIn(poppies).size(), 50);
        }
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    // The backup (3.2): 5000 same, 12 changed (in 3 of them the existing one is newer), 40
    // new. "Оновити до новіших" replaces 9, keeps 3, adds 40.
    void backupUpdateToNewer()
    {
        const QString backup = src(QStringLiteral("Фото"));
        const QString there = dst(QStringLiteral("Фото"));
        for (int i = 0; i < 5000; ++i) {
            const QString name = QStringLiteral("s/%1/same%2.jpg").arg(i % 50).arg(i);
            QVERIFY(writeFile(QDir(backup).filePath(name), "s", kOld));
            QVERIFY(writeFile(QDir(there).filePath(name), "s", kOld));
        }
        for (int i = 0; i < 12; ++i) {
            const QString name = QStringLiteral("changed%1.jpg").arg(i);
            const bool existingNewer = i < 3;
            QVERIFY(writeFile(QDir(backup).filePath(name), "incoming", existingNewer ? kOld : kNew));
            QVERIFY(writeFile(QDir(there).filePath(name), "existing!", existingNewer ? kNew : kOld));
        }
        for (int i = 0; i < 40; ++i)
            QVERIFY(writeFile(QDir(backup).filePath(QStringLiteral("new/n%1.jpg").arg(i)), "n", kNew));
        const quint64 id = m_queue->add(TransferKind::Copy, {backup}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs * 3);
        const ConflictFolder folder = m_queue->task(id)->question->folders.first();
        QCOMPARE(folder.sameFiles, 5000);
        QCOMPARE(folder.fileCount, 12);
        QCOMPARE(folder.existingNewer, 3);
        QCOMPARE(folder.newFiles, 40);
        QVERIFY(!QFileInfo::exists(QDir(there).filePath(QStringLiteral("new")))); // waits too
        QVERIFY(m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::Newer)));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs * 3);
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(objectsIn(info, ResultGroup::ReplacedOlderToTrash), 9);
        QCOMPARE(objectsIn(info, ResultGroup::ReplacedToTrash), 0);
        QCOMPARE(info.doneObjects(), 49);
        QCOMPARE(info.folderCount, 53); // Фото, s, its 50 folders, new
        QCOMPARE(info.fileCount, 5052);
        QCOMPARE(objectsIn(info, ResultGroup::ExistingNewer), 3);
        QCOMPARE(objectsIn(info, ResultGroup::Done), 40);
        QCOMPARE(objectsIn(info, ResultGroup::AlreadyThere), 5000);
        QCOMPARE(info.totalObjects, 5052);
        for (int i = 0; i < 12; ++i)
            QCOMPARE(readFile(QDir(there).filePath(QStringLiteral("changed%1.jpg").arg(i))),
                     QByteArray(i < 3 ? "existing!" : "incoming"));
        QCOMPARE(filesIn(m_fs->trashFolder).size(), 9);
    }

    // 3.4: several folders, one question; each folder gets its own choice.
    void severalFoldersEachItsOwnChoice()
    {
        for (const char *name : {"A", "B"}) {
            const QString folder = QString::fromLatin1(name);
            QVERIFY(writeFile(src(folder + QStringLiteral("/x.txt")), "incoming", kNew));
            QVERIFY(writeFile(dst(folder + QStringLiteral("/x.txt")), "existing!", kOld));
            QVERIFY(writeFile(src(folder + QStringLiteral("/new.txt")), "n", kNew));
        }
        QVERIFY(writeFile(src(QStringLiteral("direct.txt")), "incoming", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("direct.txt")), "existing!", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("A")), src(QStringLiteral("B")),
                                         src(QStringLiteral("direct.txt"))},
                                        m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        const TransferQuestion question = *m_queue->task(id)->question;
        QCOMPARE(question.folders.size(), 3); // the direct file first, then A and B
        QVERIFY(!question.folders[0].merged());
        QCOMPARE(QFileInfo(question.folders[1].source).fileName(), QStringLiteral("A"));
        QCOMPARE(QFileInfo(question.folders[2].source).fileName(), QStringLiteral("B"));
        QCOMPARE(question.files.size(), 3);
        // "Окремою папкою" is not for files chosen directly; one choice per folder.
        QVERIFY(!m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::Separate)));
        QVERIFY(!m_queue->answer(id, ConflictAnswer::folders({ConflictOutcome::Existing})));
        QVERIFY(m_queue->answer(id, ConflictAnswer::folders({ConflictOutcome::Both, ConflictOutcome::Incoming,
                                                             ConflictOutcome::Separate})));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("direct.txt"))), QByteArray("existing!"));
        QCOMPARE(readFile(dst(QStringLiteral("direct (2).txt"))), QByteArray("incoming"));
        QCOMPARE(readFile(dst(QStringLiteral("A/x.txt"))), QByteArray("incoming"));
        QCOMPARE(readFile(dst(QStringLiteral("A/new.txt"))), QByteArray("n"));
        QCOMPARE(readFile(dst(QStringLiteral("B/x.txt"))), QByteArray("existing!"));
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("B/new.txt"))));
        QCOMPARE(readFile(dst(QStringLiteral("B (2)/x.txt"))), QByteArray("incoming"));
        QCOMPARE(readFile(dst(QStringLiteral("B (2)/new.txt"))), QByteArray("n"));
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(objectsIn(info, ResultGroup::Numbered), 1);
        QCOMPARE(objectsIn(info, ResultGroup::ReplacedToTrash), 1);
        QCOMPARE(objectsIn(info, ResultGroup::Done), 1);     // A/new
        QCOMPARE(objectsIn(info, ResultGroup::Separate), 2); // B (2)/x, B (2)/new
        QCOMPARE(info.separateFolders, QStringList{QStringLiteral("B (2)")});
    }

    // The list per folder (section 4): one folder by its own choice, another file by file.
    void severalFoldersOneByTheList()
    {
        for (const char *name : {"A", "B"}) {
            const QString folder = QString::fromLatin1(name);
            QVERIFY(writeFile(src(folder + QStringLiteral("/x.txt")), "incoming", kNew));
            QVERIFY(writeFile(dst(folder + QStringLiteral("/x.txt")), "existing!", kOld));
        }
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("A")), src(QStringLiteral("B"))},
                                        m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        KeepVersions both;
        both.incoming = both.existing = true;
        QVERIFY(!m_queue->answer(id, ConflictAnswer::folders({ConflictOutcome::Existing, ConflictOutcome::PerFile})));
        QVERIFY(m_queue->answer(id, ConflictAnswer::folders({ConflictOutcome::Existing, ConflictOutcome::PerFile},
                                                            {KeepVersions{}, both})));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("A/x.txt"))), QByteArray("existing!"));
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("A/x (2).txt"))));
        QCOMPARE(readFile(dst(QStringLiteral("B/x (2).txt"))), QByteArray("incoming"));
    }

    // Section 8: no Trash on the target disk: the question says so, the old file is deleted.
    void noTrashDeletesReplaced()
    {
        m_fs->trash = false;
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "incoming", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "existing!", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QVERIFY(!m_queue->task(id)->question->trash);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 1);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("incoming"));
        QVERIFY(filesIn(m_fs->trashFolder).isEmpty());
        QCOMPARE(objectsIn(*m_queue->task(id), ResultGroup::ReplacedDeleted), 1);
        QCOMPARE(objectsIn(*m_queue->task(id), ResultGroup::ReplacedToTrash), 0);
    }

    // A move on one disk replaces through the Trash too.
    void renameReplacesThroughTheTrash()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "incoming", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "existing!", kOld));
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("a.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Incoming)), 1);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("incoming"));
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("a.txt"))));
        const QStringList trashed = filesIn(m_fs->trashFolder);
        QCOMPARE(trashed.size(), 1);
        QCOMPARE(readFile(QDir(m_fs->trashFolder).filePath(trashed.first())), QByteArray("existing!"));
        QCOMPARE(objectsIn(*m_queue->task(id), ResultGroup::ReplacedToTrash), 1);
    }

    // The real Trash of this OS, through the Platform layer (section 8).
    void realTrash()
    {
        LocalTransferFileSystem fs;
        if (!fs.hasTrash(m_target))
            QSKIP("the disk of the temporary folder has no Trash here");
        const QString path = dst(QStringLiteral("duo-trash-test-%1.txt").arg(QDateTime::currentMSecsSinceEpoch()));
        QVERIFY(writeFile(path, "to the Trash"));
        QString detail;
        QVERIFY2(fs.moveToTrash(path, &detail, nullptr), qPrintable(detail));
        QVERIFY(!QFileInfo::exists(path));
    }

    // An empty folder copied twice: the second time nothing is copied, "Уже були: 1 папка".
    void emptyFolderCopiedTwice()
    {
        QVERIFY(QDir().mkpath(src(QStringLiteral("empty"))));
        quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("empty"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(m_queue->task(id)->totalObjects, 1);
        QCOMPARE(m_queue->task(id)->group(ResultGroup::Done).folders, 1);
        m_queue->clearFinished();
        id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("empty"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(info.totalObjects, 1);
        QCOMPARE(info.doneObjects(), 0);
        QCOMPARE(info.group(ResultGroup::AlreadyThere).folders, 1);
    }

    // Section 7: one task with every group it can have; every object in exactly one.
    void everyGroupInOneTask_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("copy") << int(TransferKind::Copy);
        QTest::newRow("move") << int(TransferKind::Move);
    }

    void everyGroupInOneTask()
    {
        QFETCH(int, kind);
        const bool move = kind == int(TransferKind::Move);
        QVERIFY(writeFile(src(QStringLiteral("new.txt")), "n", kOld));
        QVERIFY(writeFile(src(QStringLiteral("same.txt")), "s", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("same.txt")), "s", kOld));
        QVERIFY(writeFile(src(QStringLiteral("thing")), "a file", kOld));
        QVERIFY(QDir().mkpath(dst(QStringLiteral("thing"))));
        QVERIFY(writeFile(src(QStringLiteral("unreadable.txt")), "u", kOld));
        for (const char *name : {"replace.txt", "keep.txt", "both.txt", "newer.txt"}) {
            QVERIFY(writeFile(src(QString::fromLatin1(name)), "incoming", kOld));
            QVERIFY(writeFile(dst(QString::fromLatin1(name)), "existing!", kNew));
        }
        m_fs->setUnreadable({QStringLiteral("unreadable.txt")});
        if (move)
            m_fs->otherVolume = QDir::cleanPath(m_target); // the copy path, so the read can fail
        const QStringList sources{src(QStringLiteral("new.txt")), src(QStringLiteral("same.txt")),
                                  src(QStringLiteral("thing")), src(QStringLiteral("unreadable.txt")),
                                  src(QStringLiteral("replace.txt")), src(QStringLiteral("keep.txt")),
                                  src(QStringLiteral("both.txt")), src(QStringLiteral("newer.txt"))};
        const quint64 id = m_queue->add(static_cast<TransferKind>(kind), sources, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        const TransferQuestion question = *m_queue->task(id)->question;
        QList<KeepVersions> rows;
        for (const TransferConflict &file : question.files) {
            const QString name = QFileInfo(file.source).fileName();
            KeepVersions row;
            row.incoming = name == QLatin1String("replace.txt") || name == QLatin1String("both.txt");
            row.existing = name != QLatin1String("replace.txt");
            rows << row;
        }
        QVERIFY(m_queue->answer(id, ConflictAnswer::each(rows)));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(info.totalObjects, 8);
        QCOMPARE(objectsIn(info, ResultGroup::Done), 1);
        QCOMPARE(objectsIn(info, ResultGroup::SameRemoved), move ? 1 : 0); // the same file was there
        QCOMPARE(objectsIn(info, ResultGroup::AlreadyThere), move ? 0 : 1);
        QCOMPARE(objectsIn(info, ResultGroup::Numbered), 2); // thing, both.txt
        QCOMPARE(objectsIn(info, ResultGroup::ReplacedToTrash), 1);
        QCOMPARE(objectsIn(info, ResultGroup::KeptExisting), 2); // keep.txt, newer.txt
        QCOMPARE(objectsIn(info, ResultGroup::Failed), 1);
        QCOMPARE(info.group(ResultGroup::Failed).paths, QStringList{src(QStringLiteral("unreadable.txt"))});
        QCOMPARE(info.group(ResultGroup::Done).paths.contains(src(QStringLiteral("new.txt"))), true);
        // The names are there for "Подробиці": one per object here.
        qint64 names = 0;
        for (const ResultGroupInfo &group : info.groups)
            names += group.paths.size();
        QCOMPARE(names, 8);
    }

    // ---------------------------------------------------------------- task 024

    // The folder is there with everything the same: a question, not a silent nothing.
    void identicalFolderAsks_data()
    {
        QTest::addColumn<int>("outcome");
        QTest::newRow("skip") << int(ConflictOutcome::Existing);
        QTest::newRow("separate") << int(ConflictOutcome::Separate);
    }

    void identicalFolderAsks()
    {
        QFETCH(int, outcome);
        for (const char *name : {"03/a.txt", "03/b.txt", "03/sub/c.txt"}) {
            QVERIFY(writeFile(src(QString::fromLatin1(name)), "x", kOld));
            QVERIFY(writeFile(dst(QString::fromLatin1(name)), "x", kOld));
        }
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("03"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        const TransferQuestion question = *m_queue->task(id)->question;
        QVERIFY(question.identical && question.asks() && question.files.isEmpty());
        QCOMPARE(question.folders.size(), 1);
        QCOMPARE(question.folders.first().sameFiles, 3);
        QCOMPARE(question.folders.first().separateName, QStringLiteral("03 (2)"));
        QVERIFY(m_queue->answer(id, ConflictAnswer::all(static_cast<ConflictOutcome>(outcome))));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        if (outcome == int(ConflictOutcome::Existing)) {
            QCOMPARE(info.doneObjects(), 0);
            QCOMPARE(objectsIn(info, ResultGroup::AlreadyThere), 3);
            QCOMPARE(QDir(m_target).entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList{QStringLiteral("03")});
        } else {
            QCOMPARE(objectsIn(info, ResultGroup::Separate), 3);
            QCOMPARE(info.separateFolders, QStringList{QStringLiteral("03 (2)")});
            QCOMPARE(readFile(dst(QStringLiteral("03 (2)/sub/c.txt"))), QByteArray("x"));
            QCOMPARE(readFile(dst(QStringLiteral("03/sub/c.txt"))), QByteArray("x"));
        }
    }

    // Something new inside, a single file, or a move: not this question.
    void identicalAsksOnlyForWholeCopies()
    {
        QVERIFY(writeFile(src(QStringLiteral("03/a.txt")), "x", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("03/a.txt")), "x", kOld));
        QVERIFY(writeFile(src(QStringLiteral("f.txt")), "x", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("f.txt")), "x", kOld));
        const quint64 file = m_queue->add(TransferKind::Copy, {src(QStringLiteral("f.txt"))}, m_target);
        QCOMPARE(answerUntilDone(file, ConflictAnswer::all(ConflictOutcome::Existing)), 0);
        QVERIFY(writeFile(src(QStringLiteral("03/new.txt")), "n", kOld));
        const quint64 more = m_queue->add(TransferKind::Copy, {src(QStringLiteral("03"))}, m_target);
        QCOMPARE(answerUntilDone(more, ConflictAnswer::all(ConflictOutcome::Existing)), 0);
        QCOMPARE(objectsIn(*m_queue->task(more), ResultGroup::Done), 1);
        const quint64 move = m_queue->add(TransferKind::Move, {src(QStringLiteral("03"))}, m_target);
        QCOMPARE(answerUntilDone(move, ConflictAnswer::all(ConflictOutcome::Existing)), 0);
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("03"))));
    }

    void moveWhereTheSameFileIs()
    {
        QVERIFY(writeFile(src(QStringLiteral("photo.jpg")), "x", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("photo.jpg")), "x", kOld));
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("photo.jpg"))}, m_target);
        QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Existing)), 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(info.state, TransferState::Done);
        QCOMPARE(info.doneObjects(), 1);
        QCOMPARE(objectsIn(info, ResultGroup::SameRemoved), 1);
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("photo.jpg"))));
        QCOMPARE(readFile(dst(QStringLiteral("photo.jpg"))), QByteArray("x"));
    }

    // F5 / F6: what the folders of the two panes mean.
    void paneTransfers()
    {
        const auto copy = TransferKind::Copy;
        const auto move = TransferKind::Move;
        QCOMPARE(paneTransfer(copy, m_source, QString(), 1), PaneTransfer::NoTarget);
        QCOMPARE(paneTransfer(copy, m_source, m_target, 1), PaneTransfer::ToFolder);
        QCOMPARE(paneTransfer(move, m_source, m_target, 3), PaneTransfer::ToFolder);
        QCOMPARE(paneTransfer(copy, m_source, m_source + QLatin1Char('/'), 1), PaneTransfer::AskName);
        QCOMPARE(paneTransfer(copy, m_source, m_source, 2), PaneTransfer::CopyBeside);
        QCOMPARE(paneTransfer(move, m_source, m_source, 1), PaneTransfer::SameFolder);
        QCOMPARE(paneTransfer(move, m_source, m_source, 2), PaneTransfer::SameFolder);
    }

    // Copies next to the original: "(2)", then "(3)", also for the copy of a copy; nothing asked.
    void copyBeside()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "a", kOld));
        QVERIFY(writeFile(src(QStringLiteral("dir/in.txt")), "in", kOld));
        const QStringList both{src(QStringLiteral("a.txt")), src(QStringLiteral("dir"))};
        for (const int number : {2, 3}) {
            const quint64 id = m_queue->addCopyBeside(both);
            QVERIFY(id != 0);
            QCOMPARE(m_queue->addCopyBeside(both), 0); // F5 pressed twice
            QCOMPARE(answerUntilDone(id, ConflictAnswer::all(ConflictOutcome::Existing)), 0);
            QCOMPARE(m_queue->task(id)->doneObjects(), 2);
            QCOMPARE(readFile(src(QStringLiteral("a (%1).txt").arg(number))), QByteArray("a"));
            QCOMPARE(readFile(src(QStringLiteral("dir (%1)/in.txt").arg(number))), QByteArray("in"));
        }
        QCOMPARE(copyName(m_source, QStringLiteral("a.txt"), false), QStringLiteral("a (4).txt"));
        QCOMPARE(copyName(m_source, QStringLiteral("a (2).txt"), false), QStringLiteral("a (4).txt"));

        const quint64 named = m_queue->addCopyBeside({src(QStringLiteral("dir"))}, QStringLiteral("Other"));
        QCOMPARE(answerUntilDone(named, ConflictAnswer::all(ConflictOutcome::Existing)), 0);
        QCOMPARE(readFile(src(QStringLiteral("Other/in.txt"))), QByteArray("in"));
        QCOMPARE(m_queue->task(named)->publishedNames, QStringList{QStringLiteral("Other")});
        QCOMPARE(readFile(src(QStringLiteral("dir/in.txt"))), QByteArray("in"));
    }

    // The order in which tasks finished, for the one finished row of the panel.
    void finishedOrder()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "a", kOld));
        QVERIFY(writeFile(src(QStringLiteral("b.txt")), "b", kOld));
        const quint64 first = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QCOMPARE(m_queue->task(first)->finishedOrder, 0);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Done, kWaitMs);
        const quint64 second = m_queue->add(TransferKind::Copy, {src(QStringLiteral("b.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, second), TransferState::Done, kWaitMs);
        QVERIFY(m_queue->task(first)->finishedOrder > 0);
        QVERIFY(m_queue->task(second)->finishedOrder > m_queue->task(first)->finishedOrder);
    }

    // ---------------------------------------------------------------- task 021

    // The rows marked in the list keep their choice, the others follow the button of the card;
    // "Окремою папкою" takes the folder as a whole, whatever is marked.
    void marksAndTheCardButton_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("outcome");
        const QList<std::pair<const char *, ConflictOutcome>> buttons{
            {"skip", ConflictOutcome::Existing},       {"replace", ConflictOutcome::Incoming},
            {"both", ConflictOutcome::Both},           {"only older", ConflictOutcome::Newer},
            {"separate", ConflictOutcome::Separate},
        };
        for (const auto &[name, outcome] : buttons) {
            QTest::addRow("copy, %s", name) << int(TransferKind::Copy) << int(outcome);
            QTest::addRow("move, %s", name) << int(TransferKind::Move) << int(outcome);
        }
    }

    void marksAndTheCardButton()
    {
        QFETCH(int, kind);
        QFETCH(int, outcome);
        const auto button = static_cast<ConflictOutcome>(outcome);
        // 20 conflicts (in the first 2 of the unmarked ones the existing file is newer), 3 new.
        const auto name = [](int i) { return QStringLiteral("d/%1.txt").arg(i, 2, 10, QLatin1Char('0')); };
        for (int i = 0; i < 20; ++i) {
            const bool existingNewer = i == 5 || i == 6;
            QVERIFY(writeFile(src(name(i)), "incoming", existingNewer ? kOld : kNew));
            QVERIFY(writeFile(dst(name(i)), "existing!", existingNewer ? kNew : kOld));
        }
        for (int i = 20; i < 23; ++i)
            QVERIFY(writeFile(src(name(i)), "n", kNew));
        const quint64 id = m_queue->add(static_cast<TransferKind>(kind), {src(QStringLiteral("d"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        const TransferQuestion question = *m_queue->task(id)->question;
        QCOMPARE(question.files.size(), 20);

        // 3 to replace, 1 to skip, 1 to keep both; 15 without a mark.
        QList<KeepVersions> marks(20);
        for (qsizetype i = 0; i < 20; ++i) {
            const int number = QFileInfo(question.files[i].source).baseName().toInt();
            if (number < 3)
                marks[i] = versionsFor(ConflictMark::Replace);
            else if (number < 5)
                marks[i] = versionsFor(number == 3 ? ConflictMark::Skip : ConflictMark::Both);
        }
        QCOMPARE(countMarks(marks).marked(), 5);
        QVERIFY(!m_queue->answer(id, ConflictAnswer::all(button, marks.mid(1)))); // a row missing
        QVERIFY(m_queue->answer(id, ConflictAnswer::all(button, marks)));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        const auto numbered = [](int i) { return QStringLiteral("d/%1 (2).txt").arg(i, 2, 10, QLatin1Char('0')); };
        if (button == ConflictOutcome::Separate) {
            QCOMPARE(objectsIn(info, ResultGroup::Separate), 23);
            for (int i = 0; i < 20; ++i)
                QCOMPARE(readFile(dst(name(i))), QByteArray("existing!"));
            QCOMPARE(filesIn(dst(QStringLiteral("d (2)"))).size(), 23);
            return;
        }
        for (int i = 0; i < 20; ++i) {
            bool replaced = i < 3;
            bool both = i == 4;
            if (i >= 5) {
                replaced = button == ConflictOutcome::Incoming || (button == ConflictOutcome::Newer && i > 6);
                both = button == ConflictOutcome::Both;
            }
            QCOMPARE(readFile(dst(name(i))), QByteArray(replaced ? "incoming" : "existing!"));
            QCOMPARE(QFileInfo::exists(dst(numbered(i))), both);
        }
        const bool older = button == ConflictOutcome::Newer;
        QCOMPARE(objectsIn(info, ResultGroup::Done), 3);
        QCOMPARE(objectsIn(info, ResultGroup::ReplacedToTrash), button == ConflictOutcome::Incoming ? 18 : 3);
        QCOMPARE(objectsIn(info, ResultGroup::ReplacedOlderToTrash), older ? 13 : 0);
        QCOMPARE(objectsIn(info, ResultGroup::ExistingNewer), older ? 2 : 0);
        QCOMPARE(objectsIn(info, ResultGroup::KeptExisting), button == ConflictOutcome::Existing ? 16 : 1);
        QCOMPARE(objectsIn(info, ResultGroup::Numbered), button == ConflictOutcome::Both ? 16 : 1);
    }

    // Every row marked: "Продовжити" does exactly what was marked.
    void everyRowMarked()
    {
        for (const char *name : {"a.txt", "b.txt", "c.txt"}) {
            QVERIFY(writeFile(src(QString::fromLatin1(name)), "incoming", kNew));
            QVERIFY(writeFile(dst(QString::fromLatin1(name)), "existing!", kOld));
        }
        const quint64 id = m_queue->add(
            TransferKind::Copy,
            {src(QStringLiteral("a.txt")), src(QStringLiteral("b.txt")), src(QStringLiteral("c.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QVERIFY(m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::PerFile,
                                                        {versionsFor(ConflictMark::Replace),
                                                         versionsFor(ConflictMark::Skip),
                                                         versionsFor(ConflictMark::Both)})));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("incoming"));
        QCOMPARE(readFile(dst(QStringLiteral("b.txt"))), QByteArray("existing!"));
        QCOMPARE(readFile(dst(QStringLiteral("c.txt"))), QByteArray("existing!"));
        QCOMPARE(readFile(dst(QStringLiteral("c (2).txt"))), QByteArray("incoming"));
        QCOMPARE(m_queue->task(id)->numberedNames, QStringList{QStringLiteral("c (2).txt")});
    }

    // One file: the card can say the name "Зберегти обидва" gives.
    void theNameOfTheSecondVersion()
    {
        QVERIFY(writeFile(src(QStringLiteral("звіт.pdf")), "incoming", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("звіт.pdf")), "existing!", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("звіт (2).pdf")), "older still", kOld));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("звіт.pdf"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QCOMPARE(m_queue->task(id)->question->numberedName, QStringLiteral("звіт (3).pdf"));
        QVERIFY(m_queue->answer(id, ConflictAnswer::all(ConflictOutcome::Both)));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("звіт (3).pdf"))), QByteArray("incoming"));
        QCOMPARE(m_queue->task(id)->numberedNames, QStringList{QStringLiteral("звіт (3).pdf")});
    }

    // The folders chosen and those inside, all the files; a queued task says why it waits.
    void countsAndWaiting()
    {
        QVERIFY(writeFile(src(QStringLiteral("pack/a.bin")), pattern(8 * 1024 * 1024)));
        QVERIFY(writeFile(src(QStringLiteral("pack/in/b.txt")), "b"));
        QVERIFY(QDir().mkpath(src(QStringLiteral("pack/empty"))));
        QVERIFY(writeFile(src(QStringLiteral("one.txt")), "1"));
        QVERIFY(writeFile(src(QStringLiteral("two.txt")), "2"));
        m_fs->blockDelayMs = 100;
        const quint64 first =
            m_queue->add(TransferKind::Copy, {src(QStringLiteral("pack")), src(QStringLiteral("one.txt"))}, m_target);
        const quint64 second = m_queue->add(TransferKind::Copy, {src(QStringLiteral("two.txt"))}, m_target);
        QTRY_VERIFY_WITH_TIMEOUT(!m_queue->task(first)->counting, kWaitMs);
        QCOMPARE(m_queue->task(first)->folderCount, 3);
        QCOMPARE(m_queue->task(first)->fileCount, 3);
        QVERIFY(!m_queue->task(first)->waitsForFolders);
        QCOMPARE(stateOf(*m_queue, second), TransferState::Queued);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(second)->waitsForFolders, kWaitMs);
        QCOMPARE(m_queue->task(second)->fileCount, 1);
        m_fs->blockDelayMs = 0;
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, second), TransferState::Done, kWaitMs);
        QVERIFY(!m_queue->task(second)->waitsForFolders);
    }

    // "Повторити" only where another try can help.
    void whatCanBeRetried()
    {
        TransferTaskInfo task;
        task.state = TransferState::Failed;
        task.problem = TransferProblem();
        task.problem->kind = TransferProblem::Kind::IntoItself;
        QVERIFY(!task.canRetry());
        task.problem->kind = TransferProblem::Kind::TargetMissing;
        QVERIFY(!task.canRetry());
        task.problem->kind = TransferProblem::Kind::NotEnoughSpace;
        QVERIFY(task.canRetry());

        task = TransferTaskInfo();
        task.state = TransferState::Done;
        QVERIFY(!task.canRetry());
        TransferFailure failure;
        failure.kind = TransferErrorKind::TooLargeForFat32;
        task.failures = {failure};
        QVERIFY(!task.canRetry());
        failure.kind = TransferErrorKind::SourceMissing;
        task.failures = {failure};
        QVERIFY(!task.canRetry());
        failure.kind = TransferErrorKind::CannotRead;
        task.failures << failure;
        QVERIFY(task.canRetry());
        task.state = TransferState::Running;
        QVERIFY(!task.canRetry());
    }

    // The system's own words for "no access" are recognised, whatever its language.
    void causeOfASystemError()
    {
        using duo::core::platform::SystemErrorCause;
        const int denied = duo::tests::isWindows() ? 5 /* ERROR_ACCESS_DENIED */ : EACCES;
        const int full = duo::tests::isWindows() ? 112 /* ERROR_DISK_FULL */ : ENOSPC;
        QCOMPARE(m_fs->errorCause(qt_error_string(denied)), SystemErrorCause::NoAccess);
        QCOMPARE(m_fs->errorCause(qt_error_string(full)), SystemErrorCause::DiskFull);
        QCOMPARE(m_fs->errorCause(QStringLiteral("simulated")), SystemErrorCause::Other);
        QCOMPARE(m_fs->errorCause(QString()), SystemErrorCause::Other);
    }

    void folderAndDriveNames()
    {
        QCOMPARE(folderName(QStringLiteral("D:/Фото/Маки")), QStringLiteral("Маки"));
        QCOMPARE(folderName(QStringLiteral("/home/az/docs/")), QStringLiteral("docs"));
        QCOMPARE(driveName(QStringLiteral("E:/Квіти/Мальви")), QStringLiteral("E:"));
        QCOMPARE(driveName(QStringLiteral("/media/stick")), QString());
    }

    // The list behind "[20 файлів]": one mark per row, a second click clears it, a header marks
    // every row, the filter hides rows and keeps their marks, several folders have headings.
    void conflictListModel()
    {
        TransferQuestion question;
        for (const char *name : {"A", "B"}) {
            ConflictFolder folder;
            folder.source = QStringLiteral("/in/") + QLatin1String(name);
            folder.targetPath = QStringLiteral("/there/") + QLatin1String(name);
            folder.firstFile = question.files.size();
            folder.fileCount = 2;
            for (const char *file : {"/фото.jpg", "/sub/лист.txt"}) {
                TransferConflict conflict;
                conflict.source = folder.source + QString::fromUtf8(file);
                conflict.targetPath = folder.targetPath + QString::fromUtf8(file);
                question.files << conflict;
            }
            question.folders << folder;
        }
        ConflictListModel model(question, {});
        QCOMPARE(model.rowCount(), 6);
        QCOMPARE(model.fileAt(0), nullptr);
        QCOMPARE(model.index(0, 0).data().toString(), QStringLiteral("A"));
        QCOMPARE(model.index(2, 0).data().toString(), QDir::toNativeSeparators(QStringLiteral("sub/лист.txt")));
        QVERIFY(model.marks().isEmpty());

        QSignalSpy changed(&model, &ConflictListModel::marksChanged);
        model.toggle(1, ConflictMark::Replace);
        model.toggle(1, ConflictMark::Both); // instead of, not besides
        QCOMPARE(changed.size(), 2);
        QCOMPARE(model.counts().marked(), 1);
        QCOMPARE(model.counts().both, 1);
        QCOMPARE(model.marks().first(), versionsFor(ConflictMark::Both));
        model.toggle(1, ConflictMark::Both);
        QCOMPARE(model.counts().marked(), 0);
        model.toggle(0, ConflictMark::Skip); // a heading
        QCOMPARE(model.counts().marked(), 0);

        model.toggle(5, ConflictMark::Skip);
        model.setFilter(QStringLiteral("ФОТО"));
        QCOMPARE(model.rowCount(), 4); // two headings, two photos
        QCOMPARE(model.counts().skip, 1);
        model.toggleAll(ConflictMark::Replace); // the hidden rows too
        QVERIFY(model.allMarked(ConflictMark::Replace));
        QCOMPARE(model.counts().replace, 4);
        model.toggleAll(ConflictMark::Replace);
        QVERIFY(model.marks().isEmpty());
        model.setFilter(QStringLiteral("nothing like it"));
        QCOMPARE(model.rowCount(), 0);

        // Opened again: the marks made before.
        QList<KeepVersions> marks(4);
        marks[3] = versionsFor(ConflictMark::Skip);
        ConflictListModel again(question, marks);
        QVERIFY(again.isMarked(5, ConflictMark::Skip));
        QCOMPARE(again.marks(), marks);
    }

    // A pipe (Linux, macOS): counted, skipped, never opened; the task does not hang.
    void pipeSkippedNotOpened()
    {
        if (duo::tests::isWindows())
            QSKIP("no pipes among files on Windows");
        QVERIFY(writeFile(src(QStringLiteral("dir/a.txt")), "a"));
        const QString pipe = src(QStringLiteral("dir/pipe"));
        QCOMPARE(QProcess::execute(QStringLiteral("mkfifo"), {pipe}), 0);
        const QString direct = src(QStringLiteral("pipe2"));
        QCOMPARE(QProcess::execute(QStringLiteral("mkfifo"), {direct}), 0);
        QElapsedTimer clock;
        clock.start();
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("dir")), direct}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, 10000);
        QVERIFY(clock.elapsed() < 10000);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(objectsIn(info, ResultGroup::NotRegular), 2);
        QCOMPARE(objectsIn(info, ResultGroup::Done), 1);
        QCOMPARE(readFile(dst(QStringLiteral("dir/a.txt"))), QByteArray("a"));
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("dir/pipe"))));
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("pipe2"))));
    }

private:
    int m_counter = 0;
    QString m_countProblem;
};

QTEST_GUILESS_MAIN(TestTransfers)
#include "tst_transfers.moc"
