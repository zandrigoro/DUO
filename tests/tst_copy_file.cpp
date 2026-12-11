// Task 029: how one file is copied on the disks of this system: the data, the progress, Cancel, the
// holes (Linux) and what macOS keeps beside the data.

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <memory>

#include "duo/core/transfers/transfer_queue.h"
#include "test_support.h"

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef Q_OS_MACOS
#include <sys/xattr.h>
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#endif

using namespace duo::core;
using namespace duo::tests;
using platform::CopyResult;
using platform::CopyStatus;
using platform::LocalTransferFileSystem;

namespace {

constexpr qint64 kMiB = 1024 * 1024;

QByteArray pattern(qint64 size)
{
    QByteArray data(size, Qt::Uninitialized);
    for (qint64 i = 0; i < size; ++i)
        data[i] = static_cast<char>('a' + i % 23);
    return data;
}

bool writeFile(const QString &path, const QByteArray &data)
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

#ifdef Q_OS_LINUX
qint64 allocated(const QString &path)
{
    struct stat info{};
    return ::stat(QFile::encodeName(path).constData(), &info) == 0 ? qint64(info.st_blocks) * 512 : -1;
}
#endif

#ifdef Q_OS_MACOS
constexpr int kWaitMs = 30000;
constexpr const char *kTags = "com.apple.metadata:_kMDItemUserTags";
constexpr const char *kQuarantine = "com.apple.quarantine";

bool setAttribute(const QString &path, const char *name, const QByteArray &value)
{
    return ::setxattr(QFile::encodeName(path).constData(), name, value.constData(), size_t(value.size()), 0, 0) == 0;
}

QByteArray attribute(const QString &path, const char *name)
{
    QByteArray value(4096, '\0');
    const ssize_t size =
        ::getxattr(QFile::encodeName(path).constData(), name, value.data(), size_t(value.size()), 0, 0);
    return size < 0 ? QByteArray("(none)") : value.left(size);
}
#endif

} // namespace

