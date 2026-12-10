#include "undo_worker.h"

#include "transfer_files.h"
#include "duo/core/transfers/transfer_names.h"

#include <QThread>

#include <algorithm>

namespace duo::core::transfers_detail {

using Kind = DoneObject::Kind;

namespace {

// A folder just read in the background (here, by an indexer) may be busy for a moment.
constexpr int kFolderTries = 5;
constexpr int kFolderWaitMs = 20;

QString parentOf(const QString &path)
{
    return QFileInfo(path).absolutePath();
}

bool isThere(const QString &path)
{
    return existsAt(QFileInfo(path));
}

bool isFolderAt(const QString &path)
{
    return isRealFolder(QFileInfo(path));
}

// The drive of `path` is not connected (only drives with a letter can be told).
bool isDriveGone(const QString &path)
{
    const QString drive = driveName(path);
    return !drive.isEmpty() && !QFileInfo::exists(drive + QLatin1Char('/'));
}

// It is not in the Trash, but there is something to copy it from.
bool comesFromCopy(const DoneObject &object)
{
    return object.kind == Kind::Gone && object.trashed.isEmpty() && !object.from.isEmpty();
}

} // namespace

UndoWorker::UndoWorker(std::shared_ptr<TransferShared> shared, std::shared_ptr<platform::TransferFileSystem> fs,
                       ActionStep step, const QString &targetFolder, bool forGood)
    : m_shared(std::move(shared))
    , m_fs(std::move(fs))
    , m_step(std::move(step))
    , m_targetFolder(QDir::cleanPath(targetFolder))
    , m_forGood(forGood)
{
}

void UndoWorker::run()
{
    const QList<DoneObject> objects =
        m_step.kind == ActionKind::Copy ? withWholeFolders(m_step.objects) : m_step.objects;
    qint64 bytes = 0; // only what has to be copied
    for (const DoneObject &object : objects) {
        if (comesFromCopy(object) || (object.kind == Kind::Moved && !isSameVolume(object.path, object.from)))
            bytes += object.stamp.size;
    }
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->totalFiles = objects.size();
        m_shared->totalBytes = bytes;
        m_shared->countsObjects = true;
        m_shared->fileCount = m_step.files();
        m_shared->folderCount = m_step.folders();
        m_shared->totalObjects = m_shared->fileCount + m_shared->folderCount;
        m_shared->counting = false;
        m_shared->dirty = true;
    }

    QSet<QString> awaited; // folders, at any depth, where some object did not come
    for (auto it = objects.crbegin(); it != objects.crend(); ++it) {
        DoneObject object = *it;
        {
            const std::lock_guard lock(m_shared->mutex);
            m_shared->currentFile = object.path;
            m_shared->downloadsFrom.reset();
            m_shared->dirty = true;
        }
        const Outcome outcome = checkpoint() ? undo(object) : Outcome::Stopped;
        // What can be undone another time stays a step, with the folders it is in.
        if (outcome == Outcome::Later || outcome == Outcome::Waits || outcome == Outcome::Stopped)
            m_left.prepend(object);
        if (outcome != Outcome::Done) {
            QString folder = parentOf(object.kind == Kind::Moved ? object.from : object.path);
            while (!awaited.contains(folder)) { // the parent of a root is itself
                awaited.insert(folder);
                folder = parentOf(folder);
            }
        }
        if (outcome == Outcome::Done) {
            note(object, ResultGroup::Done);
        } else if (outcome == Outcome::Stopped) {
            note(object, ResultGroup::Cancelled);
        } else if (outcome == Outcome::Failed || outcome == Outcome::Later) {
            if (!object.counts()) { // a folder that only held others could not go: one more object
                object.folders = 1;
                const std::lock_guard lock(m_shared->mutex);
                ++m_shared->totalObjects;
            }
            note(object, ResultGroup::Failed);
        }
        const std::lock_guard lock(m_shared->mutex);
        ++m_shared->doneFiles;
        m_shared->dirty = true;
    }

