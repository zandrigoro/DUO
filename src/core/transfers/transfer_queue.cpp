#include "duo/core/transfers/transfer_queue.h"

#include "duo/core/transfers/transfer_names.h"
#include "delete_worker.h"
#include "transfer_files.h"
#include "transfer_worker.h"
#include "undo_worker.h"

#include <QDir>
#include <QFileInfo>
#include <QThreadPool>

#include "duo/core/platform/path_case.h"

#include <algorithm>
#include <thread>
#include <utility>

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

bool isRetryableFailure(const TransferFailure &failure)
{
    return failure.kind != TransferErrorKind::SourceMissing
           && failure.kind != TransferErrorKind::TooLargeForFat32
           && failure.kind != TransferErrorKind::NameNotAllowed
           && failure.kind != TransferErrorKind::TooLargeForTrash
           && failure.kind != TransferErrorKind::PathTooLongForTrash
           && failure.cause != platform::SystemErrorCause::BadName
           && failure.kind != TransferErrorKind::NoTrash;
}

bool TransferTaskInfo::hasFailed() const
{
    return state == TransferState::Failed || (isFinishedTransferState(state)
               && (!failures.isEmpty() || group(ResultGroup::IntoItself).objects() > 0));
}

bool TransferTaskInfo::canRetry() const
{
    if (state == TransferState::Failed)
        return problem && problem->kind == TransferProblem::Kind::NotEnoughSpace;
    return isFinishedTransferState(state) && !takesStep()
           && std::any_of(failures.begin(), failures.end(), isRetryableFailure);
}

namespace transfers_detail {

struct TransferTask
{
    TransferTaskInfo info;
    std::shared_ptr<TransferShared> shared; // while a worker runs or ran
    QList<TransferItem> toRetry; // when finished: the objects that failed, each once
    std::thread thread;
    // The folders of the sources and the target with links, junctions, alias drives and letter
    // case resolved, so the same folder under two paths is one folder here (020-fix-9).
    PathSet realSources;
    QString realTarget;
    // Speed and time left.
    QElapsedTimer clock;
    qint64 lastBytes = 0;
    qint64 runningMs = 0;
};

} // namespace transfers_detail

using transfers_detail::DeleteWorker;
using transfers_detail::TransferShared;
using transfers_detail::TransferTask;
using transfers_detail::TransferWorker;
using transfers_detail::UndoWorker;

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
    info.copiedFolders = shared.copiedFolders;
    info.alreadyThere = shared.alreadyThere;
    info.savedAsNumbered = shared.savedAsNumbered;
    info.keptExisting = shared.keptExisting;
    info.leftInSource = shared.leftInSource;
    info.sameObject = shared.sameObject;
    info.currentFile = shared.currentFile;
    info.downloadsFrom = shared.downloadsFrom;
    info.failures = shared.failures;
    info.question = shared.question;
    info.trashQuestion = shared.trashQuestion;
    info.problem = shared.problem;
    info.publishedNames = shared.publishedNames;
    info.totalObjects = shared.totalObjects;
    info.separateFolders = shared.separateFolders;
    info.numberedNames = shared.numberedNames;
    if (shared.finished) {
        info.journal = shared.journal;
        info.left = shared.left;
        task.toRetry = shared.toRetry;
    }
    if (!shared.counting) { // until then: what was chosen
        info.folderCount = shared.folderCount;
        info.fileCount = shared.fileCount;
        info.kindsKnown = true;
    }
    // The names behind "Подробиці" only once the task is over; until then the counts.
    for (size_t g = 0; g < info.groups.size(); ++g) {
        info.groups[g].files = shared.groups[g].files;
        info.groups[g].folders = shared.groups[g].folders;
        if (shared.finished)
            info.groups[g].paths = shared.groups[g].paths;
    }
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

// Works on its objects only; the folder they are in is not its target.
bool worksOnObjects(const TransferTask &task)
{
    return task.info.kind == TransferKind::Delete || task.info.takesStep();
}

