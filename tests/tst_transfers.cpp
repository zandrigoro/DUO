// Task 020: the transfer queue (copy and move between panes).

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimeZone>

#include <atomic>
#include <memory>
#include <mutex>

#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_names.h"
#include "duo/core/transfers/transfer_queue.h"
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
    FakeFileSystem() : LocalTransferFileSystem(1024 * 1024) {}

    QString volumeId(const QString &path) override
    {
        if (!otherVolume.isEmpty() && QDir::cleanPath(path).startsWith(otherVolume))
            return QStringLiteral("other-volume");
        return LocalTransferFileSystem::volumeId(path);
    }
    std::optional<qint64> freeBytes(const QString &folder) override
    {
        if (free)
            return free;
        return LocalTransferFileSystem::freeBytes(folder);
    }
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

private:
    void note(const QString &entry)
    {
        const std::lock_guard lock(mutex);
        log.append(entry);
    }

    std::mutex mutex;
    QStringList unreadable;
    QStringList log;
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
        m_queue.reset(); // cancels and waits
        m_fs.reset();
        QVERIFY2(m_countProblem.isEmpty(), qPrintable(m_countProblem));
    }

    // Waits for the task to end, answering each conflict with `answers` in turn (the last one
    // again when they run out). Returns the number of answers given.
    int answerUntilDone(quint64 id, const QList<ConflictAnswer> &answers)
    {
        int given = 0;
        QElapsedTimer clock;
        clock.start();
        while (clock.elapsed() < kWaitMs * 3) {
            const TransferState state = stateOf(*m_queue, id);
            if (isFinishedTransferState(state))
                return given;
            if (state == TransferState::DecisionNeeded
                && m_queue->answer(id, answers[std::min<qsizetype>(given, answers.size() - 1)]))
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

    void otherNameValidation()
    {
        QVERIFY(writeFile(dst(QStringLiteral("taken.txt")), "1"));
        QCOMPARE(checkNewName(m_target, QString()), NameProblem::Empty);
        QCOMPARE(checkNewName(m_target, QStringLiteral("a/b")), NameProblem::InvalidCharacters);
        QCOMPARE(checkNewName(m_target, QStringLiteral("..")), NameProblem::ReservedName);
        QCOMPARE(checkNewName(m_target, QString(300, QLatin1Char('x'))), NameProblem::TooLong);
        QCOMPARE(checkNewName(m_target, QStringLiteral("taken.txt")), NameProblem::Exists);
        QCOMPARE(checkNewName(m_target, QStringLiteral("free.txt")), NameProblem::None);
        if (duo::tests::isWindows()) {
            QCOMPARE(checkNewName(m_target, QStringLiteral("a:b")), NameProblem::InvalidCharacters);
            QCOMPARE(checkNewName(m_target, QStringLiteral("con.txt")), NameProblem::ReservedName);
            QCOMPARE(checkNewName(m_target, QStringLiteral("name.")), NameProblem::ReservedName);
            QCOMPARE(checkNewName(m_target, QStringLiteral("TAKEN.TXT")), NameProblem::Exists);
        }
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

    // A conflict on a shortcut is a file on a file.
    void shortcutConflictIsFileOnFile()
    {
        if (!duo::tests::isWindows())
            QSKIP("Shortcut files (.lnk) are a Windows thing");
        QVERIFY(QDir().mkpath(src(QStringLiteral("app"))));
        const QString shortcut = src(QStringLiteral("app.lnk"));
        QVERIFY(duo::tests::makeWindowsShortcut(src(QStringLiteral("app")), shortcut));
        const quint64 first = m_queue->add(TransferKind::Copy, {shortcut}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, first), TransferState::Done, kWaitMs);

        const quint64 second = m_queue->add(TransferKind::Copy, {shortcut}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, second), TransferState::DecisionNeeded, kWaitMs);
        const TransferConflict conflict = *m_queue->task(second)->conflict;
        QCOMPARE(conflict.kind, ConflictKind::FileOnFile);
        QVERIFY(!conflict.incoming.isFolder);
        QVERIFY(!conflict.existing.isFolder);
        // The shortcut's own size, not its target's (a folder, which QFileInfo reports as 0).
        QCOMPARE(conflict.incoming.size.value_or(-1), qint64(readFile(shortcut).size()));
        QCOMPARE(allowedConflictChoices(conflict.kind),
                 allowedConflictChoices(ConflictKind::FileOnFile));
        QVERIFY(m_queue->answer(second, {ConflictChoice::Replace, {}, false}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, second), TransferState::Done, kWaitMs);
        QVERIFY(m_queue->task(second)->failures.isEmpty());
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

        // At most 20 finished tasks are kept.
        QList<quint64> ids;
        for (int i = 0; i < TransferQueue::kKeptFinished + 5; ++i) {
            const QString folder = dst(QStringLiteral("k%1").arg(i));
            QVERIFY(QDir().mkpath(folder));
            ids << m_queue->add(TransferKind::Copy, {src(QStringLiteral("s.txt"))}, folder);
        }
        QTRY_VERIFY_WITH_TIMEOUT(!m_queue->hasActiveTasks(), kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->tasks().size(), TransferQueue::kKeptFinished, kWaitMs);
        QVERIFY(m_queue->task(ids.last()));
        QVERIFY(!m_queue->task(running));

        m_queue->clearFinished();
        QVERIFY(m_queue->tasks().isEmpty());
    }

    // ---------------------------------------------------------------- conflicts

    void conflictWaitsAndNothingReplacedWithoutAnswer()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new"));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "old"));
        QVERIFY(writeFile(src(QStringLiteral("other.txt")), "o"));
        QVERIFY(QDir().mkpath(apart(QStringLiteral("elsewhere"))));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        const quint64 next = m_queue->add(TransferKind::Copy, {src(QStringLiteral("other.txt"))},
                                          apart(QStringLiteral("elsewhere")));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        // The rest of the queue goes on.
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, next), TransferState::Done, kWaitMs);
        QTest::qWait(300);
        QCOMPARE(stateOf(*m_queue, id), TransferState::DecisionNeeded);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("old"));

        const TransferConflict conflict = *m_queue->task(id)->conflict;
        QCOMPARE(conflict.kind, ConflictKind::FileOnFile);
        QCOMPARE(conflict.incoming.size, 3);
        QCOMPARE(conflict.existing.size, 3);
        QCOMPARE(QFileInfo(conflict.targetPath).fileName(), QStringLiteral("a.txt"));

        // Merge is not offered for files.
        QVERIFY(!m_queue->answer(id, {ConflictChoice::Merge, {}, false}));
        QVERIFY(m_queue->answer(id, {ConflictChoice::Replace, {}, false}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("new"));
        QVERIFY(temporaryFiles(m_target).isEmpty());
    }

    void conflictSkip()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new"));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "old"));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QVERIFY(m_queue->answer(id, {ConflictChoice::Skip, {}, false}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("old"));
        QCOMPARE(m_queue->task(id)->doneFiles, 1);
        QCOMPARE(m_queue->task(id)->copiedFiles, 0);
    }

    void conflictReplaceIfNewer()
    {
        QVERIFY(writeFile(src(QStringLiteral("newer.txt")), "src-newer", kNew));
        QVERIFY(writeFile(dst(QStringLiteral("newer.txt")), "dst-older", kOld));
        QVERIFY(writeFile(src(QStringLiteral("older.txt")), "src-older", kOld));
        QVERIFY(writeFile(dst(QStringLiteral("older.txt")), "dst-newer", kNew));
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("newer.txt")), src(QStringLiteral("older.txt"))},
                                        m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QVERIFY(m_queue->answer(id, {ConflictChoice::ReplaceIfNewer, {}, true}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("newer.txt"))), QByteArray("src-newer"));
        QCOMPARE(readFile(dst(QStringLiteral("older.txt"))), QByteArray("dst-newer"));
    }

    void conflictKeepBothNumbering()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new"));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "old"));
        QVERIFY(writeFile(dst(QStringLiteral("a (2).txt")), "old2"));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QVERIFY(m_queue->answer(id, {ConflictChoice::KeepBoth, {}, false}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("old"));
        QCOMPARE(readFile(dst(QStringLiteral("a (3).txt"))), QByteArray("new"));
        QCOMPARE(m_queue->task(id)->publishedNames, QStringList{QStringLiteral("a (3).txt")});
    }

    void conflictOtherName()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new"));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "old"));
        QVERIFY(writeFile(dst(QStringLiteral("taken.txt")), "t"));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QVERIFY(!m_queue->answer(id, {ConflictChoice::OtherName, QStringLiteral("taken.txt"), false}));
        QVERIFY(!m_queue->answer(id, {ConflictChoice::OtherName, QStringLiteral("bad/name"), false}));
        QVERIFY(!m_queue->answer(id, {ConflictChoice::OtherName, QString(), false}));
        QVERIFY(m_queue->answer(id, {ConflictChoice::OtherName, QStringLiteral("renamed.txt"), false}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("renamed.txt"))), QByteArray("new"));
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("old"));
    }

    void conflictForAllInThisTask()
    {
        for (const QString &name : {QStringLiteral("1.txt"), QStringLiteral("2.txt"), QStringLiteral("3.txt")}) {
            QVERIFY(writeFile(src(name), "new"));
            QVERIFY(writeFile(dst(name), "old"));
        }
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("1.txt")), src(QStringLiteral("2.txt")),
                                         src(QStringLiteral("3.txt"))},
                                        m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QVERIFY(m_queue->answer(id, {ConflictChoice::Replace, {}, true}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        for (const QString &name : {QStringLiteral("1.txt"), QStringLiteral("2.txt"), QStringLiteral("3.txt")})
            QCOMPARE(readFile(dst(name)), QByteArray("new"));
    }

    void conflictForAllOnlySameKind()
    {
        QVERIFY(writeFile(src(QStringLiteral("f.txt")), "new"));
        QVERIFY(writeFile(dst(QStringLiteral("f.txt")), "old"));
        QVERIFY(writeFile(src(QStringLiteral("dir/x.txt")), "x"));
        QVERIFY(QDir().mkpath(dst(QStringLiteral("dir"))));
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("f.txt")), src(QStringLiteral("dir"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QCOMPARE(m_queue->task(id)->conflict->kind, ConflictKind::FileOnFile);
        QVERIFY(m_queue->answer(id, {ConflictChoice::Skip, {}, true}));
        // The folder conflict is another kind: asked again.
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->conflict
                                     && m_queue->task(id)->conflict->kind == ConflictKind::FolderOnFolder,
                                 kWaitMs);
        QVERIFY(m_queue->answer(id, {ConflictChoice::Merge, {}, false}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("dir/x.txt"))), QByteArray("x"));
    }

    void folderMergeWithInnerConflicts()
    {
        QVERIFY(writeFile(src(QStringLiteral("dir/new.txt")), "n"));
        QVERIFY(writeFile(src(QStringLiteral("dir/same.txt")), "src"));
        QVERIFY(writeFile(src(QStringLiteral("dir/sub/deep.txt")), "d"));
        QVERIFY(writeFile(dst(QStringLiteral("dir/same.txt")), "dst"));
        QVERIFY(writeFile(dst(QStringLiteral("dir/keep.txt")), "k"));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("dir"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QCOMPARE(m_queue->task(id)->conflict->kind, ConflictKind::FolderOnFolder);
        QVERIFY(!m_queue->answer(id, {ConflictChoice::Replace, {}, false}));
        QVERIFY(m_queue->answer(id, {ConflictChoice::Merge, {}, false}));
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->conflict
                                     && m_queue->task(id)->conflict->kind == ConflictKind::FileOnFile,
                                 kWaitMs);
        QVERIFY(m_queue->task(id)->conflict->source.endsWith(QLatin1String("same.txt")));
        QVERIFY(m_queue->answer(id, {ConflictChoice::Skip, {}, false}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("dir/same.txt"))), QByteArray("dst"));
        QCOMPARE(readFile(dst(QStringLiteral("dir/new.txt"))), QByteArray("n"));
        QCOMPARE(readFile(dst(QStringLiteral("dir/keep.txt"))), QByteArray("k"));
        QCOMPARE(readFile(dst(QStringLiteral("dir/sub/deep.txt"))), QByteArray("d"));
    }

    void sameVolumeMoveMerge()
    {
        QVERIFY(writeFile(src(QStringLiteral("dir/a.txt")), "a"));
        QVERIFY(writeFile(src(QStringLiteral("dir/b.txt")), "b"));
        QVERIFY(writeFile(dst(QStringLiteral("dir/c.txt")), "c"));
        const quint64 id = m_queue->add(TransferKind::Move, {src(QStringLiteral("dir"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QVERIFY(m_queue->answer(id, {ConflictChoice::Merge, {}, false}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(m_fs->copyCalls.load(), 0);
        QVERIFY(!QFileInfo::exists(src(QStringLiteral("dir"))));
        QCOMPARE(QDir(dst(QStringLiteral("dir"))).entryList(QDir::Files),
                 (QStringList{QStringLiteral("a.txt"), QStringLiteral("b.txt"), QStringLiteral("c.txt")}));
        QCOMPARE(m_queue->task(id)->doneFiles, m_queue->task(id)->totalFiles);
    }

    void fileAndFolderNeverReplaceEachOther()
    {
        QVERIFY(writeFile(src(QStringLiteral("thing")), "file"));
        QVERIFY(writeFile(dst(QStringLiteral("thing/inside.txt")), "i"));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("thing"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QCOMPARE(m_queue->task(id)->conflict->kind, ConflictKind::FileAndFolder);
        QCOMPARE(allowedConflictChoices(ConflictKind::FileAndFolder),
                 (QList<ConflictChoice>{ConflictChoice::Skip, ConflictChoice::KeepBoth, ConflictChoice::OtherName}));
        QVERIFY(!m_queue->answer(id, {ConflictChoice::Replace, {}, false}));
        QVERIFY(!m_queue->answer(id, {ConflictChoice::ReplaceIfNewer, {}, false}));
        QVERIFY(!m_queue->answer(id, {ConflictChoice::Merge, {}, false}));
        QVERIFY(m_queue->answer(id, {ConflictChoice::KeepBoth, {}, false}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QVERIFY(QFileInfo(dst(QStringLiteral("thing"))).isDir());
        QCOMPARE(readFile(dst(QStringLiteral("thing (2)"))), QByteArray("file"));
    }

    void cancelWhileWaitingForDecision()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new"));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "old"));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        m_queue->cancel(id);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Cancelled, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("a.txt"))), QByteArray("old"));
    }

    // The author's case (020-fix-3): a folder copied to B, then moved back from B over the
    // original on the same volume; Merge, then Replace for all.
    void moveBackOverOriginalMergeReplaceAll()
    {
        constexpr int kFiles = 50;
        const QString a = src(QStringLiteral("pack"));
        for (int i = 0; i < kFiles; ++i)
            QVERIFY(writeFile(QDir(a).filePath(QStringLiteral("f%1.txt").arg(i)), "original"));
        const quint64 copy = m_queue->add(TransferKind::Copy, {a}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, copy), TransferState::Done, kWaitMs);
        for (int i = 0; i < kFiles; ++i)
            QVERIFY(writeFile(dst(QStringLiteral("pack/f%1.txt").arg(i)), "edited in B"));

        const quint64 move = m_queue->add(TransferKind::Move, {dst(QStringLiteral("pack"))}, m_source);
        const int answers = answerUntilDone(move, {{ConflictChoice::Merge, {}, false},
                                                   {ConflictChoice::Replace, {}, true}});
        QCOMPARE(answers, 2); // one for the folder, one for all the files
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

    // The same with one answer per file, some skipped, and a nested folder merged too.
    void moveBackOverOriginalAnsweredOneByOne()
    {
        const QString a = src(QStringLiteral("pack"));
        for (int i = 0; i < 6; ++i)
            QVERIFY(writeFile(QDir(a).filePath(QStringLiteral("f%1.txt").arg(i)), "o"));
        QVERIFY(writeFile(QDir(a).filePath(QStringLiteral("sub/s.txt")), "o"));
        const quint64 copy = m_queue->add(TransferKind::Copy, {a}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, copy), TransferState::Done, kWaitMs);
        QVERIFY(writeFile(dst(QStringLiteral("pack/only-in-b.txt")), "b"));

        const quint64 move = m_queue->add(TransferKind::Move, {dst(QStringLiteral("pack"))}, m_source);
        const int answers = answerUntilDone(move, {{ConflictChoice::Merge, {}, false},
                                                   {ConflictChoice::Skip, {}, false},
                                                   {ConflictChoice::Replace, {}, false},
                                                   {ConflictChoice::KeepBoth, {}, false},
                                                   {ConflictChoice::Replace, {}, false}});
        QVERIFY(answers > 0);
        const TransferTaskInfo info = *m_queue->task(move);
        QCOMPARE(info.state, TransferState::Done);
        QCOMPARE(info.doneFiles, info.totalFiles);
        QVERIFY(info.copiedFiles <= info.totalFiles);
        QCOMPARE(info.totalFiles, 8); // 6 files, only-in-b.txt, sub/s.txt
    }

    // ---------------------------------------------------------------- 020-fix-7

    // The author's case: folder "1" (50 files, some nested) copied twice. The second time
    // one answer (Merge, keep the newer, for all) covers everything inside.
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
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, second), TransferState::DecisionNeeded, kWaitMs);
        QCOMPARE(m_queue->task(second)->conflict->kind, ConflictKind::FolderOnFolder);
        // The card's count: every same-name file, nested ones too; only-here.txt is not.
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(second)->conflict->sameNameFiles.has_value(), kWaitMs);
        QCOMPARE(*m_queue->task(second)->conflict->sameNameFiles, 50);

        const int answers = answerUntilDone(
            second, {{ConflictChoice::Merge, {}, true, ConflictChoice::ReplaceIfNewer}});
        QCOMPARE(answers, 1);
        const TransferTaskInfo info = *m_queue->task(second);
        QCOMPARE(info.state, TransferState::Done);
        QVERIFY(info.failures.isEmpty());
        QCOMPARE(readFile(dst(QStringLiteral("1/f0.txt"))), QByteArray("newer here"));
        QCOMPARE(readFile(dst(QStringLiteral("1/f1.txt"))), QByteArray("newer here"));
        QCOMPARE(readFile(dst(QStringLiteral("1/sub/deeper/s3.txt"))), QByteArray("newer here"));
        QCOMPARE(readFile(dst(QStringLiteral("1/f2.txt"))), QByteArray("newer there"));
        QCOMPARE(readFile(dst(QStringLiteral("1/f5.txt"))), QByteArray("first"));
        QCOMPARE(readFile(dst(QStringLiteral("1/only-here.txt"))), QByteArray("new"));
        QCOMPARE(info.doneFiles, info.totalFiles);
    }

    // The rule is a Merge's only; "for all" takes it to the other folders of the task.
    void folderRuleForAllCoversOtherFolders()
    {
        for (const QString &folder : {QStringLiteral("a"), QStringLiteral("b")}) {
            QVERIFY(writeFile(src(folder + QStringLiteral("/x.txt")), "src"));
            QVERIFY(writeFile(dst(folder + QStringLiteral("/x.txt")), "dst"));
        }
        const quint64 id = m_queue->add(TransferKind::Copy,
                                        {src(QStringLiteral("a")), src(QStringLiteral("b"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QVERIFY(!m_queue->answer(id, {ConflictChoice::Skip, {}, false, ConflictChoice::Replace}));
        QVERIFY(!m_queue->answer(id, {ConflictChoice::Merge, {}, false, ConflictChoice::OtherName}));
        QVERIFY(!m_queue->answer(id, {ConflictChoice::Merge, {}, false, ConflictChoice::Merge}));
        QCOMPARE(answerUntilDone(id, {{ConflictChoice::Merge, {}, true, ConflictChoice::Replace}}), 1);
        QCOMPARE(readFile(dst(QStringLiteral("a/x.txt"))), QByteArray("src"));
        QCOMPARE(readFile(dst(QStringLiteral("b/x.txt"))), QByteArray("src"));
    }

    // Merge with "ask about each" asks per file, as before; a file meeting a folder inside
    // asks even under a rule, and is not in the count.
    void folderRuleLeavesFileAndFolderToTheUser()
    {
        QVERIFY(writeFile(src(QStringLiteral("dir/thing")), "file"));
        QVERIFY(writeFile(src(QStringLiteral("dir/same.txt")), "src"));
        QVERIFY(writeFile(dst(QStringLiteral("dir/thing/inside.txt")), "i"));
        QVERIFY(writeFile(dst(QStringLiteral("dir/same.txt")), "dst"));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("dir"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::DecisionNeeded, kWaitMs);
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->conflict->sameNameFiles.has_value(), kWaitMs);
        QCOMPARE(*m_queue->task(id)->conflict->sameNameFiles, 1);
        QVERIFY(m_queue->answer(id, {ConflictChoice::Merge, {}, false, ConflictChoice::Replace}));
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->conflict
                                     && m_queue->task(id)->conflict->kind == ConflictKind::FileAndFolder,
                                 kWaitMs);
        QVERIFY(m_queue->answer(id, {ConflictChoice::Skip, {}, false}));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        QCOMPARE(readFile(dst(QStringLiteral("dir/same.txt"))), QByteArray("src"));
        QVERIFY(QFileInfo(dst(QStringLiteral("dir/thing"))).isDir());

        // "Ask about each": no rule, one question per file.
        QVERIFY(writeFile(src(QStringLiteral("two/p.txt")), "src"));
        QVERIFY(writeFile(src(QStringLiteral("two/q.txt")), "src"));
        QVERIFY(writeFile(dst(QStringLiteral("two/p.txt")), "dst"));
        QVERIFY(writeFile(dst(QStringLiteral("two/q.txt")), "dst"));
        const quint64 each = m_queue->add(TransferKind::Copy, {src(QStringLiteral("two"))}, m_target);
        QCOMPARE(answerUntilDone(each, {{ConflictChoice::Merge, {}, false},
                                        {ConflictChoice::Replace, {}, false},
                                        {ConflictChoice::Skip, {}, false}}),
                 3);
    }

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
        QCOMPARE(answerUntilDone(id, {{ConflictChoice::Merge, {}, false, ConflictChoice::ReplaceIfNewer}}), 1);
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
        const int answers = answerUntilDone(id, {{ConflictChoice::Merge, {}, false, ConflictChoice::Skip}});
        QVERIFY(QDir::setCurrent(before));
        QCOMPARE(answers, 1);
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
        QVERIFY(m_queue->task(copy)->singleFolder);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, copy), TransferState::Done, kWaitMs);
        QVERIFY(!m_queue->task(copy)->countsObjects);
        QCOMPARE(m_queue->task(copy)->totalFiles, 2);
        QVERIFY(QDir(dst(QStringLiteral("pack"))).removeRecursively());

        // A move on one volume counts the objects chosen: here one folder.
        const quint64 move = m_queue->add(TransferKind::Move, {src(QStringLiteral("pack"))}, m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, move), TransferState::Done, kWaitMs);
        TransferTaskInfo info = *m_queue->task(move);
        QVERIFY(info.singleFolder);
        QVERIFY(info.countsObjects);
        QCOMPARE(info.totalFiles, 1);
        QCOMPARE(info.copiedFiles, 1);

        // Two files moved: objects, not one folder.
        const quint64 files = m_queue->add(TransferKind::Move,
                                           {src(QStringLiteral("one.txt")), src(QStringLiteral("two.txt"))},
                                           m_target);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, files), TransferState::Done, kWaitMs);
        info = *m_queue->task(files);
        QVERIFY(!info.singleFolder);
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
        QTest::addColumn<int>("choice");    // ConflictChoice for the files
        QTest::addColumn<bool>("forAll");
        QTest::addColumn<bool>("failures"); // one unreadable file inside
        const QList<std::pair<const char *, ConflictChoice>> choices{
            {"skip", ConflictChoice::Skip},
            {"replace", ConflictChoice::Replace},
            {"newer", ConflictChoice::ReplaceIfNewer},
            {"both", ConflictChoice::KeepBoth}};
        for (int kind = 0; kind < 3; ++kind) {
            for (const auto &[name, choice] : choices) {
                for (const bool forAll : {false, true}) {
                    for (const bool failures : {false, true}) {
                        QTest::addRow("kind%d-%s-%s-%s", kind, name, forAll ? "all" : "each",
                                      failures ? "fail" : "ok")
                            << kind << static_cast<int>(choice) << forAll << failures;
                    }
                }
            }
        }
    }

    void countsStayWithinTotals()
    {
        QFETCH(int, kind);
        QFETCH(int, choice);
        QFETCH(bool, forAll);
        QFETCH(bool, failures);
        // pack/{a,b,c}.txt, pack/sub/{d,e}.txt, pack/sub/deep/f.txt, pack/new.txt; the target
        // has the same pack without new.txt (conflicts everywhere else).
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
        const ConflictAnswer files{static_cast<ConflictChoice>(choice), {}, forAll};
        const int answers = answerUntilDone(id, {{ConflictChoice::Merge, {}, true}, files});
        QVERIFY(answers > 0);
        const TransferTaskInfo info = *m_queue->task(id);
        QCOMPARE(info.state, TransferState::Done);
        QCOMPARE(info.totalFiles, 7);
        QCOMPARE(info.doneFiles, info.totalFiles);
        QVERIFY(info.copiedFiles <= info.totalFiles);
        if (kind != 1)
            QCOMPARE(info.doneBytes, info.totalBytes);
        if (forAll)
            QCOMPARE(answers, 2);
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
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new"));
        QVERIFY(writeFile(dst(QStringLiteral("a.txt")), "old"));
        QVERIFY(QFile::setPermissions(dst(QStringLiteral("a.txt")),
                                      QFileDevice::ReadOwner | QFileDevice::ReadUser));
        const quint64 id = m_queue->add(TransferKind::Copy, {src(QStringLiteral("a.txt"))}, m_target);
        QCOMPARE(answerUntilDone(id, {{ConflictChoice::Replace, {}, false}}), 1);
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
        QCOMPARE(answerUntilDone(second, {{ConflictChoice::Replace, {}, false}}), 1);
        QVERIFY2(m_queue->task(second)->failures.isEmpty(),
                 qPrintable(m_queue->task(second)->failures.value(0).detail));
        QCOMPARE(readFile(dst(QStringLiteral("ro.txt"))), QByteArray("second"));
        QVERIFY(!QFileInfo(dst(QStringLiteral("ro.txt"))).isWritable());

        // Moved back over the original on one volume, Replace: renamed over the read-only file.
        const quint64 back = m_queue->add(TransferKind::Move, {dst(QStringLiteral("ro.txt"))}, m_source);
        QCOMPARE(answerUntilDone(back, {{ConflictChoice::Replace, {}, false}}), 1);
        QVERIFY2(m_queue->task(back)->failures.isEmpty(),
                 qPrintable(m_queue->task(back)->failures.value(0).detail));
        QVERIFY(!QFileInfo::exists(dst(QStringLiteral("ro.txt"))));
        QCOMPARE(readFile(file), QByteArray("second"));

        QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }

    // What cannot be written is still collected and the task goes on. Windows: a read-only
    // file held open by another program (a sharing violation), which keeps its attribute.
    // Linux and macOS: a folder without write permission.
    void readOnlyTargetCollected()
    {
        QVERIFY(writeFile(src(QStringLiteral("a.txt")), "new"));
        QVERIFY(writeFile(src(QStringLiteral("b.txt")), "b"));
        QString readOnlyThing;
        QFile holder;
        if (duo::tests::isWindows()) {
            readOnlyThing = dst(QStringLiteral("a.txt"));
            QVERIFY(writeFile(readOnlyThing, "old"));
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
            QCOMPARE(answerUntilDone(id, {{ConflictChoice::Replace, {}, false}}), 1);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(*m_queue, id), TransferState::Done, kWaitMs);
        const TransferTaskInfo info = *m_queue->task(id);
        QVERIFY(!info.failures.isEmpty());
        QCOMPARE(info.failures.first().kind,
                 duo::tests::isWindows() ? TransferErrorKind::CannotReplace : TransferErrorKind::CannotWrite);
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

private:
    int m_counter = 0;
    QString m_countProblem;
};

QTEST_GUILESS_MAIN(TestTransfers)
#include "tst_transfers.moc"