    // A folder made for objects that then did not come goes again; one that was empty stays.
    for (qsizetype i = m_journal.size() - 1; i >= 0; --i) {
        const DoneObject &made = m_journal.at(i);
        if (made.kind == Kind::MadeFolder && !made.counts() && awaited.contains(made.path)
            && childrenOf(made.path).isEmpty()
            && m_fs->removeFolder(made.path, nullptr))
            m_journal.removeAt(i);
    }
    if (std::none_of(m_left.cbegin(), m_left.cend(), [](const DoneObject &object) { return object.counts(); }))
        m_left.clear();

    const QList<TransferItem> toRetry = itemsToRetry(m_shared->failures); // written by this thread only
    const std::lock_guard lock(m_shared->mutex);
    m_shared->journal = m_journal;
    m_shared->toRetry = toRetry;
    m_shared->left = m_left;
    const bool stopped = m_shared->groups[size_t(ResultGroup::Cancelled)].objects() > 0;
    m_shared->state = stopped ? TransferState::Cancelled : TransferState::Done;
    m_shared->currentFile.clear();
    m_shared->downloadsFrom.reset();
    m_shared->finished = true;
    m_shared->dirty = true;
}

bool UndoWorker::checkpoint()
{
    if (!m_cancelled)
        m_cancelled = !m_shared->checkpoint();
    return !m_cancelled;
}

QList<DoneObject> UndoWorker::withWholeFolders(const QList<DoneObject> &objects)
{
    QList<DoneObject> result;
    for (qsizetype i = 0; i < objects.size();) {
        const DoneObject &folder = objects[i];
        if (folder.kind == Kind::MadeFolder && hasTrash(folder.path)) {
            // What was written into a new folder follows it in the journal.
            const QString inside = folder.path + QLatin1Char('/');
            qsizetype end = i + 1;
            while (end < objects.size() && objects[end].path.startsWith(inside))
                ++end;
            if (holdsOnly(objects, i, end)) {
                DoneObject whole{Kind::Appeared, folder.path};
                whole.stamp.kind = ObjectStamp::Kind::Folder;
                for (; i < end; ++i) {
                    whole.files += objects[i].files;
                    whole.folders += objects[i].folders;
                }
                m_whole.insert(whole.path);
                result.append(whole);
                continue;
            }
        }
        result.append(folder);
        ++i;
    }
    return result;
}

bool UndoWorker::holdsOnly(const QList<DoneObject> &objects, qsizetype folder, qsizetype end) const
{
    if (!isFolderAt(objects[folder].path))
        return false;
    QHash<QString, const DoneObject *> known;
    for (qsizetype i = folder + 1; i < end; ++i)
        known.insert(objects[i].path, &objects[i]);
    qsizetype found = 0;
    QStringList folders{objects[folder].path};
    while (!folders.isEmpty()) {
        for (const QFileInfo &child : childrenOf(folders.takeLast())) {
            const DoneObject *object = known.value(child.absoluteFilePath());
            if (!object)
                return false;
            ++found;
            if (object->kind == Kind::MadeFolder && isRealFolder(child))
                folders.append(object->path);
            else if (object->kind != Kind::Appeared || object->replaced
                     || object->stamp.kind == ObjectStamp::Kind::Folder
                     || !object->stamp.matches(stampOf(object->path)))
                return false;
        }
    }
    return found == known.size();
}

UndoWorker::Outcome UndoWorker::undo(const DoneObject &object)
{
    switch (object.kind) {
    case Kind::Moved:
        return undoMoved(object);
    case Kind::Appeared:
        return undoAppeared(object);
    case Kind::Gone:
        return undoGone(object);
    case Kind::MadeFolder:
        return undoMadeFolder(object);
    case Kind::RemovedFolder:
        return undoRemovedFolder(object);
    }
    return Outcome::Skipped;
}