bool isFinished(const TransferShared &shared)
{
    return shared.finished;
}

QList<TransferItem> itemsInto(const QStringList &sources, const QString &folder)
{
    QList<TransferItem> items;
    items.reserve(sources.size());
    for (const QString &source : sources)
        items.append({source, folder});
    return items;
}

// `folders`: how many of the items are folders, when it is known.
void resetForRun(TransferTask &task, QList<TransferItem> items, std::optional<qint64> folders = {})
{
    // Looked at here, on the window's thread; more of them would stop it (task 029).
    constexpr qsizetype kMostLookedAt = 100;

    TransferTaskInfo info;
    info.id = task.info.id;
    info.kind = task.info.kind;
    info.targetFolder = task.info.targetFolder;
    info.forGood = task.info.forGood;
    info.step = task.info.step;
    info.items = std::move(items);
    if (info.takesStep()) {
        info.folderCount = info.step.folders();
        info.fileCount = info.step.files();
    } else {
        info.kindsKnown = folders || info.items.size() <= kMostLookedAt;
        if (folders)
            info.folderCount = *folders;
        else if (info.kindsKnown)
            info.folderCount = std::count_if(info.items.cbegin(), info.items.cend(), [](const TransferItem &item) {
                return transfers_detail::isRealFolder(QFileInfo(item.source));
            });
        info.fileCount = info.items.size() - info.folderCount;
    }
    // The lists of the last run may be long: they are freed on another thread.
    if (task.shared) {
        auto last = std::make_shared<std::pair<TransferTaskInfo, std::shared_ptr<TransferShared>>>(
            std::move(task.info), std::move(task.shared));
        QThreadPool::globalInstance()->start([last = std::move(last)]() mutable { last.reset(); });
    }
    task.info = std::move(info);
    task.toRetry.clear();
    task.shared.reset();
    task.lastBytes = 0;
    task.runningMs = 0;
}

} // namespace

PaneTransfer paneTransfer(TransferKind kind, const QString &from, const QString &to, qsizetype count)
{
    if (from.isEmpty() || to.isEmpty())
        return PaneTransfer::NoTarget;
    if (!samePaths(from, to))
        return PaneTransfer::ToFolder;
    if (kind != TransferKind::Copy)
        return PaneTransfer::SameFolder;
    return count == 1 ? PaneTransfer::AskName : PaneTransfer::CopyBeside;
}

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

PathSet TransferQueue::realObjects(const QStringList &sources, bool ofOneFolder)
{
    if (ofOneFolder && !sources.isEmpty())
        return PathSet::ofFolder(m_fs->realPath(QFileInfo(sources.first()).absolutePath()), sources);
    return PathSet(sources, [this](const QString &folder) { return m_fs->realPath(folder); });
}

quint64 TransferQueue::add(TransferKind kind, const QStringList &sources, const QString &targetFolder,
                           std::optional<qint64> folders)
{
    auto task = std::make_unique<TransferTask>();
    task->realSources = realObjects(sources, folders.has_value());
    task->realTarget = m_fs->realPath(targetFolder);
    task->info.kind = kind;
    task->info.targetFolder = targetFolder;
    return enqueue(std::move(task), itemsInto(sources, targetFolder), folders);
}

quint64 TransferQueue::addCopyBeside(const QStringList &sources, const QString &name,
                                     std::optional<qint64> folders)
{
    if (sources.isEmpty())
        return 0;
    auto task = std::make_unique<TransferTask>();
    task->realSources = realObjects(sources, folders.has_value());
    const QString folder = QFileInfo(sources.first()).absolutePath();
    task->realTarget = m_fs->realPath(folder);
    task->info.kind = TransferKind::Copy;
    task->info.targetFolder = folder;
    QList<TransferItem> items = itemsInto(sources, folder);
    for (TransferItem &item : items)
        item.beside = true;
    if (items.size() == 1)
        items.first().name = name;
    return enqueue(std::move(task), std::move(items), folders);
}

