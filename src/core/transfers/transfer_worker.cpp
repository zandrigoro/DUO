#include "transfer_worker.h"

#include "duo/core/platform/path_case.h"
#include "duo/core/transfers/transfer_names.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QRandomGenerator>
#include <QTimeZone>

namespace duo::core::transfers_detail {

namespace {

constexpr QDir::Filters kAllEntries =
    QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;

// A Windows shortcut (.lnk) is an ordinary small file and is copied as one (020-fix-4). But
// QFileInfo describes the shortcut's target: isDir(), exists(), size() and the times are the
// target's. So the shortcut's own size and time are read from the open file.
bool isLink(const QFileInfo &info)
{
    return info.isSymbolicLink() || info.isJunction();
}

bool isFolder(const QFileInfo &info)
{
    return info.isDir() && !info.isShortcut();
}

bool isRealFolder(const QFileInfo &info)
{
    return isFolder(info) && !isLink(info);
}

bool existsAt(const QFileInfo &info)
{
    return info.exists() || isLink(info) || info.isShortcut(); // a broken link still takes the name
}

qint64 sizeOf(const QFileInfo &info)
{
    if (!info.isShortcut())
        return info.size();
    QFile file(info.absoluteFilePath());
    return file.open(QIODevice::ReadOnly) ? file.size() : 0;
}

QDateTime modifiedUtcOf(const QFileInfo &info)
{
    if (!info.isShortcut())
        return info.lastModified(QTimeZone::UTC);
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.fileTime(QFileDevice::FileModificationTime).toTimeZone(QTimeZone::UTC);
}

QString cleanAbsolute(const QString &path)
{
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

bool samePath(const QString &a, const QString &b)
{
    return QString::compare(cleanAbsolute(a), cleanAbsolute(b),
                            platform::defaultPathCaseSensitivity(a))
           == 0;
}

// `folder` is `inside` or one of its subfolders.
bool isWithin(const QString &folder, const QString &inside)
{
    const QString f = cleanAbsolute(folder);
    QString root = cleanAbsolute(inside);
    const Qt::CaseSensitivity cs = platform::defaultPathCaseSensitivity(root);
    if (QString::compare(f, root, cs) == 0)
        return true;
    if (!root.endsWith(QLatin1Char('/')))
        root += QLatin1Char('/');
    return f.startsWith(root, cs);
}

ConflictSide sideOf(const QFileInfo &info)
{
    ConflictSide side;
    side.isFolder = isRealFolder(info);
    if (!side.isFolder)
        side.size = sizeOf(info);
    side.modifiedUtc = modifiedUtcOf(info);
    return side;
}

QFileInfoList childrenOf(const QString &folder)
{
    return QDir(folder).entryInfoList(kAllEntries, QDir::Name | QDir::DirsFirst);
}

} // namespace

TransferWorker::TransferWorker(std::shared_ptr<TransferShared> shared,
                               std::shared_ptr<platform::TransferFileSystem> fs, TransferKind kind,
                               QList<TransferItem> items)
    : m_shared(std::move(shared))
    , m_fs(std::move(fs))
    , m_kind(kind)
    , m_items(std::move(items))
{
}

void TransferWorker::run()
{
    // One mode per item: a move on one volume is a rename.
    QList<Mode> modes;
    Counts totals;
    qint64 neededBytes = 0;
    for (const TransferItem &item : std::as_const(m_items)) {
        Mode mode = Mode::Copy;
        if (m_kind == TransferKind::Move) {
            const QString sourceVolume = m_fs->volumeId(QFileInfo(item.source).absolutePath());
            const bool sameVolume = !sourceVolume.isEmpty()
                                    && sourceVolume == m_fs->volumeId(item.targetFolder);
            mode = sameVolume ? Mode::Rename : Mode::CopyThenRemove;
        }
        modes.append(mode);
        const QFileInfo info(item.source);
        const Counts counts = mode == Mode::Rename ? Counts{1, 0} : countTree(info);
        totals.files += counts.files;
        totals.bytes += counts.bytes;
        if (mode != Mode::Rename)
            neededBytes += counts.bytes;
        if (m_cancelled)
            break;
    }

    std::optional<TransferProblem> problem;
    if (!m_cancelled)
        problem = checkBeforeStart(modes, neededBytes);
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->totalFiles = totals.files;
        m_shared->totalBytes = totals.bytes;
        m_shared->countsObjects = modes.contains(Mode::Rename);
        m_shared->counting = false;
        m_shared->dirty = true;
        if (problem) {
            m_shared->problem = problem;
            m_shared->state = TransferState::Failed;
            m_shared->finished = true;
            return;
        }
    }

