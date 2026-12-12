#include "duo/core/search/subfolder_search.h"

#include "duo/core/platform/directory_lister.h"

#include <QMutex>
#include <QMutexLocker>
#include <QThreadPool>
#include <QWaitCondition>

#include <atomic>
#include <deque>
#include <utility>

namespace duo::core {

namespace {

// Entries read between two looks at the stop flag: small, so a stop is quick even inside a
// folder of 100,000 entries.
constexpr int kStopCheckEntries = 64;

} // namespace

// What one walk shares between its worker and the window thread.
struct SubfolderSearch::Run
{
    QString root;
    NameMatcher matcher;
    bool showHidden = false;
    DeviceId deviceId;

    std::atomic<bool> stopped{false};
    std::atomic<qint64> folders{0};
    std::atomic<qint64> found{0};
    std::atomic<qint64> unreadable{0};

    mutable QMutex lock;
    QList<FolderItem> waiting; // found, not taken yet
    bool done = false;         // the worker has ended (stopped or finished)
    mutable QWaitCondition ended;

    void walk();
};

void SubfolderSearch::Run::walk()
{
    struct Pending
    {
        QString path;     // absolute
        QString relative; // to the root, "/" between parts; empty for the root
    };
    std::deque<Pending> queue;
    queue.push_back({root, {}});
    // Folders on another device than the root are not walked into (mount points).
    const std::optional<quint64> rootDevice = deviceId ? deviceId(root) : std::nullopt;
    QList<FolderItem> items;
    while (!queue.empty() && !stopped.load(std::memory_order_relaxed)) {
        Pending folder = std::move(queue.front());
        queue.pop_front();
        items.clear();
        const platform::ListOutcome outcome =
            platform::listDirectory(folder.path, items, kStopCheckEntries,
                                    [this](qsizetype) { return stopped.load(std::memory_order_relaxed); });
        if (outcome == platform::ListOutcome::Stopped)
            break;
        if (outcome != platform::ListOutcome::Done) {
            ++unreadable;
            continue;
        }
        ++folders;
        const QString base = folder.path.endsWith(QLatin1Char('/')) || folder.path.endsWith(QLatin1Char('\\'))
                                 ? folder.path
                                 : folder.path + QLatin1Char('/');
        QList<FolderItem> matched;
        for (FolderItem &item : items) {
            if (item.isHidden && !showHidden)
                continue;
            if (item.isFolder && !item.isSymbolicLink) {
                const QString path = base + item.name;
                if (!rootDevice || deviceId(path) == rootDevice) {
                    queue.push_back({path, folder.relative.isEmpty() ? item.name
                                                                     : folder.relative + QLatin1Char('/') + item.name});
                }
            }
            if (matcher.matches(item.name)) {
                item.folder = folder.relative;
                matched.append(std::move(item));
            }
        }
        if (!matched.isEmpty()) {
            found += matched.size();
            const QMutexLocker locker(&lock);
            waiting.append(std::move(matched));
        }
    }
    const QMutexLocker locker(&lock);
    done = true;
    ended.wakeAll();
}

SubfolderSearch::SubfolderSearch(QObject *parent)
    : QObject(parent)
{
    m_timer.setInterval(kBatchMs);
    connect(&m_timer, &QTimer::timeout, this, &SubfolderSearch::poll);
    m_deviceId = [](const QString &path) { return platform::folderDeviceId(path); };
}

SubfolderSearch::~SubfolderSearch()
{
    if (m_run)
        m_run->stopped = true;
}

void SubfolderSearch::start(const QString &root, const NameMatcher &matcher, bool showHidden)
{
    stop();
    auto run = std::make_shared<Run>();
    run->root = root;
    run->matcher = matcher;
    run->showHidden = showHidden;
    run->deviceId = m_deviceId;
    m_run = run;
    m_running = true;
    QThreadPool::globalInstance()->start([run] { run->walk(); });
    m_timer.start();
}

void SubfolderSearch::stop()
{
    m_timer.stop();
    if (m_run)
        m_run->stopped = true;
    m_running = false;
}

qint64 SubfolderSearch::foldersRead() const
{
    return m_run ? m_run->folders.load() : 0;
}

qint64 SubfolderSearch::foundCount() const
{
    return m_run ? m_run->found.load() : 0;
}

qint64 SubfolderSearch::unreadable() const
{
    return m_run ? m_run->unreadable.load() : 0;
}

QList<FolderItem> SubfolderSearch::takeFound()
{
    if (!m_run)
        return {};
    const QMutexLocker locker(&m_run->lock);
    return std::exchange(m_run->waiting, {});
}

bool SubfolderSearch::waitForWorker(int ms) const
{
    if (!m_run)
        return true;
    const QMutexLocker locker(&m_run->lock);
    if (m_run->done)
        return true;
    return m_run->ended.wait(&m_run->lock, QDeadlineTimer(ms)) || m_run->done;
}

void SubfolderSearch::poll()
{
    if (!m_run || !m_running)
        return;
    const std::shared_ptr<Run> run = m_run; // a slot of found() may start another walk
    bool any = false;
    bool done = false;
    {
        const QMutexLocker locker(&m_run->lock);
        any = !m_run->waiting.isEmpty();
        done = m_run->done;
    }
    if (done) {
        m_timer.stop();
        m_running = false;
    }
    if (any)
        emit found();
    if (done && m_run == run)
        emit finished();
}

} // namespace duo::core