quint64 TransferQueue::addDelete(const QStringList &sources, bool forGood, std::optional<qint64> folders)
{
    if (sources.isEmpty())
        return 0;
    auto task = std::make_unique<TransferTask>();
    const QString folder = QFileInfo(sources.first()).absolutePath();
    task->realTarget = m_fs->realPath(folder);
    task->realSources = realObjects(sources, folders.has_value());
    task->info.kind = TransferKind::Delete;
    task->info.targetFolder = folder;
    task->info.forGood = forGood;
    return enqueue(std::move(task), itemsInto(sources, folder), folders);
}

quint64 TransferQueue::addStep(const ActionStep &step, bool redo, bool forGood)
{
    if (step.objects.isEmpty())
        return 0;
    auto task = std::make_unique<TransferTask>();
    task->info.kind = redo ? TransferKind::Redo : TransferKind::Undo;
    task->info.step = step;
    task->info.forGood = forGood;
    // Where the objects come to.
    const bool back = !redo && step.kind == ActionKind::Move;
    task->info.targetFolder = back ? step.sourceFolder : step.targetFolder;
    task->realTarget = m_fs->realPath(task->info.targetFolder);
    // Its folders stand for its objects, which may be very many.
    task->realSources = QStringList{m_fs->realPath(step.sourceFolder), m_fs->realPath(step.targetFolder)};
    return enqueue(std::move(task), {});
}

quint64 TransferQueue::enqueue(std::unique_ptr<TransferTask> task, QList<TransferItem> items,
                               std::optional<qint64> folders)
{
    // The same task pressed again (F5 many times) is not added twice (020-fix-7).
    for (const auto &other : m_tasks) {
        const TransferTaskInfo &info = other->info;
        if (!isActiveTransferState(info.state) || info.kind != task->info.kind
            || info.forGood != task->info.forGood || !samePaths(other->realTarget, task->realTarget)
            || info.items.size() != items.size())
            continue;
        if (!items.isEmpty() && (info.items.first().beside != items.first().beside
                                 || info.items.first().name != items.first().name))
            continue; // another name: another copy
        if (task->realSources.sameAs(other->realSources))
            return 0;
    }
    task->info.id = m_nextId++;
    resetForRun(*task, std::move(items), folders);
    const quint64 id = task->info.id;
    m_tasks.push_back(std::move(task));
    m_dirty = true;
    m_waitingOutdated = true;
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
        noteFinished(*task);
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
        task->shared->trashQuestion.reset();
    }
    task->info.trashQuestion.reset(); // answered: it is not asked again
    task->shared->wake.notify_all();
    ensureTicking();
}

void TransferQueue::noteFinished(TransferTask &task)
{
    task.info.finishedOrder = ++m_finishedCount;
    m_finishedToAnnounce.append(task.info.id);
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
    resetForRun(*task, std::exchange(task->toRetry, {}));
    m_dirty = true;
    m_waitingOutdated = true;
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
    m_waitingOutdated = true;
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
        if (!shared.question || shared.answer.has_value())
            return false;
        // One choice per folder, if any; "Окремою папкою" only for a folder that merges; the
        // rows of the list, when given, are one per file.
        const TransferQuestion &question = *shared.question;
        if (!answer.perFolder.isEmpty() && answer.perFolder.size() != question.folders.size())
            return false;
        bool perFile = false;
        for (qsizetype f = 0; f < question.folders.size(); ++f) {
            const ConflictOutcome outcome = answer.outcomeOf(f);
            if (outcome == ConflictOutcome::Separate && !question.folders[f].merged())
                return false;
            perFile = perFile || outcome == ConflictOutcome::PerFile;
        }
        if ((perFile || !answer.perFile.isEmpty())
            && answer.perFile.size() != question.files.size())
            return false;
        shared.answer = answer;
        shared.question.reset(); // answered: the card goes at once, the task goes on
        shared.dirty = true;
    }
    task->shared->wake.notify_all();
    ensureTicking();
    return true;
}