    for (qsizetype i = 0; i < m_items.size() && !m_cancelled; ++i) {
        const TransferItem &item = m_items[i];
        const QFileInfo source(item.source);
        processItem(source, item.targetFolder, source.fileName(), modes[i], 0);
    }

    const std::lock_guard lock(m_shared->mutex);
    m_shared->state = m_cancelled ? TransferState::Cancelled : TransferState::Done;
    m_shared->currentFile.clear();
    m_shared->finished = true;
    m_shared->dirty = true;
}

bool TransferWorker::checkpoint()
{
    if (m_cancelled)
        return false;
    std::unique_lock lock(m_shared->mutex);
    if (m_shared->pauseRequested && !m_shared->cancelRequested) {
        m_shared->state = TransferState::Paused;
        m_shared->dirty = true;
        m_shared->wake.wait(lock, [this] {
            return !m_shared->pauseRequested || m_shared->cancelRequested;
        });
        m_shared->state = TransferState::Running;
        m_shared->dirty = true;
    }
    if (m_shared->cancelRequested)
        m_cancelled = true;
    return !m_cancelled;
}

bool TransferWorker::answeredOrCancelled()
{
    const std::lock_guard lock(m_shared->mutex);
    return m_shared->answer.has_value() || m_shared->cancelRequested;
}

bool TransferWorker::countSameNames(const QString &source, const QString &existing, qint64 &count,
                                    int &steps)
{
    for (const QFileInfo &child : childrenOf(source)) {
        if (++steps % 200 == 0 && answeredOrCancelled())
            return false;
        const QFileInfo there(QDir(existing).filePath(child.fileName()));
        if (!existsAt(there))
            continue;
        const bool childIsFolder = isRealFolder(child);
        const bool thereIsFolder = isRealFolder(there);
        if (childIsFolder && thereIsFolder) {
            if (!countSameNames(child.absoluteFilePath(), there.absoluteFilePath(), count, steps))
                return false;
        } else if (!childIsFolder && !thereIsFolder) {
            ++count;
        }
    }
    return true;
}

std::optional<ConflictAnswer> TransferWorker::ask(const TransferConflict &conflict)
{
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->answer.reset();
        m_shared->conflict = conflict;
        m_shared->state = TransferState::DecisionNeeded;
        m_shared->dirty = true;
    }
    // A folder: how many same-name files are inside, counted while the question is on
    // screen (its buttons work at once; an answer stops the count).
    if (conflict.kind == ConflictKind::FolderOnFolder) {
        qint64 count = 0;
        int steps = 0;
        if (countSameNames(conflict.source, conflict.targetPath, count, steps)) {
            const std::lock_guard lock(m_shared->mutex);
            if (m_shared->conflict && !m_shared->answer) {
                m_shared->conflict->sameNameFiles = count;
                m_shared->dirty = true;
            }
        }
    }
    std::unique_lock lock(m_shared->mutex);
    m_shared->wake.wait(lock, [this] {
        return m_shared->answer.has_value() || m_shared->cancelRequested;
    });
    m_shared->conflict.reset();
    m_shared->state = TransferState::Running;
    m_shared->dirty = true;
    if (m_shared->cancelRequested) {
        m_cancelled = true;
        return std::nullopt;
    }
    return std::exchange(m_shared->answer, std::nullopt);
}

