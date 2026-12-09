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

constexpr qint64 k4GiB = 4LL * 1024 * 1024 * 1024; // FAT32 holds files up to 4 GiB - 1 byte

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
    // One mode per item: a move on one volume is a rename. Then the counting pass classifies
    // every object (design section 1).
    QList<Mode> modes;
    QList<Volumes> volumes;
    QList<bool> selves; // the item is in the target folder already (by identity, not by path)
    QHash<QString, Index> targets; // the indexes of the task's target folders
    for (const TransferItem &item : std::as_const(m_items)) {
        Mode mode = Mode::Copy;
        if (m_kind == TransferKind::Move) {
            const QString sourceVolume = m_fs->volumeId(QFileInfo(item.source).absolutePath());
            const bool sameVolume = !sourceVolume.isEmpty()
                                    && sourceVolume == m_fs->volumeId(item.targetFolder);
            mode = sameVolume ? Mode::Rename : Mode::CopyThenRemove;
        }
        modes.append(mode);
        m_volumes = volumesOf(item);
        volumes.append(m_volumes);
        const QFileInfo source(item.source);
        // The folder it is in, under another path or the same one: nothing to do (A1).
        selves.append(sameObject(source.absolutePath(), item.targetFolder));
        if (selves.last()) {
            const Counts counts = selfCounts(source, mode);
            m_totals.files += counts.files;
            m_totals.bytes += counts.bytes;
            continue;
        }
        if (!targets.contains(item.targetFolder))
            targets.insert(item.targetFolder, indexOf(item.targetFolder));
        plan(source, item.targetFolder, targets.value(item.targetFolder), mode);
        if (m_cancelled)
            break;
    }

    std::optional<TransferProblem> problem;
    if (!m_cancelled) // what a FAT32 target refuses anyway needs no space
        problem = checkBeforeStart(std::max<qint64>(0, m_neededBytes - m_unwritableBytes));
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->totalFiles = m_totals.files;
        m_shared->totalBytes = m_totals.bytes;
        m_shared->countsObjects = modes.contains(Mode::Rename);
        m_shared->counting = false;
        m_shared->dirty = true;
        if (problem) {
            m_shared->problem = problem;
            m_shared->state = TransferState::Failed;
            m_shared->finished = true;
            return;
        }
        // The one question, at once: everything else goes on while it waits (section 2).
        if (!m_question.files.isEmpty() && !m_cancelled)
            m_shared->question = m_question;
    }

    targets.clear(); // read again: the counting may have taken a while
    for (qsizetype i = 0; i < m_items.size() && !m_cancelled; ++i) {
        const TransferItem &item = m_items[i];
        const QFileInfo source(item.source);
        m_volumes = volumes[i];
        if (selves[i]) {
            const Counts counts = selfCounts(source, modes[i]);
            bump(&TransferShared::sameObject, counts.files);
            addDone(counts.files, counts.bytes);
            continue;
        }
        if (!targets.contains(item.targetFolder))
            targets.insert(item.targetFolder, indexOf(item.targetFolder));
        processItem(source, item.targetFolder, source.fileName(), modes[i], 0,
                    targets.value(item.targetFolder));
    }
    if (!m_cancelled && !m_waiting.isEmpty())
        settle();
    if (!m_cancelled)
        removeEmptiedFolders();

    const std::lock_guard lock(m_shared->mutex);
    m_shared->question.reset();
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
        const TransferState before = m_shared->state;
        m_shared->state = TransferState::Paused;
        m_shared->dirty = true;
        m_shared->wake.wait(lock, [this] {
            return !m_shared->pauseRequested || m_shared->cancelRequested;
        });
        m_shared->state = before;
        m_shared->dirty = true;
    }
    if (m_shared->cancelRequested)
        m_cancelled = true;
    return !m_cancelled;
}

TransferWorker::Index TransferWorker::indexOf(const QString &folder)
{
    Index index;
    const Qt::CaseSensitivity cs = platform::defaultPathCaseSensitivity(folder);
    for (const QFileInfo &entry : childrenOf(folder))
        index.insert(nameKey(entry.fileName(), cs), entry);
    return index;
}

