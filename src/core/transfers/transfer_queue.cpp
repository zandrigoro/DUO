#include "duo/core/transfers/transfer_queue.h"

#include "duo/core/transfers/transfer_names.h"
#include "transfer_worker.h"

#include <QDir>
#include <QFileInfo>

#include "duo/core/platform/path_case.h"

#include <algorithm>
#include <thread>

namespace duo::core {

bool isActiveTransferState(TransferState state)
{
    return state == TransferState::Queued || state == TransferState::Running
           || state == TransferState::Paused || state == TransferState::DecisionNeeded;
}

bool isFinishedTransferState(TransferState state)
{
    return !isActiveTransferState(state);
}

QList<ConflictChoice> allowedConflictChoices(ConflictKind kind)
{
    switch (kind) {
    case ConflictKind::FileOnFile:
        return {ConflictChoice::Skip, ConflictChoice::Replace, ConflictChoice::ReplaceIfNewer,
                ConflictChoice::KeepBoth, ConflictChoice::OtherName};
    case ConflictKind::FolderOnFolder:
        return {ConflictChoice::Skip, ConflictChoice::Merge, ConflictChoice::KeepBoth,
                ConflictChoice::OtherName};
    case ConflictKind::FileAndFolder:
        return {ConflictChoice::Skip, ConflictChoice::KeepBoth, ConflictChoice::OtherName};
    }
    return {};
}

bool isConflictChoiceAllowed(ConflictKind kind, ConflictChoice choice)
{
    return allowedConflictChoices(kind).contains(choice);
}

bool isSameFilesRuleAllowed(ConflictChoice choice)
{
    return choice == ConflictChoice::Skip || choice == ConflictChoice::Replace
           || choice == ConflictChoice::ReplaceIfNewer || choice == ConflictChoice::KeepBoth;
}

namespace transfers_detail {

struct TransferTask
{
    TransferTaskInfo info;
    std::shared_ptr<TransferShared> shared; // while a worker runs or ran
    std::thread thread;
    // Speed and time left.
    QElapsedTimer clock;
    qint64 lastBytes = 0;
    qint64 runningMs = 0;
};

} // namespace transfers_detail

using transfers_detail::TransferShared;
using transfers_detail::TransferTask;
using transfers_detail::TransferWorker;

namespace {

// Copies what the worker reported into the task's info. True when something changed.
bool pull(TransferTask &task)
{
    if (!task.shared)
        return false;
    const std::lock_guard lock(task.shared->mutex);
    TransferShared &shared = *task.shared;
    if (!shared.dirty)
        return false;
    shared.dirty = false;
    TransferTaskInfo &info = task.info;
    info.state = shared.state;
    info.counting = shared.counting;
    info.countsObjects = shared.countsObjects;
    info.totalFiles = shared.totalFiles;
    info.totalBytes = shared.totalBytes;
    info.doneFiles = shared.doneFiles;
    info.doneBytes = shared.doneBytes;
    info.copiedFiles = shared.copiedFiles;
    info.currentFile = shared.currentFile;
    info.failures = shared.failures;
    info.conflict = shared.conflict;
    info.problem = shared.problem;
    info.publishedNames = shared.publishedNames;
    return true;
}

QString cleanAbsolute(const QString &path)
{
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

// One path is the other or inside it.
bool nested(const QString &a, const QString &b)
{
    QString x = cleanAbsolute(a);
    QString y = cleanAbsolute(b);
    const Qt::CaseSensitivity cs = platform::defaultPathCaseSensitivity(y);
    if (QString::compare(x, y, cs) == 0)
        return true;
    if (!x.endsWith(QLatin1Char('/')))
        x += QLatin1Char('/');
    if (!y.endsWith(QLatin1Char('/')))
        y += QLatin1Char('/');
    return x.startsWith(y, cs) || y.startsWith(x, cs);
}

bool samePaths(const QString &a, const QString &b)
{
    return QString::compare(cleanAbsolute(a), cleanAbsolute(b),
                            platform::defaultPathCaseSensitivity(b))
           == 0;
}

bool isFinished(const TransferShared &shared)
{
    return shared.finished;
}

void resetForRun(TransferTask &task, QList<TransferItem> items)
{
    TransferTaskInfo &info = task.info;
    info.items = std::move(items);
    info.singleFolder = false;
    if (info.items.size() == 1) {
        const QFileInfo only(info.items.first().source);
        info.singleFolder = only.isDir() && !only.isShortcut() && !only.isSymbolicLink()
                            && !only.isJunction();
    }
    info.state = TransferState::Queued;
    info.counting = true;
    info.countsObjects = false;
    info.totalFiles = info.totalBytes = info.doneFiles = info.doneBytes = info.copiedFiles = 0;
    info.bytesPerSecond = 0;
    info.secondsLeft.reset();
    info.currentFile.clear();
    info.failures.clear();
    info.conflict.reset();
    info.problem.reset();
    info.publishedNames.clear();
    task.shared.reset();
    task.lastBytes = 0;
    task.runningMs = 0;
}

} // namespace

TransferQueue::TransferQueue(QObject *parent)
    : TransferQueue(std::make_shared<platform::LocalTransferFileSystem>(), parent)
{
}

TransferQueue::TransferQueue(std::shared_ptr<platform::TransferFileSystem> fs, QObject *parent)
    : QObject(parent)
    , m_fs(std::move(fs))
{
    m_timer.setInterval(kNotifyMs);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &TransferQueue::tick);
}

TransferQueue::~TransferQueue()
{
    cancelAllAndWait();
}

quint64 TransferQueue::add(TransferKind kind, const QStringList &sources,
                           const QString &targetFolder)
{
    // The same task pressed again (F5 many times) is not added twice (020-fix-7).
    for (const auto &other : m_tasks) {
        const TransferTaskInfo &info = other->info;
        if (!isActiveTransferState(info.state) || info.kind != kind
            || !samePaths(info.targetFolder, targetFolder) || info.items.size() != sources.size())
            continue;
        const bool sameSources = std::all_of(sources.begin(), sources.end(), [&info](const QString &s) {
            return std::any_of(info.items.begin(), info.items.end(),
                               [&s](const TransferItem &item) { return samePaths(item.source, s); });
        });
        if (sameSources)
            return 0;
    }
    auto task = std::make_unique<TransferTask>();
    task->info.id = m_nextId++;
    task->info.kind = kind;
    task->info.targetFolder = targetFolder;
    QList<TransferItem> items;
    for (const QString &source : sources)
        items.append({source, targetFolder});
    resetForRun(*task, std::move(items));
    const quint64 id = task->info.id;
    m_tasks.push_back(std::move(task));
    m_dirty = true;
    startNext();
    ensureTicking();
    return id;
}

QList<TransferTaskInfo> TransferQueue::tasks() const
{
    QList<TransferTaskInfo> result;
    result.reserve(static_cast<qsizetype>(m_tasks.size()));
    for (const auto &task : m_tasks)
        result.append(task->info);
    return result;
}

std::optional<TransferTaskInfo> TransferQueue::task(quint64 id) const
{
    if (const TransferTask *task = find(id))
        return task->info;
    return std::nullopt;
}

bool TransferQueue::hasActiveTasks() const
{
    return activeTaskCount() > 0;
}

int TransferQueue::activeTaskCount() const
{
    return static_cast<int>(std::count_if(m_tasks.begin(), m_tasks.end(), [](const auto &task) {
        return isActiveTransferState(task->info.state) || task->thread.joinable();
    }));
}

void TransferQueue::pause(quint64 id)
{
    TransferTask *task = find(id);
    if (!task || !task->shared || task->info.state != TransferState::Running)
        return;
    {
        const std::lock_guard lock(task->shared->mutex);
        task->shared->pauseRequested = true;
    }
    task->shared->wake.notify_all();
    ensureTicking();
}

void TransferQueue::resume(quint64 id)
{
    TransferTask *task = find(id);
    if (!task || !task->shared)
        return;
    {
        const std::lock_guard lock(task->shared->mutex);
        task->shared->pauseRequested = false;
    }
    task->shared->wake.notify_all();
    ensureTicking();
}

void TransferQueue::cancel(quint64 id)
{
    TransferTask *task = find(id);
    if (!task)
        return;
    switch (task->info.state) {
    case TransferState::Queued:
        if (task->shared)
            break; // just started: the worker stops at once
        task->info.state = TransferState::Cancelled;
        m_finishedToAnnounce.append(id);
        m_dirty = true;
        ensureTicking();
        return;
    case TransferState::Failed:
        if (task->thread.joinable())
            return;
        m_tasks.erase(std::find_if(m_tasks.begin(), m_tasks.end(),
                                   [task](const auto &t) { return t.get() == task; }));
        m_dirty = true;
        ensureTicking();
        return;
    case TransferState::Done:
    case TransferState::Cancelled:
        return;
    case TransferState::Running:
    case TransferState::Paused:
    case TransferState::DecisionNeeded:
        break;
    }
    if (!task->shared)
        return;
    {
        const std::lock_guard lock(task->shared->mutex);
        task->shared->cancelRequested = true;
    }
    task->shared->wake.notify_all();
    ensureTicking();
}

void TransferQueue::cancelAll()
{
    QList<quint64> ids;
    for (const auto &task : m_tasks) {
        if (isActiveTransferState(task->info.state))
            ids.append(task->info.id);
    }
    for (const quint64 id : std::as_const(ids))
        cancel(id);
}

void TransferQueue::cancelAllAndWait()
{
    cancelAll();
    for (const auto &task : m_tasks) {
        if (task->thread.joinable()) {
            task->thread.join();
            pull(*task);
            if (task->info.state == TransferState::Queued) // started before the cancel
                task->info.state = TransferState::Cancelled;
        }
    }
    m_dirty = true;
}

void TransferQueue::moveUp(quint64 id)
{
    const auto it = std::find_if(m_tasks.begin(), m_tasks.end(),
                                 [id](const auto &task) { return task->info.id == id; });
    if (it == m_tasks.end() || (*it)->info.state != TransferState::Queued || (*it)->shared)
        return;
    for (auto before = it; before != m_tasks.begin();) {
        --before;
        if ((*before)->info.state == TransferState::Queued && !(*before)->shared) {
            std::iter_swap(before, it);
            m_dirty = true;
            ensureTicking();
            return;
        }
    }
}

void TransferQueue::retryFailed(quint64 id)
{
    TransferTask *task = find(id);
    if (!task || task->thread.joinable() || task->info.failures.isEmpty()
        || (task->info.state != TransferState::Done && task->info.state != TransferState::Cancelled))
        return;
    QList<TransferItem> items;
    for (const TransferFailure &failure : std::as_const(task->info.failures)) {
        if (!items.contains(failure.item))
            items.append(failure.item);
    }
    resetForRun(*task, std::move(items));
    m_dirty = true;
    startNext();
    ensureTicking();
}

void TransferQueue::retry(quint64 id)
{
    TransferTask *task = find(id);
    if (!task || task->thread.joinable() || task->info.state != TransferState::Failed)
        return;
    resetForRun(*task, task->info.items);
    m_dirty = true;
    startNext();
    ensureTicking();
}

void TransferQueue::remove(quint64 id)
{
    const auto it = std::find_if(m_tasks.begin(), m_tasks.end(),
                                 [id](const auto &task) { return task->info.id == id; });
    if (it == m_tasks.end() || !isFinishedTransferState((*it)->info.state) || (*it)->thread.joinable())
        return;
    m_tasks.erase(it);
    m_dirty = true;
    ensureTicking();
}

void TransferQueue::clearFinished()
{
    const auto end = std::remove_if(m_tasks.begin(), m_tasks.end(), [](const auto &task) {
        return isFinishedTransferState(task->info.state) && !task->thread.joinable();
    });
    if (end == m_tasks.end())
        return;
    m_tasks.erase(end, m_tasks.end());
    m_dirty = true;
    ensureTicking();
}

bool TransferQueue::answer(quint64 id, const ConflictAnswer &answer)
{
    TransferTask *task = find(id);
    if (!task || !task->shared)
        return false;
    {
        const std::lock_guard lock(task->shared->mutex);
        TransferShared &shared = *task->shared;
        if (shared.state != TransferState::DecisionNeeded || !shared.conflict
            || shared.answer.has_value())
            return false;
        if (!isConflictChoiceAllowed(shared.conflict->kind, answer.choice))
            return false;
        if (answer.sameFiles
            && (answer.choice != ConflictChoice::Merge || !isSameFilesRuleAllowed(*answer.sameFiles)))
            return false;
        if (answer.choice == ConflictChoice::OtherName
            && checkNewName(QFileInfo(shared.conflict->targetPath).absolutePath(),
                            answer.otherName)
                   != NameProblem::None)
            return false;
        shared.answer = answer;
    }
    task->shared->wake.notify_all();
    ensureTicking();
    return true;
}

void TransferQueue::ensureTicking()
{
    if (!m_timer.isActive())
        m_timer.start();
}

void TransferQueue::start(TransferTask &task)
{
    task.shared = std::make_shared<TransferShared>();
    task.info.state = TransferState::Running;
    task.clock.start();
    task.thread = std::thread([shared = task.shared, fs = m_fs, kind = task.info.kind,
                               items = task.info.items] {
        TransferWorker(shared, fs, kind, items).run();
    });
    m_dirty = true;
}

bool TransferQueue::overlaps(const TransferTask &task, const TransferTask &other)
{
    if (nested(task.info.targetFolder, other.info.targetFolder))
        return true;
    for (const TransferItem &item : task.info.items) {
        if (nested(item.source, other.info.targetFolder))
            return true;
    }
    for (const TransferItem &item : other.info.items) {
        if (nested(item.source, task.info.targetFolder))
            return true;
    }
    return false;
}

void TransferQueue::startNext()
{
    for (const auto &task : m_tasks) {
        if (task->info.state == TransferState::Running)
            return;
    }
    for (const auto &task : m_tasks) {
        if (task->info.state != TransferState::Queued || task->shared)
            continue;
        // Waits while a started task works in the same folders (paused or waiting too).
        const bool blocked = std::any_of(m_tasks.begin(), m_tasks.end(), [&task](const auto &other) {
            return other != task && other->thread.joinable() && overlaps(*task, *other);
        });
        if (blocked)
            continue;
        start(*task);
        return;
    }
}

void TransferQueue::join(TransferTask &task)
{
    if (task.thread.joinable())
        task.thread.join();
}

void TransferQueue::tick()
{
    bool changedNow = false;
    for (const auto &taskPointer : m_tasks) {
        TransferTask &task = *taskPointer;
        if (!task.thread.joinable())
            continue;
        if (pull(task))
            changedNow = true;
        bool finished = false;
        {
            const std::lock_guard lock(task.shared->mutex);
            finished = isFinished(*task.shared);
        }
        if (finished) {
            join(task);
            pull(task);
            task.info.bytesPerSecond = 0;
            task.info.secondsLeft.reset();
            m_finishedToAnnounce.append(task.info.id);
            changedNow = true;
            continue;
        }

        // Speed: smoothed over about a second and a half of running.
        const qint64 elapsed = std::max<qint64>(task.clock.restart(), 1);
        if (task.info.state == TransferState::Running && !task.info.counting) {
            task.runningMs += elapsed;
            const double now = static_cast<double>(task.info.doneBytes - task.lastBytes) * 1000.0
                               / static_cast<double>(elapsed);
            const double weight = std::min(1.0, static_cast<double>(elapsed) / 1500.0);
            const double speed = task.info.bytesPerSecond <= 0
                                     ? now
                                     : task.info.bytesPerSecond
                                           + (now - task.info.bytesPerSecond) * weight;
            if (speed != task.info.bytesPerSecond)
                changedNow = true;
            task.info.bytesPerSecond = speed;
            if (task.runningMs >= kTimeLeftAfterMs && speed > 0) {
                task.info.secondsLeft = static_cast<qint64>(
                    static_cast<double>(std::max<qint64>(task.info.totalBytes - task.info.doneBytes, 0))
                    / speed);
            }
        }
        task.lastBytes = task.info.doneBytes;
    }

    startNext();
    trimFinished();
    if (changedNow)
        m_dirty = true;

    const bool workersAlive = std::any_of(m_tasks.begin(), m_tasks.end(), [](const auto &task) {
        return task->thread.joinable();
    });
    if (m_dirty && (!m_sinceNotify.isValid() || m_sinceNotify.elapsed() >= kNotifyMs)) {
        m_dirty = false;
        m_sinceNotify.start();
        ++m_notifications;
        const QList<quint64> finished = std::exchange(m_finishedToAnnounce, {});
        emit changed();
        for (const quint64 id : finished)
            emit taskFinished(id);
    }
    if (!workersAlive && !m_dirty)
        m_timer.stop();
}

void TransferQueue::trimFinished()
{
    qsizetype finished = std::count_if(m_tasks.begin(), m_tasks.end(), [](const auto &task) {
        return isFinishedTransferState(task->info.state) && !task->thread.joinable();
    });
    for (auto it = m_tasks.begin(); finished > kKeptFinished && it != m_tasks.end();) {
        if (isFinishedTransferState((*it)->info.state) && !(*it)->thread.joinable()) {
            it = m_tasks.erase(it);
            --finished;
            m_dirty = true;
        } else {
            ++it;
        }
    }
}

TransferTask *TransferQueue::find(quint64 id)
{
    for (const auto &task : m_tasks) {
        if (task->info.id == id)
            return task.get();
    }
    return nullptr;
}

const TransferTask *TransferQueue::find(quint64 id) const
{
    for (const auto &task : m_tasks) {
        if (task->info.id == id)
            return task.get();
    }
    return nullptr;
}

} // namespace duo::core