TransferWorker::Counts TransferWorker::countTree(const QFileInfo &info)
{
    if (isLink(info))
        return {1, 0};
    if (!isFolder(info))
        return {1, existsAt(info) ? sizeOf(info) : 0};
    Counts counts;
    QDirIterator it(info.absoluteFilePath(), kAllEntries, QDirIterator::Subdirectories);
    int sinceCheck = 0;
    while (it.hasNext()) {
        const QFileInfo entry = it.nextFileInfo();
        if (isLink(entry)) {
            ++counts.files;
        } else if (!isFolder(entry)) {
            ++counts.files;
            counts.bytes += sizeOf(entry);
        }
        if (++sinceCheck == 1000) {
            sinceCheck = 0;
            if (!checkpoint())
                break;
        }
    }
    return counts;
}

std::optional<TransferProblem> TransferWorker::checkBeforeStart(const QList<Mode> &modes,
                                                                qint64 neededBytes)
{
    for (qsizetype i = 0; i < m_items.size(); ++i) {
        const TransferItem &item = m_items[i];
        if (!QFileInfo(item.targetFolder).isDir()) {
            TransferProblem problem;
            problem.kind = TransferProblem::Kind::TargetMissing;
            problem.path = item.targetFolder;
            return problem;
        }
        const QFileInfo source(item.source);
        if (isRealFolder(source) && isWithin(item.targetFolder, item.source)
            && !(modes[i] == Mode::Rename && samePath(source.absolutePath(), item.targetFolder))) {
            TransferProblem problem;
            problem.kind = TransferProblem::Kind::IntoItself;
            problem.path = item.source;
            return problem;
        }
    }
    if (neededBytes > 0 && !m_items.isEmpty()) {
        const std::optional<qint64> free = m_fs->freeBytes(m_items.first().targetFolder);
        if (free && *free < neededBytes) {
            TransferProblem problem;
            problem.kind = TransferProblem::Kind::NotEnoughSpace;
            problem.neededBytes = neededBytes;
            problem.availableBytes = *free;
            return problem;
        }
    }
    return std::nullopt;
}

void TransferWorker::processItem(const QFileInfo &source, const QString &targetFolder,
                                 QString name, Mode mode, int depth)
{
    if (!checkpoint())
        return;
    if (!existsAt(source)) {
        fail(source, targetFolder, TransferErrorKind::SourceMissing, {});
        addDone(1, 0);
        return;
    }
    // A move into the folder it is already in changes nothing.
    if (mode != Mode::Copy && samePath(source.absolutePath(), targetFolder)) {
        addDone(mode == Mode::Rename ? 1 : countTree(source).files, 0);
        return;
    }

    const Resolution resolution = resolve(source, targetFolder, name);
    if (resolution == Resolution::Cancelled)
        return;
    if (resolution == Resolution::Skip) {
        const Counts skipped = mode == Mode::Rename ? Counts{1, 0} : countTree(source);
        addDone(skipped.files, skipped.bytes);
        return;
    }

    if (mode == Mode::Rename) {
        renameItem(source, targetFolder, name, resolution, depth);
    } else if (isLink(source)) {
        copyLink(source, targetFolder, name, mode, resolution == Resolution::Replace, depth);
    } else if (isFolder(source)) {
        copyFolder(source, targetFolder, name, mode, resolution == Resolution::Merge, depth);
    } else {
        copyFile(source, targetFolder, name, mode, resolution == Resolution::Replace, depth);
    }
}