std::optional<QFileInfo> TransferWorker::find(const Index &index, const QString &folder,
                                              const QString &name) const
{
    const auto it = index.find(nameKey(name, platform::defaultPathCaseSensitivity(folder)));
    if (it == index.end())
        return std::nullopt;
    // Taken since the index was read? Then it is still there; gone since? Then the name is free.
    const QFileInfo fresh(it->absoluteFilePath());
    if (!existsAt(fresh))
        return std::nullopt;
    return fresh;
}

TransferWorker::Kind TransferWorker::classify(const QFileInfo &source, const QFileInfo &existing)
{
    const bool sourceIsFolder = isRealFolder(source);
    const bool existingIsFolder = isRealFolder(existing);
    // One object under two paths: a folder reached through an alias, a link to the other
    // side. Replacing or moving it would delete the only copy (A1). Asked where it can be,
    // so plain files cost nothing more.
    if (((sourceIsFolder && existingIsFolder) || isLink(source) || isLink(existing))
        && sameObject(source.absoluteFilePath(), existing.absoluteFilePath()))
        return Kind::Self;
    if (sourceIsFolder && existingIsFolder)
        return Kind::Merge;
    if (sourceIsFolder != existingIsFolder)
        return Kind::Clash;
    // The same time to the coarser precision of the two volumes (A4).
    if (sizeOf(source) == sizeOf(existing)
        && compareTimes(modifiedUtcOf(source), modifiedUtcOf(existing), m_volumes.precision) == 0)
        return Kind::Same;
    return Kind::Different;
}

bool TransferWorker::sameObject(const QString &a, const QString &b)
{
    const std::optional<platform::FileIdentity> first = m_fs->fileIdentity(a);
    if (!first)
        return false;
    const std::optional<platform::FileIdentity> second = m_fs->fileIdentity(b);
    return second && *first == *second;
}

TransferWorker::Volumes TransferWorker::volumesOf(const TransferItem &item)
{
    const auto typeOf = [this](const QString &folder) {
        auto it = m_fileSystems.find(folder);
        if (it == m_fileSystems.end())
            it = m_fileSystems.insert(folder, m_fs->fileSystemType(folder));
        return *it;
    };
    const QString from = typeOf(QFileInfo(item.source).absolutePath());
    const QString to = typeOf(item.targetFolder);
    Volumes volumes;
    volumes.precision = coarser(timePrecisionOf(from), timePrecisionOf(to));
    volumes.fat32Target = isFat32(to);
    return volumes;
}

TransferWorker::Counts TransferWorker::selfCounts(const QFileInfo &source, Mode mode)
{
    if (mode == Mode::Rename)
        return {1, 0};
    return countTree(source);
}

TransferWorker::Counts TransferWorker::countTree(const QFileInfo &info)
{
    if (isLink(info))
        return {1, 0};
    if (!isFolder(info)) {
        const qint64 size = existsAt(info) ? sizeOf(info) : 0;
        if (m_volumes.fat32Target && size >= k4GiB)
            m_unwritableBytes += size;
        return {1, size};
    }
    // Folder by folder, never into a link: QDirIterator::Subdirectories goes into junctions,
    // and the files behind a link are not the task's own (020-fix-9, A3).
    Counts counts;
    QStringList folders{info.absoluteFilePath()};
    while (!folders.isEmpty()) {
        QDirIterator it(folders.takeLast(), kAllEntries);
        while (it.hasNext()) {
            const QFileInfo entry = it.nextFileInfo();
            if (isLink(entry)) {
                ++counts.files;
            } else if (isFolder(entry)) {
                folders.append(entry.absoluteFilePath());
            } else {
                ++counts.files;
                const qint64 size = sizeOf(entry);
                counts.bytes += size;
                if (m_volumes.fat32Target && size >= k4GiB)
                    m_unwritableBytes += size;
            }
            if (++m_steps >= 1000) {
                m_steps = 0;
                if (!checkpoint())
                    return counts;
            }
        }
    }
    return counts;
}

