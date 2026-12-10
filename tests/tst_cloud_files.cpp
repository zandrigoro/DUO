// Task 029: files that are only in the cloud. Counting them and looking for conflicts downloads
// nothing; while one is copied the task says that it downloads, and from where; Cancel stops it.

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>
#include <memory>

#include "duo/core/transfers/transfer_queue.h"
#include "test_support.h"

#ifdef Q_OS_WIN
#include "windows_cloud_folder.h"
#endif

using namespace duo::core;
using namespace duo::tests;
using platform::CopyBlockCallback;
using platform::CopyResult;
using platform::LocalTransferFileSystem;

namespace {

constexpr int kWaitMs = 30000;
constexpr qint64 kMiB = 1024 * 1024;

// The local disks, where a file whose name begins with "cloud" is only in the cloud.
class FakeFileSystem : public LocalTransferFileSystem
{
public:
    FakeFileSystem() : LocalTransferFileSystem(kMiB, false) {}

    bool isCloudOnly(const QString &path) override
    {
        return QFileInfo(path).fileName().startsWith(QLatin1String("cloud"));
    }
    QString cloudName(const QString &) override { return name; }
    QString volumeId(const QString &path) override
    {
        return !other.isEmpty() && path.startsWith(other) ? QStringLiteral("other") : QStringLiteral("first");
    }
    CopyResult copyFile(const QString &source, const QString &target, const CopyBlockCallback &onBlock) override
    {
        ++copies;
        while (hold && onBlock(0)) // the first bytes do not come yet
            QThread::msleep(5);
        return LocalTransferFileSystem::copyFile(source, target, onBlock);
    }

    QString name = QStringLiteral("OneDrive");
    QString other; // what is in it is on another disk
    std::atomic<int> copies{0};
    std::atomic<bool> hold{false};
};

bool writeFile(const QString &path, qint64 size)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(QByteArray(size, 'x')) == size;
}

} // namespace

