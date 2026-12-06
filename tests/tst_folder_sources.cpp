#include <QFile>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/folders/local_folder_source.h"
#include "test_support.h"

using namespace duo::core;

namespace {

bool writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(content) == content.size();
}

const FolderItem *findItem(const QList<FolderItem> &items, const QString &name)
{
    for (const FolderItem &item : items) {
        if (item.name == name)
            return &item;
    }
    return nullptr;
}

FolderReadResult waitForResult(QFuture<FolderReadResult> future)
{
    future.waitForFinished();
    return future.result();
}

// A source kind the pane knows nothing about: items held in memory.
class FakeCollectionSource final : public FolderSource
{
public:
    explicit FakeCollectionSource(Target target) : m_target(std::move(target)) {}

    const Target &target() const override { return m_target; }
    FolderCapabilities capabilities() const override { return FolderCapability::Rename; }

    QFuture<FolderReadResult> read() override
    {
        FolderItem item;
        item.name = QStringLiteral("from-fake-source.txt");
        item.size = 7;
        return QtFuture::makeReadyValueFuture(FolderReadResult::items({item}));
    }
    QFuture<FolderReadResult> refresh() override { return read(); }

private:
    Target m_target;
};

class FakeCollectionProvider final : public FolderSourceProvider
{
public:
    bool canOpen(const Target &target) const override
    {
        return target.kind() == TargetKind::Collection;
    }
    std::unique_ptr<FolderSource> open(const Target &target) const override
    {
        return std::make_unique<FakeCollectionSource>(target);
    }
};

} // namespace