UndoWorker::Outcome UndoWorker::undoMoved(const DoneObject &object)
{
    // A folder goes back with whatever is in it now: nothing is lost by that.
    if (const auto bad = checkObject(object, object.path, object.stamp))
        return *bad;
    if (const auto bad = checkReplaced(object))
        return *bad;
    if (const auto bad = checkPlace(object, object.from))
        return *bad;
    std::shared_ptr<const Replaced> put;
    if (const auto bad = clearPlace(object, object.from, put))
        return *bad;

    using platform::SystemErrorCause;
    const bool folder = object.stamp.kind == ObjectStamp::Kind::Folder;
    const bool sameVolume = isSameVolume(object.path, object.from);
    bool moved = false;
    QString detail;
    SystemErrorCause cause = SystemErrorCause::Other;
    for (int i = 0; (folder || sameVolume) && i < kFolderTries && !moved; ++i) {
        if (i > 0)
            QThread::msleep(kFolderWaitMs);
        detail.clear();
        moved = m_fs->rename(object.path, object.from, &detail);
        cause = moved ? SystemErrorCause::Other : m_fs->errorCause(detail);
        if (!folder || (cause != SystemErrorCause::NoAccess && cause != SystemErrorCause::InUse))
            break;
    }
    // Another disk, maybe behind a mount point: copied, then removed here.
    if (!moved && !folder && cause == SystemErrorCause::Other) {
        const Outcome copied = copy(object, object.path, object.from);
        if (copied != Outcome::Done) {
            refillPlace(object.from, put);
            return copied;
        }
        detail.clear();
        moved = m_fs->removeFile(object.path, &detail);
        if (!moved)
            m_fs->removeFile(object.from, nullptr); // our copy: the file stays where it was
    }
    if (!moved) {
        refillPlace(object.from, put);
        return fail(object, TransferErrorKind::CannotMoveBack, detail);
    }

    DoneObject done{Kind::Moved, object.from, object.path, stampOf(object.from)};
    done.files = object.files;
    done.folders = object.folders;
    done.replaced = put ? put : bringBackReplaced(object);
    m_journal.append(done);
    arrived(object.from);
    return Outcome::Done;
}

UndoWorker::Outcome UndoWorker::undoAppeared(const DoneObject &object)
{
    if (const auto bad = checkObject(object, object.path, object.stamp))
        return *bad;
    // The whole folder would go, with anything that came into it since.
    if (object.stamp.kind == ObjectStamp::Kind::Folder && !m_whole.contains(object.path)
        && folderDigest(object.path) != object.stamp.content)
        return fail(object, TransferErrorKind::ChangedSince);
    if (const auto bad = checkReplaced(object))
        return *bad;

    QString detail;
    QString where;
    if (hasTrash(object.path)) {
        if (const auto why = whyNotInTrash(object.path))
            return m_cancelled ? Outcome::Stopped : fail(object, *why);
        if (!m_fs->moveToTrash(object.path, &detail, &where))
            return fail(object, TransferErrorKind::CannotTrash, detail);
    } else if (!m_forGood || (object.from.isEmpty() && m_step.kind != ActionKind::NewFile)) {
        return fail(object, TransferErrorKind::NoTrash); // never for good without the question
    } else if (!m_fs->removeFile(object.path, &detail)) {
        return fail(object, TransferErrorKind::CannotDelete, detail);
    }

    DoneObject done = object;
    done.kind = Kind::Gone;
    done.trashed = where;
    done.replaced = bringBackReplaced(object);
    m_journal.append(done);
    return Outcome::Done;
}