class TestCloudFiles : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        m_root = QFileInfo(m_dir->path()).canonicalFilePath();
        QVERIFY(QDir().mkpath(at("a")) && QDir().mkpath(at("b")));
        m_fs = std::make_shared<FakeFileSystem>();
        m_queue = std::make_unique<TransferQueue>(m_fs);
    }
    void cleanup()
    {
        m_queue.reset();
        m_dir.reset();
    }

    // On Linux and macOS the content cannot even be read here: names, sizes and times are enough.
    void countingOpensNothing()
    {
        QVERIFY(writeFile(at("a/folder/cloud 1"), 1000));
        QVERIFY(writeFile(at("a/folder/cloud 2"), 200));
        QVERIFY(writeFile(at("b/folder/cloud 1"), 5)); // different: the task asks
        if (!isWindows()) {
            QVERIFY(QFile::setPermissions(at("a/folder/cloud 1"), {}));
            QVERIFY(!QFile(at("a/folder/cloud 1")).open(QIODevice::ReadOnly));
        }
        const quint64 id = m_queue->add(TransferKind::Copy, {at("a/folder")}, at("b"));
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->task(id)->state, TransferState::DecisionNeeded, kWaitMs);
        const TransferTaskInfo task = *m_queue->task(id);
        QCOMPARE(task.totalBytes, 1200);
        QCOMPARE(task.question->files.size(), 1);
        QCOMPARE(task.question->files.first().incoming.size, 1000);
        QCOMPARE(m_fs->copies.load(), 0);
        QVERIFY(!task.downloadsFrom);
        m_queue->cancelAllAndWait();
        QFile::setPermissions(at("a/folder/cloud 1"), QFile::ReadOwner | QFile::WriteOwner);
    }

    void saysThatItDownloads_data()
    {
        QTest::addColumn<bool>("cloud");
        QTest::addColumn<QString>("name");
        QTest::newRow("OneDrive") << true << QStringLiteral("OneDrive");
        QTest::newRow("no name") << true << QString();
        QTest::newRow("on this computer") << false << QString();
    }
    void saysThatItDownloads()
    {
        QFETCH(bool, cloud);
        QFETCH(QString, name);
        m_fs->name = name;
        m_fs->hold = true;
        const QString source = cloud ? at("a/cloud") : at("a/here");
        QVERIFY(writeFile(source, 3 * kMiB));
        const quint64 id = m_queue->add(TransferKind::Copy, {source}, at("b"));
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->task(id)->currentFile, source, kWaitMs);
        QCOMPARE(m_queue->task(id)->downloadsFrom.has_value(), cloud);
        QCOMPARE(m_queue->task(id)->downloadsFrom.value_or(QString()), name);
        m_fs->hold = false;
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->task(id)->state, TransferState::Done, kWaitMs);
        QVERIFY(!m_queue->task(id)->downloadsFrom);
        QCOMPARE(m_queue->task(id)->doneBytes, 3 * kMiB);
        QVERIFY(m_queue->task(id)->failures.isEmpty());
    }

    void cancelStopsTheDownload()
    {
        m_fs->hold = true;
        QVERIFY(writeFile(at("a/cloud 1"), 3 * kMiB) && writeFile(at("a/cloud 2"), kMiB));
        const quint64 id = m_queue->add(TransferKind::Copy, {at("a/cloud 1"), at("a/cloud 2")}, at("b"));
        QTRY_VERIFY_WITH_TIMEOUT(m_queue->task(id)->downloadsFrom, kWaitMs);
        m_queue->cancel(id);
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->task(id)->state, TransferState::Cancelled, kWaitMs);
        QCOMPARE(m_fs->copies.load(), 1);
        QVERIFY(!m_queue->task(id)->downloadsFrom);
        QVERIFY(QDir(at("b")).isEmpty());
    }

    void moveDownloadsOnlyToAnotherDisk_data()
    {
        QTest::addColumn<bool>("otherDisk");
        QTest::newRow("in the same cloud folder") << false;
        QTest::newRow("to another disk") << true;
    }
    void moveDownloadsOnlyToAnotherDisk()
    {
        QFETCH(bool, otherDisk);
        if (otherDisk)
            m_fs->other = at("b");
        QVERIFY(writeFile(at("a/cloud 1"), 10) && writeFile(at("a/folder/cloud 2"), 10));
        const quint64 id = m_queue->add(TransferKind::Move, {at("a/cloud 1"), at("a/folder")}, at("b"));
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->task(id)->state, TransferState::Done, kWaitMs);
        QCOMPARE(m_fs->copies.load(), otherDisk ? 2 : 0);
        QVERIFY(QFileInfo::exists(at("b/folder/cloud 2")) && QDir(at("a")).isEmpty());
    }

    // A real cloud folder of Windows, without a network.
    void windowsCloudFolder()
    {
#ifdef Q_OS_WIN
        constexpr qint64 kSize = 5 * kMiB + 7;
        QString why;
        const std::unique_ptr<WindowsCloudFolder> cloud = WindowsCloudFolder::create(at("a"), &why);
        if (!cloud)
            QSKIP(qPrintable(QStringLiteral("Windows makes no cloud folder here: ") + why));
        LocalTransferFileSystem disks;
        TransferQueue queue;
        for (const char *name : {"new", "different", "shortcut.lnk", "slow", "other"})
            QVERIFY(cloud->addFile(QString::fromLatin1(name), kSize));
        QVERIFY(disks.isCloudOnly(at("a/new")) && disks.isCloudOnly(at("a/shortcut.lnk")));
        QVERIFY(!disks.isCloudOnly(at("a")));
        QCOMPARE(disks.cloudName(at("a")), QStringLiteral("DUO Test"));
        QCOMPARE(disks.cloudName(at("b")), QString());

        // Counting, the conflicts and the free space: no request for data.
        QVERIFY(writeFile(at("b/different"), 3) && writeFile(at("b/shortcut.lnk"), 3));
        const QStringList asked{at("a/different"), at("a/shortcut.lnk")};
        const quint64 first = queue.add(TransferKind::Copy, asked, at("b"));
        QTRY_COMPARE_WITH_TIMEOUT(queue.task(first)->state, TransferState::DecisionNeeded, kWaitMs);
        QCOMPARE(queue.task(first)->totalBytes, 2 * kSize);
        QCOMPARE(queue.task(first)->question->files.size(), 2);
        QCOMPARE(cloud->requests.load(), 0);
        queue.cancel(first);
        QTRY_VERIFY_WITH_TIMEOUT(!queue.hasActiveTasks(), kWaitMs);

        // The same for a folder with them in it. Then nothing comes for the first file.
        cloud->silent = true;
        QVERIFY(QDir().mkpath(at("b/whole")));
        const quint64 whole = queue.add(TransferKind::Copy, {at("a")}, at("b/whole"));
        QTRY_VERIFY_WITH_TIMEOUT(queue.task(whole)->downloadsFrom, kWaitMs);
        QCOMPARE(queue.task(whole)->totalBytes, 5 * kSize);
        QTRY_COMPARE_WITH_TIMEOUT(cloud->requests.load(), 1, kWaitMs);
        QElapsedTimer clock;
        clock.start();
        queue.cancel(whole);
        QTRY_VERIFY_WITH_TIMEOUT(!queue.hasActiveTasks(), kWaitMs);
        qInfo("cancelled after %lld ms", clock.elapsed());
        QVERIFY(clock.elapsed() < 3000);
        QCOMPARE(queue.task(whole)->state, TransferState::Cancelled);
        QVERIFY(QDir(at("b/whole/a")).isEmpty());
        cloud->silent = false;

        // The whole file comes, and its bytes are counted once.
        cloud->blockDelayMs = 300;
        QVERIFY(disks.isCloudOnly(at("a/slow")));
        const quint64 slow = queue.add(TransferKind::Copy, {at("a/slow")}, at("b"));
        QTRY_VERIFY_WITH_TIMEOUT(queue.task(slow)->downloadsFrom, kWaitMs);
        QCOMPARE(*queue.task(slow)->downloadsFrom, QStringLiteral("DUO Test"));
        QTRY_VERIFY_WITH_TIMEOUT(queue.task(slow)->doneBytes > 0, kWaitMs); // as they come, not at the end
        QVERIFY(queue.task(slow)->doneBytes < kSize);
        QTRY_COMPARE_WITH_TIMEOUT(queue.task(slow)->state, TransferState::Done, kWaitMs);
        QVERIFY(queue.task(slow)->failures.isEmpty());
        QCOMPARE(queue.task(slow)->doneBytes, kSize);
        QVERIFY(!disks.isCloudOnly(at("b/slow")));
        QFile copy(at("b/slow"));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        const QByteArray data = copy.readAll();
        QCOMPARE(data.size(), kSize);
        for (qsizetype i = 0; i < data.size(); ++i) {
            if (data[i] != WindowsCloudFolder::byteAt(i))
                QFAIL(qPrintable(QStringLiteral("another byte at %1").arg(i)));
        }

        // A move inside the cloud folder is a rename.
        QVERIFY(QDir().mkpath(at("a/sub")));
        const int before = cloud->requests;
        const quint64 move = queue.add(TransferKind::Move, {at("a/new"), at("a/other")}, at("a/sub"));
        QTRY_COMPARE_WITH_TIMEOUT(queue.task(move)->state, TransferState::Done, kWaitMs);
        QVERIFY(queue.task(move)->failures.isEmpty());
        QVERIFY(disks.isCloudOnly(at("a/sub/new")));
        QCOMPARE(cloud->requests.load(), before);
#else
        QSKIP("The Cloud Files API is a part of Windows.");
#endif
    }

private:
    QString at(const char *path) const { return m_root + QLatin1Char('/') + QLatin1String(path); }

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_root;
    std::shared_ptr<FakeFileSystem> m_fs;
    std::unique_ptr<TransferQueue> m_queue;
};

QTEST_GUILESS_MAIN(TestCloudFiles)
#include "tst_cloud_files.moc"