TransferWorker::Resolution TransferWorker::resolve(const QFileInfo &source,
                                                   const QString &targetFolder, QString &name)
{
    const bool sourceIsFolder = isRealFolder(source);
    for (;;) {
        const QFileInfo existing(QDir(targetFolder).filePath(name));
        if (!existsAt(existing))
            return Resolution::Write;

        const bool existingIsFolder = isRealFolder(existing);
        TransferConflict conflict;
        conflict.source = source.absoluteFilePath();
        conflict.targetPath = existing.absoluteFilePath();
        if (sourceIsFolder && existingIsFolder)
            conflict.kind = ConflictKind::FolderOnFolder;
        else if (!sourceIsFolder && !existingIsFolder)
            conflict.kind = ConflictKind::FileOnFile;
        else
            conflict.kind = ConflictKind::FileAndFolder;
        conflict.incoming = sideOf(source);
        conflict.existing = sideOf(existing);

        std::optional<ConflictAnswer> answer;
        if (m_sameFiles && conflict.kind == ConflictKind::FileOnFile) {
            answer = ConflictAnswer{*m_sameFiles, {}, false, {}}; // the folder's rule
        } else if (m_sameFiles && conflict.kind == ConflictKind::FolderOnFolder) {
            answer = ConflictAnswer{ConflictChoice::Merge, {}, false, m_sameFiles};
        } else if (const auto remembered = m_forAll.find(conflict.kind);
                   remembered != m_forAll.end()) {
            answer = remembered->second;
        } else {
            answer = ask(conflict);
        }
        if (!answer)
            return Resolution::Cancelled;
        if (!isConflictChoiceAllowed(conflict.kind, answer->choice))
            continue; // the queue checks answers; ask again rather than guess
        if (answer->forAll && answer->choice != ConflictChoice::OtherName)
            m_forAll[conflict.kind] = *answer;

        switch (answer->choice) {
        case ConflictChoice::Skip:
            return Resolution::Skip;
        case ConflictChoice::Replace:
            return Resolution::Replace;
        case ConflictChoice::ReplaceIfNewer:
            return conflict.incoming.modifiedUtc > conflict.existing.modifiedUtc
                       ? Resolution::Replace
                       : Resolution::Skip;
        case ConflictChoice::KeepBoth:
            name = keepBothName(targetFolder, name, sourceIsFolder);
            continue;
        case ConflictChoice::OtherName:
            name = answer->otherName;
            continue; // asks again when that name is taken too
        case ConflictChoice::Merge:
            m_mergeRule = answer->sameFiles;
            return Resolution::Merge;
        }
    }
}

void TransferWorker::renameItem(const QFileInfo &source, const QString &targetFolder,
                                const QString &name, Resolution resolution, int depth)
{
    const QString target = QDir(targetFolder).filePath(name);
    setCurrent(source.absoluteFilePath());
    QString detail;
    if (resolution == Resolution::Merge) {
        const std::optional<ConflictChoice> outerRule = std::exchange(m_sameFiles, m_mergeRule);
        const QFileInfoList children = childrenOf(source.absoluteFilePath());
        addTotal(children.size() - 1, 0); // the folder counted as one item; now its content
        for (const QFileInfo &child : children) {
            processItem(child, target, child.fileName(), Mode::Rename, depth + 1);
            if (m_cancelled)
                break;
        }
        m_sameFiles = outerRule;
        if (m_cancelled)
            return;
        // Everything inside moved: the emptied folder goes (also a read-only one).
        if (QDir(source.absoluteFilePath()).isEmpty()
            && !m_fs->removeFolder(source.absoluteFilePath(), &detail))
            fail(source, targetFolder, TransferErrorKind::CannotRemoveMovedFolder, detail);
        if (children.isEmpty())
            addDone(1, 0);
        return;
    }
    if (resolution == Resolution::Replace) {
        if (m_fs->replace(source.absoluteFilePath(), target, &detail)) {
            {
                const std::lock_guard lock(m_shared->mutex);
                ++m_shared->copiedFiles;
            }
            published(name, depth);
            addDone(1, 0);
        } else {
            fail(source, targetFolder, TransferErrorKind::CannotReplace, detail);
            addDone(1, 0);
        }
        return;
    }
    if (m_fs->rename(source.absoluteFilePath(), target, &detail)) {
        {
            const std::lock_guard lock(m_shared->mutex);
            ++m_shared->copiedFiles;
        }
        published(name, depth);
        addDone(1, 0);
        return;
    }
    // Not a rename after all (another volume behind a mount point, a file in use): copy it,
    // then remove the source.
    const Counts counts = countTree(source);
    addTotal(counts.files - 1, counts.bytes);
    if (isLink(source))
        copyLink(source, targetFolder, name, Mode::CopyThenRemove, false, depth);
    else if (isFolder(source))
        copyFolder(source, targetFolder, name, Mode::CopyThenRemove, false, depth);
    else
        copyFile(source, targetFolder, name, Mode::CopyThenRemove, false, depth);
}