UndoWorker::Outcome UndoWorker::undoGone(const DoneObject &object)
{
    if (const auto bad = checkPlace(object, object.path))
        return *bad;
    const bool copies = comesFromCopy(object);
    // A new file was empty, and went only because it still was: it is simply made again.
    const bool makes = m_step.kind == ActionKind::NewFile && object.trashed.isEmpty();
    if (copies) {
        if (const auto bad = checkObject(object, object.from, object.fromStamp))
            return *bad;
    } else if (!makes) {
        const ObjectStamp now = object.trashed.isEmpty() ? ObjectStamp() : stampOf(object.trashed);
        if (now.kind == ObjectStamp::Kind::Missing)
            return fail(object, TransferErrorKind::NotInTrash);
        if (!object.stamp.matches(now))
            return fail(object, TransferErrorKind::ChangedSince);
    }
    std::shared_ptr<const Replaced> put;
    if (const auto bad = clearPlace(object, object.path, put))
        return *bad;

    QString detail;
    if (makes) {
        if (!m_fs->createFile(object.path, &detail))
            return fail(object, TransferErrorKind::CannotWrite, detail);
    } else if (copies) {
        const Outcome copied = copy(object, object.from, object.path);
        if (copied != Outcome::Done) {
            refillPlace(object.path, put);
            return copied;
        }
    } else if (!m_fs->restoreFromTrash(object.trashed, object.path, &detail)) {
        refillPlace(object.path, put);
        return fail(object, TransferErrorKind::CannotRestore, detail);
    }

    DoneObject done = object;
    done.kind = Kind::Appeared;
    done.trashed.clear();
    done.stamp = stampOf(object.path);
    if (done.stamp.kind == ObjectStamp::Kind::Folder)
        done.stamp.content = folderDigest(object.path);
    done.replaced = put;
    m_journal.append(done);
    arrived(object.path);
    return Outcome::Done;
}

UndoWorker::Outcome UndoWorker::undoMadeFolder(const DoneObject &object)
{
    if (!isFolderAt(object.path)) {
        const bool gone = isDriveGone(object.path);
        if (!object.counts())
            return gone ? Outcome::Waits : Outcome::Skipped;
        return fail(object, gone ? TransferErrorKind::DiskGone : TransferErrorKind::SourceMissing);
    }
    if (!childrenOf(object.path).isEmpty())
        return object.counts() ? fail(object, TransferErrorKind::FolderNotEmpty) : Outcome::Waits;
    if (!object.from.isEmpty() && isFolderAt(object.from)) // everything is in there by now
        m_fs->copyFolderMetadata(object.path, object.from);
    QString detail;
    if (!m_fs->removeFolder(object.path, &detail))
        return fail(object, TransferErrorKind::CannotDelete, detail);
    DoneObject done = object;
    done.kind = Kind::RemovedFolder;
    m_journal.append(done);
    return Outcome::Done;
}

UndoWorker::Outcome UndoWorker::undoRemovedFolder(const DoneObject &object)
{
    if (!object.counts()) { // what was in it says what is wrong
        if (isDriveGone(object.path))
            return Outcome::Waits;
        if (isThere(object.path) || !QFileInfo(parentOf(object.path)).isDir())
            return Outcome::Skipped;
    } else if (const auto bad = checkPlace(object, object.path)) {
        return *bad;
    }
    QString detail;
    if (!m_fs->createFolder(object.path, &detail))
        return fail(object, TransferErrorKind::CannotCreateFolder, detail);
    DoneObject done = object;
    done.kind = Kind::MadeFolder;
    m_journal.append(done);
    arrived(object.path);
    return Outcome::Done;
}

std::optional<UndoWorker::Outcome> UndoWorker::checkObject(const DoneObject &object, const QString &path,
                                                           const ObjectStamp &stamp)
{
    const ObjectStamp now = stampOf(path);
    const QString stuck = path == object.path ? QString() : path;
    if (now.kind == ObjectStamp::Kind::Missing)
        return fail(object, isDriveGone(path) ? TransferErrorKind::DiskGone : TransferErrorKind::SourceMissing, {},
                    stuck);
    if (!stamp.matches(now))
        return fail(object, TransferErrorKind::ChangedSince, {}, stuck);
    return std::nullopt;
}