class TestFolderSources : public QObject
{
    Q_OBJECT

private slots:
    void listsFilesAndSubfolders()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(writeFile(dir.filePath(QStringLiteral("a.txt")), "hello"));
        QVERIFY(writeFile(dir.filePath(QStringLiteral("Звіт.md")), ""));
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("sub")));
        QVERIFY(writeFile(dir.filePath(QStringLiteral("sub/inner.txt")), "x")); // not listed: one level only

        LocalFolderSource source(FolderTarget{dir.path()});
        QCOMPARE(int(source.target().kind()), int(TargetKind::Folder));
        QVERIFY(source.capabilities().testFlag(FolderCapability::Create));

        const FolderReadResult result = waitForResult(source.read());
        QVERIFY(result.isAvailable());
        QCOMPARE(result.itemList().size(), 3);

        const FolderItem *a = findItem(result.itemList(), QStringLiteral("a.txt"));
        QVERIFY(a);
        QVERIFY(!a->isFolder);
        QCOMPARE(a->size, std::optional<qint64>(5));
        QVERIFY(a->lastModifiedUtc.isValid());
        QCOMPARE(a->lastModifiedUtc.timeSpec(), Qt::UTC);
        // The columns of task 011, read with the listing.
        QVERIFY(a->lastAccessUtc.isValid());
        QCOMPARE(a->lastAccessUtc.timeSpec(), Qt::UTC);
        if (a->createdUtc.isValid()) // Linux: only where the file system keeps a birth time
            QCOMPARE(a->createdUtc.timeSpec(), Qt::UTC);
        else
            QVERIFY(duo::tests::isLinux());
        if (duo::tests::isWindows()) {
            QCOMPARE(a->attributes.kind, ItemAttributes::Kind::Windows);
            QVERIFY(!(a->attributes.bits & ItemAttributes::ReadOnly));
        } else {
            QCOMPARE(a->attributes.kind, ItemAttributes::Kind::Unix);
            QVERIFY(a->attributes.bits & 0400); // the owner can read the file just written
            QVERIFY(a->attributes.bits & 0200);
            QVERIFY(a->attributes.bits <= 0777);
        }

        const FolderItem *sub = findItem(result.itemList(), QStringLiteral("sub"));
        QVERIFY(sub);
        QVERIFY(sub->isFolder);
        QVERIFY(!sub->size.has_value());

        QVERIFY(findItem(result.itemList(), QStringLiteral("Звіт.md")));
    }

    void emptyFolderIsAvailableWithNoItems()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const FolderReadResult result = waitForResult(LocalFolderSource(FolderTarget{dir.path()}).read());
        QVERIFY(result.isAvailable());
        QVERIFY(result.itemList().isEmpty());
    }

    void refreshSeesChanges()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LocalFolderSource source(FolderTarget{dir.path()});
        QCOMPARE(waitForResult(source.read()).itemList().size(), 0);

        QVERIFY(writeFile(dir.filePath(QStringLiteral("new.txt")), "1"));
        const FolderReadResult refreshed = waitForResult(source.refresh());
        QCOMPARE(refreshed.itemList().size(), 1);
        QCOMPARE(refreshed.itemList().first().name, QStringLiteral("new.txt"));
    }

    void missingFolderIsAnUnavailableResult()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LocalFolderSource source(FolderTarget{dir.filePath(QStringLiteral("does-not-exist"))});
        const FolderReadResult result = waitForResult(source.read());
        QVERIFY(!result.isAvailable());
        QCOMPARE(result.reason(), std::optional(UnavailableReason::NotFound));
        QVERIFY(result.itemList().isEmpty());
    }

    void readDoesNotBlockTheCaller()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QThreadPool pool;
        QSemaphore started;
        QSemaphore release;
        std::atomic<bool> ranOnCallerThread{false};
        const Qt::HANDLE callerThread = QThread::currentThreadId();
        for (int i = 0; i < LocalFolderSource::kBatchSize; ++i)
            QVERIFY(writeFile(dir.filePath(QStringLiteral("f%1").arg(i)), ""));

        LocalFolderSource source(FolderTarget{dir.path()}, &pool);
        source.setBatchObserver([&](qsizetype) {
            ranOnCallerThread = QThread::currentThreadId() == callerThread;
            started.release();
            release.acquire();
        });

        QFuture<FolderReadResult> future = source.read();
        // read() returned while the worker is held inside the listing.
        QVERIFY(started.tryAcquire(1, 10000));
        QVERIFY(!future.isFinished());
        release.release();
        future.waitForFinished();
        QVERIFY(!ranOnCallerThread);
        QCOMPARE(future.result().itemList().size(), LocalFolderSource::kBatchSize);
    }

    void cancelStopsALargeListingInTheMiddle()
    {
        constexpr int kFiles = 20000;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        for (int i = 0; i < kFiles; ++i)
            QVERIFY(writeFile(dir.filePath(QStringLiteral("file-%1.txt").arg(i, 5, 10, QLatin1Char('0'))), ""));

        QThreadPool pool;
        QSemaphore firstBatch;
        QSemaphore cancelled;
        std::atomic<qsizetype> lastSeen{0};
        std::atomic<int> batches{0};

        LocalFolderSource source(FolderTarget{dir.path()}, &pool);
        source.setBatchObserver([&](qsizetype soFar) {
            lastSeen = soFar;
            if (++batches == 1) {
                // Hold the worker after the first batch until the test has canceled.
                firstBatch.release();
                cancelled.acquire();
            }
        });

        QFuture<FolderReadResult> future = source.read();
        QVERIFY(firstBatch.tryAcquire(1, 30000));
        future.cancel();
        cancelled.release();
        future.waitForFinished();

        QVERIFY(future.isCanceled());
        QCOMPARE(future.resultCount(), 0);
        // The worker stopped at the first check after cancel: one batch, far from all 20 000.
        QCOMPARE(batches.load(), 1);
        QCOMPARE(lastSeen.load(), qsizetype(LocalFolderSource::kBatchSize));

        // The same source still reads the whole folder afterwards.
        source.setBatchObserver({});
        QCOMPARE(waitForResult(source.read()).itemList().size(), kFiles);
    }

    void registryOpensLocalFolders()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const FolderSourceRegistry registry = FolderSourceRegistry::withBuiltInProviders();

        auto source = registry.open(FolderTarget{dir.path()});
        QVERIFY(source);
        QVERIFY(waitForResult(source->read()).isAvailable());

        QVERIFY(!registry.open(FileTarget{dir.path()}));
        QVERIFY(!registry.open(UrlTarget{QUrl(QStringLiteral("https://example.com"))}));
        QVERIFY(!registry.open(CollectionTarget{QUuid::createUuid()}));
    }

    void registryAcceptsANewSourceKind()
    {
        FolderSourceRegistry registry = FolderSourceRegistry::withBuiltInProviders();
        registry.add(std::make_unique<FakeCollectionProvider>());

        const QUuid id = QUuid::createUuid();
        auto source = registry.open(CollectionTarget{id});
        QVERIFY(source);
        QCOMPARE(source->target().as<CollectionTarget>()->id, id);
        QVERIFY(source->capabilities().testFlag(FolderCapability::Rename));
        QVERIFY(!source->capabilities().testFlag(FolderCapability::Delete));

        const FolderReadResult result = waitForResult(source->read());
        QCOMPARE(result.itemList().size(), 1);
        QCOMPARE(result.itemList().first().name, QStringLiteral("from-fake-source.txt"));
    }
};

QTEST_GUILESS_MAIN(TestFolderSources)
#include "tst_folder_sources.moc"