void TransferWorker::copyFolder(const QFileInfo &source, const QString &targetFolder,
                                const QString &name, Mode mode, bool merge, int depth)
{
    const QString target = QDir(targetFolder).filePath(name);
    QString detail;
    if (!merge && !m_fs->createFolder(target, &detail)) {
        fail(source, targetFolder, TransferErrorKind::CannotCreateFolder, detail);
        const Counts skipped = countTree(source);
        addDone(skipped.files, skipped.bytes);
        return;
    }
    if (depth == 0 && !merge)
        published(name, depth);
    const std::optional<ConflictChoice> outerRule =
        merge ? std::exchange(m_sameFiles, m_mergeRule) : m_sameFiles;
    const QFileInfoList children = childrenOf(source.absoluteFilePath());
    for (const QFileInfo &child : children) {
        processItem(child, target, child.fileName(), mode, depth + 1);
        if (m_cancelled)
            break;
    }
    m_sameFiles = outerRule;
    if (!merge)
        m_fs->copyFolderMetadata(source.absoluteFilePath(), target);
    if (m_cancelled)
        return;
    if (depth == 0 && merge)
        published(name, depth);
    // A move: the source folder goes when everything in it went (skipped or failed objects
    // stay, and so does the folder).
    if (mode == Mode::CopyThenRemove && QDir(source.absoluteFilePath()).isEmpty()
        && !m_fs->removeFolder(source.absoluteFilePath(), &detail))
        fail(source, targetFolder, TransferErrorKind::CannotRemoveSource, detail);
}