std::optional<UndoWorker::Outcome> UndoWorker::checkPlace(const DoneObject &object, const QString &place)
{
    if (!QFileInfo(parentOf(place)).isDir())
        return fail(object, isDriveGone(place) ? TransferErrorKind::DiskGone : TransferErrorKind::PlaceMissing);
    if (!isThere(place))
        return std::nullopt;
    if (object.replaced && object.replaced->state == Replaced::State::Back) {
        if (object.replaced->stamp.matches(stampOf(place)))
            return std::nullopt; // the file this one replaced: to the Trash again
        return fail(object, TransferErrorKind::ChangedSince, {}, place);
    }
    // "Photo.jpg" back to "photo.jpg" on a disk that ignores case finds the file itself.
    if (object.kind == Kind::Moved && parentOf(place) == parentOf(object.path)
        && nameKey(QFileInfo(place).fileName(), Qt::CaseInsensitive)
               == nameKey(QFileInfo(object.path).fileName(), Qt::CaseInsensitive)) {
        const auto identity = m_fs->fileIdentity(place);
        if (identity && identity == m_fs->fileIdentity(object.path))
            return std::nullopt;
    }
    return fail(object, TransferErrorKind::PlaceTaken, {}, place);
}

std::optional<UndoWorker::Outcome> UndoWorker::checkReplaced(const DoneObject &object)
{
    if (!object.replaced || object.replaced->state == Replaced::State::Back)
        return std::nullopt;
    if (object.replaced->state == Replaced::State::Lost)
        return fail(object, TransferErrorKind::ReplacedForGood);
    if (object.replaced->trashed.isEmpty() || !object.replaced->stamp.matches(stampOf(object.replaced->trashed)))
        return fail(object, TransferErrorKind::ReplacedNotInTrash);
    return std::nullopt;
}

std::optional<UndoWorker::Outcome> UndoWorker::clearPlace(const DoneObject &object, const QString &place,
                                                          std::shared_ptr<const Replaced> &put)
{
    if (!object.replaced || object.replaced->state != Replaced::State::Back || !isThere(place))
        return std::nullopt;
    if (!hasTrash(place))
        return fail(object, TransferErrorKind::NoTrash, {}, place);
    if (const auto why = whyNotInTrash(place))
        return fail(object, *why, {}, place);
    QString detail;
    QString where;
    if (!m_fs->moveToTrash(place, &detail, &where))
        return fail(object, TransferErrorKind::CannotMoveToTrash, detail);
    put = std::make_shared<Replaced>(Replaced{Replaced::State::InTrash, where, object.replaced->stamp});
    return std::nullopt;
}

void UndoWorker::refillPlace(const QString &place, const std::shared_ptr<const Replaced> &put)
{
    if (put && !put->trashed.isEmpty())
        m_fs->restoreFromTrash(put->trashed, place, nullptr);
}

std::shared_ptr<const DoneObject::Replaced> UndoWorker::bringBackReplaced(const DoneObject &object)
{
    if (!object.replaced || object.replaced->state != Replaced::State::InTrash)
        return nullptr;
    QString detail;
    if (m_fs->restoreFromTrash(object.replaced->trashed, object.path, &detail)) {
        arrived(object.path);
        return std::make_shared<Replaced>(Replaced{Replaced::State::Back, {}, stampOf(object.path)});
    }
    // The object itself is undone; the old file stays in the Trash: one more object, failed.
    DoneObject old{Kind::Gone, object.path};
    old.files = 1;
    fail(old, TransferErrorKind::CannotRestore, detail);
    note(old, ResultGroup::Failed);
    const std::lock_guard lock(m_shared->mutex);
    ++m_shared->totalObjects;
    return nullptr;
}

