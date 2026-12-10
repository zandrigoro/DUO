#include "delete_worker.h"

#include "transfer_files.h"

namespace duo::core::transfers_detail {

namespace {

constexpr int kStuckBudget = 20000; // objects looked at to name the one in the way

} // namespace

DeleteWorker::DeleteWorker(std::shared_ptr<TransferShared> shared,
                           std::shared_ptr<platform::TransferFileSystem> fs, QList<TransferItem> items,
                           bool forGood)
    : m_shared(std::move(shared))
    , m_fs(std::move(fs))
    , m_items(std::move(items))
    , m_forGood(forGood)
{
}

void DeleteWorker::run()
{
    for (const TransferItem &item : std::as_const(m_items)) {
        const QFileInfo info(item.source);
        if (m_forGood)
            count(info);
        else
            ++(isRealFolder(info) ? m_folders : m_files);
    }
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->totalFiles = m_files + m_folders; // the progress goes by objects
        m_shared->countsObjects = true;
        m_shared->totalObjects = m_items.size();
        m_shared->fileCount = m_files;
        m_shared->folderCount = m_folders;
        m_shared->counting = false;
        m_shared->dirty = true;
    }

    for (const TransferItem &item : std::as_const(m_items)) {
        const QFileInfo info(item.source);
        const bool folder = isRealFolder(info);
        const qsizetype failuresBefore = m_shared->failures.size(); // written by this thread only
        bool gone = false;
        if (checkpoint()) {
            if (!existsAt(info))
                fail(item, TransferErrorKind::SourceMissing, {});
            else
                gone = m_forGood ? deleteTree(info, item) : toTrash(info, item);
        }
        const std::lock_guard lock(m_shared->mutex);
        const bool failed = m_shared->failures.size() > failuresBefore;
        ResultGroupInfo &group = m_shared->groups[size_t(gone     ? ResultGroup::Done
                                                         : failed ? ResultGroup::Failed
                                                                  : ResultGroup::Cancelled)];
        ++(folder ? group.folders : group.files);
        if (!failed) { // the failed ones are named where they failed
            group.paths.append(item.source);
        } else {
            for (qsizetype f = failuresBefore; f < m_shared->failures.size(); ++f)
                group.paths.append(m_shared->failures[f].object());
        }
        m_shared->dirty = true;
    }

    const std::lock_guard lock(m_shared->mutex);
    // Cancelled during the last object: nothing was left to stop.
    const bool stopped = m_shared->groups[size_t(ResultGroup::Cancelled)].objects() > 0
                         || (m_cancelled && m_shared->doneFiles < m_shared->totalFiles);
    m_shared->state = stopped ? TransferState::Cancelled : TransferState::Done;
    m_shared->currentFile.clear();
    m_shared->journal = m_journal;
    m_shared->finished = true;
    m_shared->dirty = true;
}

bool DeleteWorker::checkpoint()
{
    if (!m_cancelled)
        m_cancelled = !m_shared->checkpoint();
    return !m_cancelled;
}

void DeleteWorker::count(const QFileInfo &info)
{
    if (!checkpoint())
        return;
    if (!isRealFolder(info)) {
        ++m_files;
        return;
    }
    ++m_folders;
    for (const QFileInfo &child : childrenOf(info.absoluteFilePath()))
        count(child);
}

bool DeleteWorker::toTrash(const QFileInfo &info, const TransferItem &item)
{
    const bool folder = isRealFolder(info);
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->currentFile = item.source;
        m_shared->dirty = true;
    }
    // The question was asked before the task for a disk without a Trash. Should the Trash have
    // gone since, the object stays: never for good without that question.
    if (!m_fs->hasTrash(info.absolutePath())) {
        fail(item, TransferErrorKind::NoTrash, {});
        step(item.source);
        return false;
    }
    QString detail;
    QString where;
    DoneObject object{DoneObject::Kind::Gone, info.absoluteFilePath()};
    object.stamp = stampOf(object.path);
    object.files = folder ? 0 : 1;
    object.folders = folder ? 1 : 0;
    const bool gone = m_fs->moveToTrash(item.source, &detail, &where);
    if (gone) {
        object.trashed = where;
        m_journal.append(object);
    } else {
        // The Trash says only that it did not work: look for the object in the way.
        int budget = kStuckBudget;
        QString reason;
        const QString stuck = findStuck(info, &reason, budget);
        fail(item, TransferErrorKind::CannotTrash, stuck.isEmpty() ? detail : reason,
             stuck == info.absoluteFilePath() ? QString() : stuck);
    }
    step(item.source);
    return gone;
}

bool DeleteWorker::deleteTree(const QFileInfo &info, const TransferItem &item)
{
    const QString path = info.absoluteFilePath();
    const bool folder = isRealFolder(info);
    const bool chosen = path == QFileInfo(item.source).absoluteFilePath();
    bool empty = true;
    if (folder) {
        for (const QFileInfo &child : childrenOf(path)) {
            if (!checkpoint())
                return false;
            empty = deleteTree(child, item) && empty;
        }
    }
    if (!checkpoint())
        return false;
    bool gone = false;
    if (empty) { // otherwise what stayed inside is the reason
        QString detail;
        gone = folder ? m_fs->removeFolder(path, &detail) : m_fs->removeFile(path, &detail);
        if (!gone)
            fail(item, TransferErrorKind::CannotDelete, detail, chosen ? QString() : path);
    }
    step(path);
    return gone;
}

QString DeleteWorker::findStuck(const QFileInfo &info, QString *detail, int &budget)
{
    if (--budget < 0 || !checkpoint())
        return {};
    const QString path = info.absoluteFilePath();
    // What is inside first: a folder is often refused only because of a file in it.
    if (isRealFolder(info)) {
        for (const QFileInfo &child : childrenOf(path)) {
            const QString stuck = findStuck(child, detail, budget);
            if (!stuck.isEmpty())
                return stuck;
            if (budget < 0 || m_cancelled)
                return {};
        }
    }
    return m_fs->canRemove(path, detail) ? QString() : path;
}

void DeleteWorker::fail(const TransferItem &item, TransferErrorKind kind, const QString &detail,
                        const QString &stuck)
{
    const platform::SystemErrorCause cause = m_fs->errorCause(detail);
    const std::lock_guard lock(m_shared->mutex);
    m_shared->failures.append({item, kind, detail, cause, stuck});
    m_shared->dirty = true;
}

void DeleteWorker::step(const QString &path)
{
    const std::lock_guard lock(m_shared->mutex);
    m_shared->currentFile = path;
    ++m_shared->doneFiles;
    m_shared->dirty = true;
}

} // namespace duo::core::transfers_detail