void TransferWorker::copyLink(const QFileInfo &source, const QString &targetFolder,
                              const QString &name, Mode mode, bool replace, int depth)
{
    setCurrent(source.absoluteFilePath());
    const QString target = QDir(targetFolder).filePath(name);
    QString detail;
    bool ok = false;
    if (replace) {
        const QString temporary = QDir(targetFolder).filePath(
            QStringLiteral("%1.duo-%2.tmp")
                .arg(name)
                .arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0')));
        ok = m_fs->copySymbolicLink(source.absoluteFilePath(), temporary, &detail);
        if (ok && !m_fs->replace(temporary, target, &detail)) {
            removeQuietly(temporary);
            fail(source, targetFolder, TransferErrorKind::CannotReplace, detail);
            addDone(1, 0);
            return;
        }
    } else {
        ok = m_fs->copySymbolicLink(source.absoluteFilePath(), target, &detail);
    }
    if (!ok) {
        fail(source, targetFolder, TransferErrorKind::CannotCreateLink, detail);
        addDone(1, 0);
        return;
    }
    {
        const std::lock_guard lock(m_shared->mutex);
        ++m_shared->copiedFiles;
    }
    published(name, depth);
    if (mode == Mode::CopyThenRemove && !m_fs->removeFile(source.absoluteFilePath(), &detail))
        fail(source, targetFolder, TransferErrorKind::CannotRemoveSource, detail);
    addDone(1, 0);
}

void TransferWorker::copyFile(const QFileInfo &source, const QString &targetFolder,
                              const QString &name, Mode mode, bool replace, int depth)
{
    setCurrent(source.absoluteFilePath());
    const QString target = QDir(targetFolder).filePath(name);
    const QString temporary = QDir(targetFolder).filePath(
        QStringLiteral("%1.duo-%2.tmp")
            .arg(name)
            .arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0')));
    const qint64 size = sizeOf(source);
    qint64 written = 0;

    const platform::CopyResult result =
        m_fs->copyFile(source.absoluteFilePath(), temporary, [this, &written](qint64 bytes) {
            written += bytes;
            {
                const std::lock_guard lock(m_shared->mutex);
                m_shared->doneBytes += bytes;
                m_shared->dirty = true;
            }
            return checkpoint();
        });

    // Whatever happens, the file counts as handled with its whole size.
    const auto finish = [this, size, &written] {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->doneBytes += size - written;
        ++m_shared->doneFiles;
        m_shared->dirty = true;
    };

    switch (result.status) {
    case platform::CopyStatus::Copied:
        break;
    case platform::CopyStatus::Cancelled:
        removeQuietly(temporary);
        m_cancelled = true;
        return;
    case platform::CopyStatus::ReadFailed:
        removeQuietly(temporary);
        fail(source, targetFolder, TransferErrorKind::CannotRead, result.detail);
        finish();
        return;
    case platform::CopyStatus::WriteFailed:
        removeQuietly(temporary);
        fail(source, targetFolder, TransferErrorKind::CannotWrite, result.detail);
        finish();
        return;
    }
    if (m_cancelled) { // cancelled after the last block
        removeQuietly(temporary);
        return;
    }
    // The size check: every byte the source had when it was opened was written.
    if (result.bytes != result.sourceBytes) {
        removeQuietly(temporary);
        fail(source, targetFolder, TransferErrorKind::SizeChanged, {});
        finish();
        return;
    }

    QString detail;
    const bool publishedOk = replace ? m_fs->replace(temporary, target, &detail)
                                     : m_fs->rename(temporary, target, &detail);
    if (!publishedOk) {
        removeQuietly(temporary);
        fail(source, targetFolder,
             replace ? TransferErrorKind::CannotReplace : TransferErrorKind::CannotPublish, detail);
        finish();
        return;
    }
    {
        const std::lock_guard lock(m_shared->mutex);
        ++m_shared->copiedFiles;
    }
    published(name, depth);
    if (mode == Mode::CopyThenRemove && !m_fs->removeFile(source.absoluteFilePath(), &detail))
        fail(source, targetFolder, TransferErrorKind::CannotRemoveSource, detail);
    finish();
}

void TransferWorker::fail(const QFileInfo &source, const QString &targetFolder,
                          TransferErrorKind kind, const QString &detail)
{
    const std::lock_guard lock(m_shared->mutex);
    m_shared->failures.append({{source.absoluteFilePath(), targetFolder}, kind, detail});
    m_shared->dirty = true;
}

void TransferWorker::addDone(qint64 files, qint64 bytes)
{
    const std::lock_guard lock(m_shared->mutex);
    m_shared->doneFiles += files;
    m_shared->doneBytes += bytes;
    m_shared->dirty = true;
}

void TransferWorker::addTotal(qint64 files, qint64 bytes)
{
    const std::lock_guard lock(m_shared->mutex);
    m_shared->totalFiles += files;
    m_shared->totalBytes += bytes;
    m_shared->dirty = true;
}

void TransferWorker::published(const QString &name, int depth)
{
    if (depth != 0)
        return;
    const std::lock_guard lock(m_shared->mutex);
    m_shared->publishedNames.append(name);
    m_shared->dirty = true;
}

void TransferWorker::setCurrent(const QString &path)
{
    const std::lock_guard lock(m_shared->mutex);
    m_shared->currentFile = path;
    m_shared->dirty = true;
}

void TransferWorker::removeQuietly(const QString &path)
{
    if (existsAt(QFileInfo(path)))
        m_fs->removeFile(path, nullptr);
}

} // namespace duo::core::transfers_detail