UndoWorker::Outcome UndoWorker::copy(const DoneObject &object, const QString &source, const QString &target)
{
    QString detail;
    if (isLink(QFileInfo(source))) {
        if (m_fs->copySymbolicLink(source, target, &detail))
            return Outcome::Done;
        return fail(object, TransferErrorKind::CannotCreateLink, detail);
    }
    // As a copy does it: under another name until it is complete.
    const QFileInfo to(target);
    const QString temporary = temporaryPath(to.absolutePath(), to.fileName());
    const std::optional<QString> cloud = m_clouds.downloadsFrom(*m_fs, QFileInfo(source));
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->downloadsFrom = cloud;
        m_shared->dirty = true;
    }
    const platform::CopyResult result = m_fs->copyFile(source, temporary, [this](qint64 bytes) {
        {
            const std::lock_guard lock(m_shared->mutex);
            m_shared->doneBytes += bytes;
            m_shared->dirty = true;
        }
        return checkpoint();
    });
    if (m_cancelled || result.status == platform::CopyStatus::Cancelled) {
        removeUnfinished(*m_fs, temporary, result.created);
        m_cancelled = true;
        return Outcome::Stopped;
    }
    TransferErrorKind kind = TransferErrorKind::CannotPublish;
    detail = result.detail;
    if (result.status == platform::CopyStatus::ReadFailed)
        kind = TransferErrorKind::CannotRead;
    else if (result.status == platform::CopyStatus::WriteFailed)
        kind = TransferErrorKind::CannotWrite;
    else if (result.bytes != result.sourceBytes)
        kind = TransferErrorKind::SizeChanged;
    else if (m_fs->rename(temporary, target, &detail))
        return Outcome::Done;
    return fail(object, kind, detail, {}, removeUnfinished(*m_fs, temporary, result.created));
}

bool UndoWorker::isSameVolume(const QString &a, const QString &b)
{
    const QString first = parentOf(a);
    const QString second = parentOf(b);
    if (first == second)
        return true;
    for (const QString &folder : {first, second}) {
        if (!m_volumes.contains(folder))
            m_volumes.insert(folder, m_fs->volumeId(folder));
    }
    return !m_volumes.value(first).isEmpty() && m_volumes.value(first) == m_volumes.value(second);
}

bool UndoWorker::hasTrash(const QString &path)
{
    const QString folder = parentOf(path);
    if (!m_trashes.contains(folder))
        m_trashes.insert(folder, m_fs->hasTrash(folder));
    return m_trashes.value(folder);
}

std::optional<TransferErrorKind> UndoWorker::whyNotInTrash(const QString &path)
{
    const QString folder = parentOf(path);
    if (!m_trashLimits.contains(folder))
        m_trashLimits.insert(folder, m_fs->trashLimit(folder));
    return whyNotToTrash(*m_fs, QFileInfo(path), m_trashLimits.value(folder), [this] { return checkpoint(); });
}

UndoWorker::Outcome UndoWorker::fail(const DoneObject &object, TransferErrorKind kind, const QString &detail,
                                     const QString &stuck, const QString &leftOver)
{
    const platform::SystemErrorCause cause = m_fs->errorCause(detail);
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->failures.append({TransferItem{object.path, m_targetFolder}, kind, detail, cause, stuck, leftOver});
        m_shared->dirty = true;
    }
    switch (kind) {
    case TransferErrorKind::SourceMissing:
    case TransferErrorKind::ChangedSince:
    case TransferErrorKind::PlaceTaken:
    case TransferErrorKind::PlaceMissing:
    case TransferErrorKind::NotInTrash:
    case TransferErrorKind::FolderNotEmpty:
    case TransferErrorKind::ReplacedForGood:
    case TransferErrorKind::ReplacedNotInTrash:
        return Outcome::Failed;
    default:
        return Outcome::Later;
    }
}

void UndoWorker::note(const DoneObject &object, ResultGroup which)
{
    if (!object.counts())
        return;
    const std::lock_guard lock(m_shared->mutex);
    ResultGroupInfo &group = m_shared->groups[size_t(which)];
    group.files += object.files;
    group.folders += object.folders;
    group.paths.append(object.path);
    m_shared->dirty = true;
}

void UndoWorker::arrived(const QString &path)
{
    const QFileInfo info(path);
    if (info.absolutePath() != m_targetFolder)
        return;
    const std::lock_guard lock(m_shared->mutex);
    m_shared->publishedNames.append(info.fileName());
    m_shared->dirty = true;
}

} // namespace duo::core::transfers_detail