class TestCopyFile : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        QVERIFY(QDir().mkpath(at("a")) && QDir().mkpath(at("b")));
    }

    void everythingArrives_data()
    {
        QTest::addColumn<qint64>("size");
        QTest::addColumn<bool>("shareData");
        for (const bool share : {true, false}) {
            for (const qint64 size : {qint64(0), qint64(1), qint64(4096), 3 * kMiB + 5})
                QTest::addRow("%lld bytes%s", size, share ? ", shared where the disk can" : "") << size << share;
        }
    }
    void everythingArrives()
    {
        QFETCH(qint64, size);
        QFETCH(bool, shareData);
        const QByteArray data = pattern(size);
        QVERIFY(writeFile(at("a/file"), data));
        const QDateTime time(QDate(2021, 3, 4), QTime(5, 6, 7), QTimeZone::UTC);
        {
            QFile file(at("a/file"));
            QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(time, QFileDevice::FileModificationTime));
        }
        QVERIFY(QFile::setPermissions(at("a/file"), QFile::ReadOwner));
        LocalTransferFileSystem disks(LocalTransferFileSystem::kDefaultBlockBytes, shareData);
        qint64 reported = 0;
        const CopyResult result = disks.copyFile(at("a/file"), at("b/file"), [&reported](qint64 bytes) {
            reported += bytes;
            return true;
        });
        QVERIFY2(result.status == CopyStatus::Copied, qPrintable(result.detail));
        QCOMPARE(result.bytes, size);
        QCOMPARE(result.sourceBytes, size);
        QCOMPARE(reported, size);
        QCOMPARE(readFile(at("b/file")), data);
        QCOMPARE(QFileInfo(at("b/file")).lastModified(QTimeZone::UTC), time);
        QCOMPARE(QFileInfo(at("b/file")).permissions(), QFileInfo(at("a/file")).permissions());

        // Never over another file.
        QVERIFY(disks.copyFile(at("a/file"), at("b/file"), {}).status == CopyStatus::WriteFailed);
        QVERIFY(disks.copyFile(at("a/none"), at("b/other"), {}).status == CopyStatus::ReadFailed);
        QCOMPARE(readFile(at("b/file")), data);
        for (const char *path : {"a/file", "b/file"})
            QFile::setPermissions(at(path), QFile::ReadOwner | QFile::WriteOwner);
    }

    void cancelBetweenBlocks()
    {
        QVERIFY(writeFile(at("a/file"), pattern(16 * kMiB)));
        LocalTransferFileSystem disks(LocalTransferFileSystem::kDefaultBlockBytes, false);
        qint64 reported = 0;
        int blocks = 0;
        const CopyResult result = disks.copyFile(at("a/file"), at("b/file"), [&](qint64 bytes) {
            reported += bytes;
            return ++blocks < 3;
        });
        qInfo("stopped in block %d, after %lld bytes", blocks, reported);
        QVERIFY(result.status == CopyStatus::Cancelled);
        QCOMPARE(blocks, 3);
        QVERIFY(reported > 0 && reported < 16 * kMiB);
    }

    void holesStay_data()
    {
        QTest::addColumn<bool>("shareData");
        QTest::newRow("shared where the disk can") << true;
        QTest::newRow("never shared") << false;
    }
    void holesStay()
    {
#ifdef Q_OS_LINUX
        QFETCH(bool, shareData);
        constexpr qint64 kSize = 64 * kMiB;
        {
            QFile file(at("a/file")); // a hole, data, a hole, data, a hole
            QVERIFY(file.open(QIODevice::WriteOnly) && file.resize(kSize));
            for (const qint64 place : {8 * kMiB, 32 * kMiB})
                QVERIFY(file.seek(place) && file.write(pattern(kMiB)) == kMiB);
        }
        ::sync(); // some file systems give the blocks only then
        const qint64 source = allocated(at("a/file"));
        if (source > kSize / 2)
            QSKIP("The disk of the temporary folder keeps no holes.");
        LocalTransferFileSystem disks(LocalTransferFileSystem::kDefaultBlockBytes, shareData);
        qint64 reported = 0;
        const CopyResult result = disks.copyFile(at("a/file"), at("b/file"), [&reported](qint64 bytes) {
            reported += bytes;
            return true;
        });
        QVERIFY2(result.status == CopyStatus::Copied, qPrintable(result.detail));
        ::sync();
        const qint64 copy = allocated(at("b/file"));
        qInfo("%lld bytes; on the disk: the source %lld, the copy %lld", kSize, source, copy);
        QCOMPARE(result.bytes, kSize);
        QCOMPARE(reported, kSize);
        QVERIFY(copy <= source + 256 * 1024);
        QVERIFY(readFile(at("b/file")) == readFile(at("a/file")));
#else
        QSKIP("Only the Linux copy handles the holes itself.");
#endif
    }

    // The copy is not what the source was: the queue sees it by the sizes.
    void sourceGrowsMeanwhile()
    {
#ifdef Q_OS_LINUX
        QVERIFY(writeFile(at("a/file"), pattern(3 * kMiB)));
        LocalTransferFileSystem disks(LocalTransferFileSystem::kDefaultBlockBytes, false);
        const CopyResult result = disks.copyFile(at("a/file"), at("b/file"), [this](qint64) {
            QFile file(at("a/file"));
            return file.open(QIODevice::Append) && file.write("more") == 4;
        });
        QVERIFY(result.status == CopyStatus::Copied);
        QVERIFY(result.bytes != result.sourceBytes);
        // A file that does not tell its size.
        const CopyResult proc = disks.copyFile(QStringLiteral("/proc/self/status"), at("b/status"), {});
        QVERIFY(proc.bytes != proc.sourceBytes);
#else
        QSKIP("It tests the block loop of the Linux copy.");
#endif
    }

    void macKeepsWhatIsBesideTheData_data() { holesStay_data(); }
    void macKeepsWhatIsBesideTheData()
    {
#ifdef Q_OS_MACOS
        QFETCH(bool, shareData);
        const QByteArray tags = QByteArrayLiteral("bplist00 Green 2");
        const QByteArray quarantine = QByteArrayLiteral("0081;65000000;DUO;");
        const QByteArray fork = pattern(1000);
        QVERIFY(writeFile(at("a/folder/file"), pattern(3 * kMiB)));
        QVERIFY(setAttribute(at("a/folder/file"), kTags, tags));
        QVERIFY(setAttribute(at("a/folder/file"), kQuarantine, quarantine));
        QVERIFY(setAttribute(at("a/folder/file"), XATTR_RESOURCEFORK_NAME, fork));
        QVERIFY(setAttribute(at("a/folder"), kTags, tags));
        TransferQueue queue(std::make_shared<LocalTransferFileSystem>(LocalTransferFileSystem::kDefaultBlockBytes,
                                                                      shareData));
        const quint64 id = queue.add(TransferKind::Copy, {at("a/folder")}, at("b"));
        QTRY_COMPARE_WITH_TIMEOUT(queue.task(id)->state, TransferState::Done, kWaitMs);
        QVERIFY(queue.task(id)->failures.isEmpty());
        QCOMPARE(attribute(at("b/folder/file"), kTags), tags);
        // The system may change the flags at its start, not the rest.
        QVERIFY2(attribute(at("b/folder/file"), kQuarantine).contains("DUO"),
                 attribute(at("b/folder/file"), kQuarantine).constData());
        QCOMPARE(attribute(at("b/folder/file"), XATTR_RESOURCEFORK_NAME), fork);
        QCOMPARE(attribute(at("b/folder"), kTags), tags);
        QCOMPARE(readFile(at("b/folder/file")), pattern(3 * kMiB));
#else
        QSKIP("Finder tags and resource forks are a part of macOS.");
#endif
    }

    // "Locked" in Finder: the unfinished copy must still get its name.
    void macCopiesALockedFile_data() { holesStay_data(); }
    void macCopiesALockedFile()
    {
#ifdef Q_OS_MACOS
        QFETCH(bool, shareData);
        QVERIFY(writeFile(at("a/file"), "locked"));
        const QByteArray path = QFile::encodeName(at("a/file"));
        QVERIFY(::chflags(path.constData(), UF_IMMUTABLE) == 0);
        TransferQueue queue(std::make_shared<LocalTransferFileSystem>(LocalTransferFileSystem::kDefaultBlockBytes,
                                                                      shareData));
        const quint64 id = queue.add(TransferKind::Copy, {at("a/file")}, at("b"));
        QTRY_VERIFY_WITH_TIMEOUT(!queue.hasActiveTasks(), kWaitMs);
        ::chflags(path.constData(), 0);
        QCOMPARE(queue.task(id)->state, TransferState::Done);
        QVERIFY(queue.task(id)->failures.isEmpty());
        QCOMPARE(QDir(at("b")).entryList(QDir::Files | QDir::Hidden), QStringList{QStringLiteral("file")});
        QCOMPARE(readFile(at("b/file")), QByteArray("locked"));
#else
        QSKIP("Finder's lock is a part of macOS.");
#endif
    }

    // A download carries a second stream beside its data (the "Zone.Identifier" Windows puts on files from the web,
    // and editors add more): the copy takes it along, yet only the data is the size the queue compares.
    void windowsStreamsBesideTheDataAreNotCounted()
    {
#ifdef Q_OS_WIN
        const QByteArray data = pattern(4096 + 7);
        QVERIFY(writeFile(at("a/file.avif"), data));
        const std::wstring stream = QDir::toNativeSeparators(at("a/file.avif:Zone.Identifier")).toStdWString();
        const HANDLE handle = CreateFileW(stream.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                          FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            QSKIP("The disk of the temporary folder keeps no second streams.");
        const QByteArray zone = QByteArray("[ZoneTransfer]\r\nZoneId=3\r\n").repeated(40);
        DWORD written = 0;
        const bool wrote = WriteFile(handle, zone.constData(), DWORD(zone.size()), &written, nullptr);
        CloseHandle(handle);
        QVERIFY(wrote && written == DWORD(zone.size()));

        LocalTransferFileSystem disks(LocalTransferFileSystem::kDefaultBlockBytes, false);
        qint64 reported = 0;
        const CopyResult result = disks.copyFile(at("a/file.avif"), at("b/file.avif"), [&reported](qint64 bytes) {
            reported += bytes;
            return true;
        });
        QVERIFY2(result.status == CopyStatus::Copied, qPrintable(result.detail));
        QCOMPARE(result.sourceBytes, data.size());
        QCOMPARE(result.bytes, data.size());
        QCOMPARE(reported, data.size());
        QCOMPARE(readFile(at("b/file.avif")), data);

        QVERIFY(QDir().mkpath(at("c")));
        TransferQueue queue(std::make_shared<LocalTransferFileSystem>(LocalTransferFileSystem::kDefaultBlockBytes,
                                                                      false));
        const quint64 id = queue.add(TransferKind::Copy, {at("a/file.avif")}, at("c"));
        QTRY_VERIFY_WITH_TIMEOUT(!queue.hasActiveTasks(), 30000);
        QCOMPARE(queue.task(id)->state, TransferState::Done);
        QVERIFY(queue.task(id)->failures.isEmpty());
        QCOMPARE(readFile(at("c/file.avif")), data);
#else
        QSKIP("Second streams of a file are a part of Windows.");
#endif
    }

private:
    QString at(const char *path) const { return m_dir->filePath(QLatin1String(path)); }

    std::unique_ptr<QTemporaryDir> m_dir;
};

QTEST_GUILESS_MAIN(TestCopyFile)
#include "tst_copy_file.moc"