void TransferWorker::plan(const QFileInfo &source, const QString &targetFolder, const Index &index,
                          Mode mode)
{
    if (++m_steps >= 1000) {
        m_steps = 0;
        if (!checkpoint())
            return;
    }
    const auto add = [this](Counts counts, bool written) {
        m_totals.files += counts.files;
        m_totals.bytes += counts.bytes;
        if (written)
            m_neededBytes += counts.bytes;
    };
    const std::optional<QFileInfo> existing = find(index, targetFolder, source.fileName());
    if (!existing) { // new: a move on one volume is one rename, no walk
        add(mode == Mode::Rename ? Counts{1, 0} : countTree(source), mode != Mode::Rename);
        return;
    }
    switch (classify(source, *existing)) {
    case Kind::New:
        break;
    case Kind::Self:
        add(selfCounts(source, mode), false);
        return;
    case Kind::Same:
        add({1, mode == Mode::Rename ? 0 : sizeOf(source)}, false);
        ++m_question.sameFiles;
        return;
    case Kind::Merge: {
        ++m_question.mergedFolders;
        const QString inside = existing->absoluteFilePath();
        const Index inner = indexOf(inside);
        for (const QFileInfo &child : childrenOf(source.absoluteFilePath())) {
            plan(child, inside, inner, mode);
            if (m_cancelled)
                return;
        }
        return;
    }
    case Kind::Clash:
        add(mode == Mode::Rename ? Counts{1, 0} : countTree(source), mode != Mode::Rename);
        return;
    case Kind::Different: {
        TransferConflict conflict;
        conflict.source = source.absoluteFilePath();
        conflict.targetPath = existing->absoluteFilePath();
        conflict.incoming = sideOf(source);
        conflict.existing = sideOf(*existing);
        m_question.files.append(conflict);
        const bool rename = mode == Mode::Rename;
        add({1, rename ? 0 : conflict.incoming.size}, false);
        // "Нові" frees what it replaces (design section 6); FAT32 refuses 4 GiB anyway.
        if (!rename && !(m_volumes.fat32Target && conflict.incoming.size >= k4GiB))
            m_neededBytes += std::max<qint64>(0, conflict.incoming.size - conflict.existing.size);
        return;
    }
    }
}

std::optional<TransferProblem> TransferWorker::checkBeforeStart(qint64 neededBytes)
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
        // Real paths on both sides: a junction or link into the source is the source (A2).
        if (isRealFolder(source)
            && isWithin(m_fs->realPath(item.targetFolder), m_fs->realPath(item.source))) {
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
                                 const QString &name, Mode mode, int depth, const Index &index)
{
    if (!checkpoint())
        return;
    if (!existsAt(source)) {
        fail(source, targetFolder, TransferErrorKind::SourceMissing, {});
        addDone(1, 0);
        return;
    }
    const std::optional<QFileInfo> existing = find(index, targetFolder, name);
    if (!existing) {
        write(source, targetFolder, name, mode, depth);
        return;
    }
    switch (classify(source, *existing)) {
    case Kind::New:
        break;
    case Kind::Self: {
        const Counts counts = selfCounts(source, mode);
        bump(&TransferShared::sameObject, counts.files);
        addDone(counts.files, counts.bytes);
        return;
    }
    case Kind::Same:
        sameFile(source, targetFolder, mode);
        return;
    case Kind::Merge:
        mergeFolder(source, targetFolder, existing->absoluteFilePath(), mode, depth);
        return;
    case Kind::Clash: // never replaced: the incoming one gets " (2)"
        bump(&TransferShared::savedAsNumbered);
        write(source, targetFolder, keepBothName(targetFolder, name, isRealFolder(source)), mode,
              depth);
        return;
    case Kind::Different:
        m_waiting.append({source, targetFolder, *existing, mode, depth, m_volumes});
        return;
    }
}

void TransferWorker::write(const QFileInfo &source, const QString &targetFolder,
                           const QString &name, Mode mode, int depth)
{
    if (mode == Mode::Rename)
        renameNew(source, targetFolder, name, depth);
    else if (isLink(source))
        copyLink(source, targetFolder, name, mode, false, depth);
    else if (isFolder(source))
        copyFolder(source, targetFolder, name, mode, depth);
    else
        copyFile(source, targetFolder, name, mode, false, depth);
}