bool TransferQueue::agreeToDelete(quint64 id)
{
    TransferTask *task = find(id);
    if (!task || !task->shared)
        return false;
    {
        const std::lock_guard lock(task->shared->mutex);
        if (!task->shared->trashQuestion || task->shared->cancelRequested)
            return false;
        task->shared->trashQuestion.reset();
        task->shared->dirty = true;
    }
    task->info.trashQuestion.reset();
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
    emit taskStarting(task.info.id);
    task.thread = std::thread([shared = task.shared, fs = m_fs, kind = task.info.kind,
                               items = task.info.items, forGood = task.info.forGood, step = task.info.step,
                               target = task.info.targetFolder] {
        if (kind == TransferKind::Undo || kind == TransferKind::Redo)
            UndoWorker(shared, fs, step, target, forGood).run();
        else if (kind == TransferKind::Delete)
            DeleteWorker(shared, fs, items, forGood).run();
        else
            TransferWorker(shared, fs, kind, items).run();
    });
    m_dirty = true;
    m_waitingOutdated = true;
}

bool TransferQueue::overlaps(const TransferTask &task, const TransferTask &other)
{
    // A Delete (an undo, a redo) works on its objects only, wherever the other one reads or writes.
    if (worksOnObjects(task) || worksOnObjects(other)) {
        const auto touches = [](const TransferTask &a, const TransferTask &b) {
            return !worksOnObjects(b) && a.realSources.touches(b.realTarget);
        };
        return touches(task, other) || touches(other, task) || task.realSources.touches(other.realSources);
    }
    return nested(task.realTarget, other.realTarget) || task.realSources.touches(other.realTarget)
           || other.realSources.touches(task.realTarget);
}

bool TransferQueue::isBlocked(const TransferTask &task) const
{
    bool earlier = true; // `other` is above `task` in the list
    for (const auto &other : m_tasks) {
        if (other.get() == &task) {
            earlier = false;
            continue;
        }
        // Waits while a started task works in the same folders (paused or waiting too).
        const bool started = other->thread.joinable();
        // Copy X, then delete X: never the other way round, also when the copy has to wait.
        const bool before = earlier && other->info.state == TransferState::Queued
                            && (worksOnObjects(task) || worksOnObjects(*other));
        if ((started || before) && overlaps(task, *other))
            return true;
    }
    return false;
}

void TransferQueue::startNext()
{
    const bool running = std::any_of(m_tasks.begin(), m_tasks.end(), [](const auto &task) {
        return task->info.state == TransferState::Running;
    });
    for (const auto &task : m_tasks) {
        if (running)
            break;
        if (task->info.state != TransferState::Queued || task->shared)
            continue;
        if (isBlocked(*task))
            continue;
        start(*task);
        break;
    }
    if (!std::exchange(m_waitingOutdated, false))
        return;
    for (const auto &task : m_tasks) {
        const bool waits = task->info.state == TransferState::Queued && !task->shared
                           && isBlocked(*task);
        if (task->info.waitsForFolders != waits) {
            task->info.waitsForFolders = waits;
            m_dirty = true;
        }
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
            m_waitingOutdated = true;
            task.info.bytesPerSecond = 0;
            task.info.secondsLeft.reset();
            noteFinished(task);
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
    // The failed ones apart: a failure waits until the user has seen it, however many tasks end
    // well after it (024-fix-1).
    for (const bool failed : {false, true}) {
        const auto counts = [failed](const std::unique_ptr<TransferTask> &task) {
            return isFinishedTransferState(task->info.state) && !task->thread.joinable()
                   && task->info.hasFailed() == failed;
        };
        qsizetype finished = std::count_if(m_tasks.begin(), m_tasks.end(), counts);
        for (auto it = m_tasks.begin(); finished > kKeptFinished && it != m_tasks.end();) {
            if (counts(*it)) {
                it = m_tasks.erase(it);
                --finished;
                m_dirty = true;
            } else {
                ++it;
            }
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