void TransferWorker::renameNew(const QFileInfo &source, const QString &targetFolder,
                               const QString &name, int depth)
{
    setCurrent(source.absoluteFilePath());
    QString detail;
    // A whole folder renamed counts as one folder; its files are not counted (020-fix-11).
    // Asked before the rename: afterwards the source path is gone.
    const bool folder = isRealFolder(source);
    if (m_fs->rename(source.absoluteFilePath(), QDir(targetFolder).filePath(name), &detail)) {
        bump(folder ? &TransferShared::copiedFolders : &TransferShared::copiedFiles);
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
        copyFolder(source, targetFolder, name, Mode::CopyThenRemove, depth);
    else
        copyFile(source, targetFolder, name, Mode::CopyThenRemove, false, depth);
}

void TransferWorker::mergeFolder(const QFileInfo &source, const QString &targetFolder,
                                 const QString &existing, Mode mode, int depth)
{
    const Index inner = indexOf(existing);
    for (const QFileInfo &child : childrenOf(source.absoluteFilePath())) {
        processItem(child, existing, child.fileName(), mode, depth + 1, inner);
        if (m_cancelled)
            return;
    }
    if (depth == 0)
        published(QFileInfo(existing).fileName(), depth);
    // A move: the source folder goes at the end, when everything in it went (section 5).
    if (mode != Mode::Copy)
        m_emptied.append({source.absoluteFilePath(), targetFolder, mode});
}

void TransferWorker::sameFile(const QFileInfo &source, const QString &targetFolder, Mode mode)
{
    const qint64 bytes = mode == Mode::Rename ? 0 : sizeOf(source);
    if (mode == Mode::Copy) { // nothing to do: it is there already
        bump(&TransferShared::alreadyThere);
        addDone(1, bytes);
        return;
    }
    // A move: the same file is there, so the source goes and the file counts as moved.
    QString detail;
    if (m_fs->removeFile(source.absoluteFilePath(), &detail))
        bump(&TransferShared::copiedFiles);
    else
        fail(source, targetFolder, TransferErrorKind::CannotRemoveMovedFile, detail);
    addDone(1, bytes);
}

void TransferWorker::copyFolder(const QFileInfo &source, const QString &targetFolder,
                                const QString &name, Mode mode, int depth)
{
    const QString target = QDir(targetFolder).filePath(name);
    QString detail;
    if (!m_fs->createFolder(target, &detail)) {
        fail(source, targetFolder, TransferErrorKind::CannotCreateFolder, detail);
        const Counts skipped = countTree(source);
        addDone(skipped.files, skipped.bytes);
        return;
    }
    bump(&TransferShared::copiedFolders);
    if (depth == 0)
        published(name, depth);
    const Index empty; // a new folder: everything inside is new
    for (const QFileInfo &child : childrenOf(source.absoluteFilePath())) {
        processItem(child, target, child.fileName(), mode, depth + 1, empty);
        if (m_cancelled)
            break;
    }
    m_fs->copyFolderMetadata(source.absoluteFilePath(), target);
    if (!m_cancelled && mode == Mode::CopyThenRemove)
        m_emptied.append({source.absoluteFilePath(), targetFolder, mode});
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
    // FAT32 holds no file of 4 GiB or more: refused before a byte is written (A5).
    if (m_volumes.fat32Target && sizeOf(source) >= k4GiB) {
        fail(source, targetFolder, TransferErrorKind::TooLargeForFat32, {});
        addDone(1, sizeOf(source));
        return;
    }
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

std::optional<ConflictAnswer> TransferWorker::waitForAnswer()
{
    std::unique_lock lock(m_shared->mutex);
    if (!m_shared->answer && !m_shared->question) {
        // The counting found no different file, but one turned up since: ask now.
        TransferQuestion late = m_question;
        late.files.clear();
        for (const Waiting &waiting : std::as_const(m_waiting)) {
            TransferConflict conflict;
            conflict.source = waiting.source.absoluteFilePath();
            conflict.targetPath = waiting.existing.absoluteFilePath();
            conflict.incoming = sideOf(waiting.source);
            conflict.existing = sideOf(waiting.existing);
            late.files.append(conflict);
        }
        m_question = late;
        m_shared->question = late;
    }
    if (!m_shared->answer.has_value()) {
        m_shared->state = TransferState::DecisionNeeded; // only the different files are left
        m_shared->currentFile.clear();
        m_shared->dirty = true;
        m_shared->wake.wait(lock, [this] {
            return m_shared->answer.has_value() || m_shared->cancelRequested;
        });
        m_shared->state = TransferState::Running;
        m_shared->dirty = true;
    }
    if (m_shared->cancelRequested) {
        m_cancelled = true;
        return std::nullopt;
    }
    return std::exchange(m_shared->answer, std::nullopt);
}

void TransferWorker::settle()
{
    const std::optional<ConflictAnswer> answer = waitForAnswer();
    if (!answer)
        return;
    QHash<QString, KeepVersions> rows;
    if (answer->outcome == ConflictOutcome::PerFile) {
        for (qsizetype i = 0; i < m_question.files.size() && i < answer->perFile.size(); ++i)
            rows.insert(m_question.files[i].source, answer->perFile[i]);
    }
    for (const Waiting &waiting : std::as_const(m_waiting)) {
        if (!checkpoint())
            return;
        m_volumes = waiting.volumes;
        KeepVersions keep;
        switch (answer->outcome) {
        case ConflictOutcome::Incoming:
            keep.incoming = true;
            break;
        case ConflictOutcome::Existing:
            keep.existing = true;
            break;
        case ConflictOutcome::Newer: {
            // Equal times (to the precision): nothing is lost by keeping what is there. Exactly
            // one hour apart on FAT or exFAT, the same size: a daylight-saving shift, maybe the
            // same file; never replaced by itself (A4).
            const QDateTime in = modifiedUtcOf(waiting.source);
            const QDateTime there = modifiedUtcOf(waiting.existing);
            const bool shifted = sizeOf(waiting.source) == sizeOf(waiting.existing)
                                 && isHourShift(in, there, waiting.volumes.precision);
            if (!shifted && compareTimes(in, there, waiting.volumes.precision) > 0)
                keep.incoming = true;
            else
                keep.existing = true;
            break;
        }
        case ConflictOutcome::Both:
            keep.incoming = keep.existing = true;
            break;
        case ConflictOutcome::PerFile: // a file not in the list: the existing one stays
            keep = rows.value(waiting.source.absoluteFilePath());
            break;
        }
        settleOne(waiting, keep);
    }
}

void TransferWorker::settleOne(const Waiting &waiting, KeepVersions keep)
{
    const QFileInfo &source = waiting.source;
    const QString name = source.fileName();
    if (keep.incoming && keep.existing) { // both: the incoming one as "name (2).ext"
        bump(&TransferShared::savedAsNumbered);
        write(source, waiting.targetFolder, keepBothName(waiting.targetFolder, name, false),
              waiting.mode, waiting.depth);
        return;
    }
    if (keep.incoming) { // the new version replaces the existing one (also a read-only one)
        const QString existingName = waiting.existing.fileName();
        if (waiting.mode == Mode::Rename) {
            setCurrent(source.absoluteFilePath());
            QString detail;
            if (m_fs->replace(source.absoluteFilePath(), waiting.existing.absoluteFilePath(), &detail)) {
                bump(&TransferShared::copiedFiles);
                published(existingName, waiting.depth);
            } else {
                fail(source, waiting.targetFolder, TransferErrorKind::CannotReplace, detail);
            }
            addDone(1, 0);
        } else if (isLink(source)) {
            copyLink(source, waiting.targetFolder, existingName, waiting.mode, true, waiting.depth);
        } else {
            copyFile(source, waiting.targetFolder, existingName, waiting.mode, true, waiting.depth);
        }
        return;
    }
    // The existing version stays. A copy leaves the incoming one alone; a move leaves it in
    // the source (and its folder with it), counted in the result.
    bump(waiting.mode == Mode::Copy ? &TransferShared::keptExisting : &TransferShared::leftInSource);
    addDone(1, waiting.mode == Mode::Rename ? 0 : sizeOf(source));
}

void TransferWorker::removeEmptiedFolders()
{
    for (const Emptied &folder : std::as_const(m_emptied)) {
        if (!QDir(folder.path).isEmpty())
            continue; // something stayed in it: counted already (left, skipped or failed)
        QString detail;
        if (!m_fs->removeFolder(folder.path, &detail))
            fail(QFileInfo(folder.path), folder.targetFolder,
                 folder.mode == Mode::Rename ? TransferErrorKind::CannotRemoveMovedFolder
                                             : TransferErrorKind::CannotRemoveSource,
                 detail);
    }
}

void TransferWorker::bump(qint64 TransferShared::*counter, qint64 by)
{
    const std::lock_guard lock(m_shared->mutex);
    m_shared.get()->*counter += by;
    m_shared->dirty = true;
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
