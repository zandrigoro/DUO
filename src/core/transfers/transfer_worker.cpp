#include "transfer_worker.h"

#include "transfer_files.h"
#include "duo/core/actions/item_name.h"
#include "duo/core/platform/path_case.h"
#include "duo/core/transfers/transfer_names.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QTimeZone>

#include <algorithm>

namespace duo::core::transfers_detail {

namespace {

constexpr qint64 k4GiB = 4LL * 1024 * 1024 * 1024; // FAT32 holds files up to 4 GiB - 1 byte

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

} // namespace

bool TransferShared::checkpoint()
{
    std::unique_lock lock(mutex);
    if (pauseRequested && !cancelRequested) {
        const TransferState before = state;
        state = TransferState::Paused;
        dirty = true;
        wake.wait(lock, [this] { return !pauseRequested || cancelRequested; });
        state = before;
        dirty = true;
    }
    return !cancelRequested;
}

QList<TransferItem> itemsToRetry(const QList<TransferFailure> &failures)
{
    QList<TransferItem> items;
    QMultiHash<QString, qsizetype> known; // by source: the places in `items`
    for (const TransferFailure &failure : failures) {
        const TransferItem &item = failure.item;
        const auto [first, last] = std::as_const(known).equal_range(item.source);
        if (std::any_of(first, last, [&](qsizetype at) { return items[at] == item; }))
            continue;
        known.insert(item.source, items.size());
        items.append(item);
    }
    return items;
}

std::optional<QString> Clouds::downloadsFrom(platform::TransferFileSystem &fs, const QFileInfo &file)
{
    if (!fs.isCloudOnly(file.absoluteFilePath()))
        return std::nullopt;
    const QString folder = file.absolutePath();
    auto name = m_names.find(folder);
    if (name == m_names.end())
        name = m_names.insert(folder, fs.cloudName(folder));
    return *name;
}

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
    QList<bool> selves; // the item is in the target folder already (by identity, not by path)
    QHash<QString, Index> targets; // the indexes of the task's target folders
    ConflictFolder direct;         // the files chosen directly into the target folder (3.3)
    QList<TransferConflict> directFiles;
    QList<std::pair<ConflictFolder, QList<TransferConflict>>> merged; // waiting folders
    QList<qsizetype> mergedItems; // the item of each of them
    QList<std::pair<ConflictFolder, qsizetype>> identical; // merges with nothing different or new
    for (qsizetype i = 0; i < m_items.size(); ++i) {
        const TransferItem &item = m_items[i];
        const Mode mode = modeOf(item);
        m_modes.append(mode);
        m_volumes = volumesOf(item);
        m_itemVolumes.append(m_volumes);
        m_itemFolder.append(-1);
        const Counts totalsBefore = m_totals;
        const Objects objectsBefore = m_objects;
        const QFileInfo source(item.source);
        // The folder it is in, under another path or the same one: nothing to do (A1).
        selves.append(!item.beside && isSameFolder(source.absolutePath(), item.targetFolder));
        m_intoItself.append(isIntoItself(item));
        if (m_intoItself.last()) { // not walked: one object, with its reason (024-fix-2)
            ++m_rowFolders;
            ++m_objects.folders;
        } else if (item.beside) { // always something new: compared with nothing (task 024)
            m_besideItems.insert(source.absoluteFilePath(), item);
            plan(source, item.targetFolder, {}, mode, direct, directFiles);
        } else if (selves.last()) {
            const Counts counts = selfCounts(source, mode);
            addToRow(source, mode, counts);
            m_totals.files += counts.files;
            m_totals.bytes += counts.bytes;
            const Objects objects = selfObjects(source, mode);
            m_objects.files += objects.files;
            m_objects.folders += objects.folders;
        } else {
            if (!targets.contains(item.targetFolder))
                targets.insert(item.targetFolder, indexOf(item.targetFolder));
            const Index &index = targets[item.targetFolder];
            // A chosen folder that merges into an existing one is a place of its own: when a
            // different file is inside, it waits as a whole (section 2).
            const std::optional<QFileInfo> existing = find(index, item.targetFolder, source.fileName());
            if (existing && !isSpecial(source) && classify(source, *existing) == Kind::Merge) {
                ConflictFolder folder;
                folder.source = source.absoluteFilePath();
                folder.targetPath = existing->absoluteFilePath();
                folder.separateName = keepBothName(item.targetFolder, source.fileName(), true);
                QList<TransferConflict> files;
                plan(source, item.targetFolder, index, mode, folder, files);
                if (!files.isEmpty()) {
                    folder.existingFiles = objectsIn(*existing).files;
                    merged.append({folder, files});
                    mergedItems.append(i);
                } else if (folder.sameFiles > 0) {
                    identical.append({folder, i});
                }
            } else {
                if (direct.targetPath.isEmpty())
                    direct.targetPath = item.targetFolder;
                plan(source, item.targetFolder, index, mode, direct, directFiles);
            }
        }
        m_itemTotals.append({m_totals.files - totalsBefore.files, m_totals.bytes - totalsBefore.bytes, 0, 0});
        m_itemObjects.append({m_objects.files - objectsBefore.files,
                              m_objects.folders - objectsBefore.folders});
        if (m_cancelled)
            break;
    }

    // The question: the files chosen directly first, then each waiting folder (3.3, 3.4).
    if (!directFiles.isEmpty()) {
        direct.firstFile = 0;
        direct.fileCount = directFiles.size();
        m_directFolder = 0;
        m_question.folders.append(direct);
        m_question.files.append(directFiles);
    }
    for (qsizetype m = 0; m < merged.size(); ++m) {
        ConflictFolder folder = merged[m].first;
        folder.firstFile = m_question.files.size();
        folder.fileCount = merged[m].second.size();
        m_itemFolder[mergedItems[m]] = static_cast<int>(m_question.folders.size());
        m_question.folders.append(folder);
        m_question.files.append(merged[m].second);
        m_pending.append(folder.source);
    }
    // A copy that would do nothing, because all of it is there already, asks too (task 024).
    if (m_kind == TransferKind::Copy && m_question.files.isEmpty() && !identical.isEmpty()
        && m_objects.total() - m_intoItself.count(true) == m_question.sameFiles + m_emptyThere) {
        m_question.identical = true;
        for (const auto &[folder, item] : std::as_const(identical)) {
            m_itemFolder[item] = static_cast<int>(m_question.folders.size());
            m_question.folders.append(folder);
            m_pending.append(folder.source);
        }
    }
    if (!m_items.isEmpty())
        m_question.trash = m_itemVolumes.value(0).trash;
    describeQuestion(m_question);

    std::optional<TransferProblem> problem;
    if (!m_cancelled)
        problem = checkBeforeStart(m_neededBytes);
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->totalFiles = m_totals.files;
        m_shared->totalBytes = m_totals.bytes;
        m_shared->totalObjects = m_objects.total();
        m_shared->folderCount = m_rowFolders;
        m_shared->fileCount = m_rowFiles;
        m_shared->countsObjects = m_modes.contains(Mode::Rename);
        m_shared->counting = false;
        m_shared->dirty = true;
        if (problem) {
            m_shared->problem = problem;
            m_shared->state = TransferState::Failed;
            m_shared->finished = true;
            return;
        }
        // The one question, at once: everything else goes on while it waits (section 2).
        if (m_question.asks() && !m_cancelled)
            m_shared->question = m_question;
    }

    targets.clear(); // read again: the counting may have taken a while
    for (qsizetype i = 0; i < m_items.size() && !m_cancelled; ++i) {
        const TransferItem &item = m_items[i];
        const QFileInfo source(item.source);
        m_volumes = m_itemVolumes[i];
        if (m_intoItself[i]) {
            record(ResultGroup::IntoItself, source.absoluteFilePath(), 0, 1);
            continue;
        }
        if (selves[i]) {
            const Counts counts = selfCounts(source, m_modes[i]);
            const Objects objects = selfObjects(source, m_modes[i]);
            bump(&TransferShared::sameObject, counts.files);
            record(ResultGroup::SamePlace, source.absoluteFilePath(), objects.files, objects.folders);
            addDone(counts.files, counts.bytes);
            continue;
        }
        if (m_itemFolder[i] >= 0)
            continue; // waits as a whole for the answer
        if (item.beside) {
            processItem(source, item.targetFolder, besideName(item, source), m_modes[i], 0, {});
            continue;
        }
        if (!targets.contains(item.targetFolder))
            targets.insert(item.targetFolder, indexOf(item.targetFolder));
        processItem(source, item.targetFolder, source.fileName(), m_modes[i], 0,
                    targets.value(item.targetFolder));
    }
    if (!m_cancelled && (!m_waiting.isEmpty() || m_itemFolder.count(-1) != m_itemFolder.size()))
        settle();
    if (!m_cancelled)
        removeEmptiedFolders();

    const QList<TransferItem> toRetry = itemsToRetry(m_shared->failures); // written by this thread only
    const std::lock_guard lock(m_shared->mutex);
    qint64 counted = 0;
    for (const ResultGroupInfo &group : std::as_const(m_shared->groups))
        counted += group.objects();
    if (m_cancelled) { // what was not done
        ResultGroupInfo &cancelled = m_shared->groups[size_t(ResultGroup::Cancelled)];
        cancelled.files += std::max<qint64>(0, m_shared->totalObjects - counted);
        cancelled.paths.append(m_pending);
    } else if (m_vanished) {
        m_shared->totalObjects = counted; // a source went away: count what there was
    } else {
        // Every object is in exactly one group (design section 7).
        Q_ASSERT(counted == m_shared->totalObjects);
    }
    m_shared->journal = m_journal;
    m_shared->question.reset();
    m_shared->state = m_cancelled ? TransferState::Cancelled : TransferState::Done;
    m_shared->currentFile.clear();
    m_shared->downloadsFrom.reset();
    m_shared->toRetry = toRetry;
    m_shared->finished = true;
    m_shared->dirty = true;
}

bool TransferWorker::checkpoint()
{
    if (m_cancelled)
        return false;
    m_cancelled = !m_shared->checkpoint();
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
    const std::pair folders{QFileInfo(item.source).absolutePath(), item.targetFolder};
    if (const auto known = m_folderVolumes.constFind(folders); known != m_folderVolumes.constEnd())
        return *known;
    const QString from = m_fs->fileSystemType(folders.first);
    const QString to = m_fs->fileSystemType(folders.second);
    Volumes volumes;
    volumes.precision = coarser(timePrecisionOf(from), timePrecisionOf(to));
    volumes.fat32Target = isFat32(to);
    volumes.trash = m_fs->hasTrash(item.targetFolder);
    volumes.names = m_fs->nameRules(item.targetFolder);
    volumes.cluster = m_fs->clusterBytes(item.targetFolder);
    m_folderVolumes.insert(folders, volumes);
    return volumes;
}

bool TransferWorker::isSameFolder(const QString &a, const QString &b)
{
    const std::pair folders{a, b};
    auto it = m_sameFolders.find(folders);
    if (it == m_sameFolders.end())
        it = m_sameFolders.insert(folders, sameObject(a, b));
    return *it;
}

TransferWorker::Mode TransferWorker::modeOf(const TransferItem &item)
{
    if (m_kind != TransferKind::Move)
        return Mode::Copy;
    const auto volumeOf = [this](const QString &folder) {
        auto it = m_volumeIds.find(folder);
        if (it == m_volumeIds.end())
            it = m_volumeIds.insert(folder, m_fs->volumeId(folder));
        return *it;
    };
    const QString from = volumeOf(QFileInfo(item.source).absolutePath());
    return !from.isEmpty() && from == volumeOf(item.targetFolder) ? Mode::Rename : Mode::CopyThenRemove;
}

void TransferWorker::describeQuestion(TransferQuestion &question)
{
    if (question.files.isEmpty())
        return;
    const QFileInfo existing(question.files.first().targetPath);
    question.removable = !question.trash && m_fs->isRemovable(existing.absolutePath());
    if (question.files.size() == 1)
        question.numberedName = keepBothName(existing.absolutePath(),
                                             QFileInfo(question.files.first().source).fileName(), false);
}

void TransferWorker::addToRow(const QFileInfo &source, Mode mode, const Counts &counts)
{
    if (mode == Mode::Rename) {
        ++(isRealFolder(source) ? m_rowFolders : m_rowFiles);
        return;
    }
    m_rowFolders += counts.folders;
    m_rowFiles += counts.files;
}

QString TransferWorker::numbered(const QString &folder, const QString &name, bool isFolder)
{
    const QString result = keepBothName(folder, name, isFolder);
    const std::lock_guard lock(m_shared->mutex);
    m_shared->numberedNames.append(result);
    return result;
}

QString TransferWorker::besideName(const TransferItem &item, const QFileInfo &source) const
{
    if (!item.name.isEmpty() && !existsAt(QFileInfo(QDir(item.targetFolder).filePath(item.name))))
        return item.name;
    return copyName(item.targetFolder, item.name.isEmpty() ? source.fileName() : item.name,
                    isRealFolder(source));
}

TransferWorker::Counts TransferWorker::selfCounts(const QFileInfo &source, Mode mode)
{
    if (mode == Mode::Rename)
        return {1, 0};
    return countTree(source);
}

TransferWorker::Objects TransferWorker::selfObjects(const QFileInfo &source, Mode mode)
{
    if (mode == Mode::Rename)
        return isRealFolder(source) ? Objects{0, 1} : Objects{1, 0};
    return objectsIn(source);
}

TransferWorker::Objects TransferWorker::objectsIn(const QFileInfo &info)
{
    if (isLink(info) || !isFolder(info))
        return {1, 0};
    Objects objects;
    QStringList folders{info.absoluteFilePath()};
    while (!folders.isEmpty()) {
        bool empty = true;
        for (const QDirListing::DirEntry &found : entriesOf(folders.takeLast())) {
            const QFileInfo entry = found.fileInfo();
            empty = false;
            if (isRealFolder(entry))
                folders.append(entry.absoluteFilePath());
            else
                ++objects.files;
        }
        if (empty)
            ++objects.folders;
    }
    return objects;
}

bool TransferWorker::isSpecial(const QFileInfo &info)
{
    // QFileInfo already knows the type, so the Platform layer is asked only about the few
    // that are neither file, folder nor link.
    if (isShortcut(info) || info.isFile() || info.isDir() || isLink(info) || !info.exists())
        return false;
    return m_fs->isSpecialFile(info.absoluteFilePath());
}

TransferWorker::Counts TransferWorker::countTree(const QFileInfo &info)
{
    if (isLink(info))
        return {1, 0};
    // What the target refuses (a bad name, 4 GiB on FAT32) needs no space.
    const auto isAllowed = [this](const QFileInfo &entry) {
        return isNameAllowed(entry.fileName(), m_volumes.names);
    };
    const auto neededFor = [this](qint64 size) { // each file leaves a part of its last cluster empty
        return size == 0 || (m_volumes.fat32Target && size >= k4GiB) ? 0 : size + m_volumes.cluster;
    };
    if (!isFolder(info)) {
        const qint64 size = existsAt(info) && !isSpecial(info) ? sizeOf(info) : 0;
        return {1, size, 0, 0, isAllowed(info) ? neededFor(size) : 0};
    }
    // Folder by folder, never into a link: QDirIterator::Subdirectories goes into junctions,
    // and the files behind a link are not the task's own (020-fix-9, A3).
    Counts counts;
    QList<std::pair<QString, bool>> folders{{info.absoluteFilePath(), isAllowed(info)}};
    while (!folders.isEmpty()) {
        ++counts.folders;
        const auto [path, allowed] = folders.takeLast();
        bool empty = true;
        for (const QDirListing::DirEntry &found : entriesOf(path)) {
            const QFileInfo entry = found.fileInfo();
            empty = false;
            if (isLink(entry) || isSpecial(entry)) {
                ++counts.files;
            } else if (isFolder(entry)) {
                folders.append({entry.absoluteFilePath(), allowed && isAllowed(entry)});
            } else {
                ++counts.files;
                const qint64 size = sizeOf(entry);
                counts.bytes += size;
                if (allowed && isAllowed(entry))
                    counts.needed += neededFor(size);
            }
            if (++m_steps >= 1000) {
                m_steps = 0;
                if (!checkpoint())
                    return counts;
            }
        }
        if (empty)
            ++counts.emptyFolders;
    }
    return counts;
}

void TransferWorker::plan(const QFileInfo &source, const QString &targetFolder, const Index &index,
                          Mode mode, ConflictFolder &folder, QList<TransferConflict> &files)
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
            m_neededBytes += counts.needed;
    };
    // What arrives as new (or as "(2)" next to a folder of that name).
    const auto addNew = [&] {
        Counts counts{1, 0, 0};
        Objects objects = isRealFolder(source) ? Objects{0, 1} : Objects{1, 0};
        if (mode != Mode::Rename) {
            counts = countTree(source);
            objects = {counts.files, counts.emptyFolders};
        }
        add(counts, mode != Mode::Rename);
        addToRow(source, mode, counts);
        m_objects.files += objects.files;
        m_objects.folders += objects.folders;
        folder.newFiles += objects.total();
        folder.incomingFiles += counts.files;
        folder.newPaths.append(source.absoluteFilePath());
    };
    if (isSpecial(source)) { // never opened: counted, skipped (020-fix-12)
        add({1, 0, 0}, false);
        ++m_objects.files;
        ++m_rowFiles;
        return;
    }
    const std::optional<QFileInfo> existing = find(index, targetFolder, source.fileName());
    if (!existing) { // new: a move on one volume is one rename, no walk
        addNew();
        return;
    }
    switch (classify(source, *existing)) {
    case Kind::New:
        break;
    case Kind::Self: {
        const Counts counts = selfCounts(source, mode);
        add(counts, false);
        addToRow(source, mode, counts);
        const Objects objects = selfObjects(source, mode);
        m_objects.files += objects.files;
        m_objects.folders += objects.folders;
        return;
    }
    case Kind::Same:
        add({1, mode == Mode::Rename ? 0 : sizeOf(source), 0}, false);
        ++m_objects.files;
        ++m_rowFiles;
        ++m_question.sameFiles;
        ++folder.sameFiles;
        ++folder.incomingFiles;
        return;
    case Kind::Merge: {
        ++m_question.mergedFolders;
        ++m_rowFolders;
        const QString inside = existing->absoluteFilePath();
        const Index inner = indexOf(inside);
        const QFileInfoList children = childrenOf(source.absoluteFilePath());
        if (children.isEmpty()) { // an empty folder that is there already: one object
            ++m_objects.folders;
            ++m_emptyThere;
        }
        for (const QFileInfo &child : children) {
            plan(child, inside, inner, mode, folder, files);
            if (m_cancelled)
                return;
        }
        return;
    }
    case Kind::Clash:
        addNew();
        return;
    case Kind::Different: {
        TransferConflict conflict;
        conflict.source = source.absoluteFilePath();
        conflict.targetPath = existing->absoluteFilePath();
        conflict.incoming = sideOf(source);
        conflict.existing = sideOf(*existing);
        files.append(conflict);
        ++folder.incomingFiles;
        if (!keepFor(ConflictOutcome::Newer, source, *existing, m_volumes).versions.incoming)
            ++folder.existingNewer;
        const bool rename = mode == Mode::Rename;
        add({1, rename ? 0 : conflict.incoming.size, 0}, false);
        ++m_objects.files;
        ++m_rowFiles;
        // "Замінити" frees what it replaces (design section 6); FAT32 refuses 4 GiB anyway.
        if (!rename && !(m_volumes.fat32Target && conflict.incoming.size >= k4GiB))
            m_neededBytes += std::max<qint64>(0, conflict.incoming.size - conflict.existing.size);
        return;
    }
    }
}

bool TransferWorker::isIntoItself(const TransferItem &item) const
{
    // Real paths on both sides: a junction or link into the source is the source (A2).
    return isRealFolder(QFileInfo(item.source))
           && isWithin(m_fs->realPath(item.targetFolder), m_fs->realPath(item.source));
}

std::optional<TransferProblem> TransferWorker::checkBeforeStart(qint64 neededBytes)
{
    QSet<QString> there;
    for (const TransferItem &item : std::as_const(m_items)) {
        if (there.contains(item.targetFolder))
            continue;
        if (!QFileInfo(item.targetFolder).isDir()) {
            TransferProblem problem;
            problem.kind = TransferProblem::Kind::TargetMissing;
            problem.path = item.targetFolder;
            return problem;
        }
        there.insert(item.targetFolder);
    }
    if (!m_items.isEmpty() && !m_intoItself.contains(false)) { // nothing is left to do
        TransferProblem problem;
        problem.kind = TransferProblem::Kind::IntoItself;
        problem.path = m_items.first().source;
        return problem;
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
    // Qt would look at another file: at "a" for "a." on Windows.
    if (!m_fs->isTakenAsWritten(source.absoluteFilePath()) || !m_fs->isTakenAsWritten(targetFolder)) {
        refuseName(source, targetFolder, mode);
        return;
    }
    if (!existsAt(source)) {
        m_vanished = true;
        fail(source, targetFolder, TransferErrorKind::SourceMissing, {});
        addDone(1, 0);
        return;
    }
    if (isSpecial(source)) { // a pipe, socket or device: never opened (020-fix-12)
        recordFile(ResultGroup::NotRegular, source.absoluteFilePath());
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
        const Objects objects = selfObjects(source, mode);
        bump(&TransferShared::sameObject, counts.files);
        record(ResultGroup::SamePlace, source.absoluteFilePath(), objects.files, objects.folders);
        addDone(counts.files, counts.bytes);
        return;
    }
    case Kind::Same:
        sameFile(source, *existing, targetFolder, mode);
        return;
    case Kind::Merge:
        mergeFolder(source, targetFolder, existing->absoluteFilePath(), mode, depth);
        return;
    case Kind::Clash: { // never replaced: the incoming one gets " (2)"
        bump(&TransferShared::savedAsNumbered);
        const ResultGroup before = std::exchange(m_writeGroup, ResultGroup::Numbered);
        write(source, targetFolder, numbered(targetFolder, name, isRealFolder(source)), mode, depth);
        m_writeGroup = before;
        return;
    }
    case Kind::Different: {
        Waiting waiting{source, targetFolder, *existing, mode, depth, m_volumes, m_directFolder};
        if (m_decision) { // a waiting folder, written after the answer: as the answer says
            settleOne(waiting, keepFor(*m_decision, source, *existing, m_volumes));
            return;
        }
        m_waiting.append(waiting);
        m_pending.append(source.absoluteFilePath());
        return;
    }
    }
}

void TransferWorker::refuseName(const QFileInfo &source, const QString &targetFolder, Mode mode)
{
    fail(source, targetFolder, TransferErrorKind::NameNotAllowed, {});
    const Objects objects = selfObjects(source, mode);
    record(ResultGroup::Failed, {}, objects.files, objects.folders);
    const Counts counts = selfCounts(source, mode);
    addDone(counts.files, counts.bytes);
}

void TransferWorker::write(const QFileInfo &source, const QString &targetFolder,
                           const QString &name, Mode mode, int depth)
{
    if (!isNameAllowed(name, m_volumes.names)) {
        refuseName(source, targetFolder, mode);
        return;
    }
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
    const QString target = QDir(targetFolder).filePath(name);
    if (m_fs->rename(source.absoluteFilePath(), target, &detail)) {
        noteMoved(source.absoluteFilePath(), target, folder ? 0 : 1, folder ? 1 : 0);
        bump(folder ? &TransferShared::copiedFolders : &TransferShared::copiedFiles);
        record(m_writeGroup, source.absoluteFilePath(), folder ? 0 : 1, folder ? 1 : 0);
        published(name, depth);
        addDone(1, 0);
        return;
    }
    // Not a rename after all (another volume behind a mount point, a file in use): copy it,
    // then remove the source. Its objects are counted one by one now.
    const Counts counts = countTree(source);
    addTotal(counts.files - 1, counts.bytes);
    addObjects(objectsIn(source).total() - 1);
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
    const QFileInfoList children = childrenOf(source.absoluteFilePath());
    // An empty folder that is there already: nothing to copy (a move removes the source).
    if (children.isEmpty())
        record(mode == Mode::Copy ? ResultGroup::AlreadyThere : ResultGroup::Done,
               source.absoluteFilePath(), 0, 1);
    for (const QFileInfo &child : children) {
        processItem(child, existing, child.fileName(), mode, depth + 1, inner);
        if (m_cancelled)
            return;
    }
    if (depth == 0)
        published(QFileInfo(existing).fileName(), depth);
    // A move: the source folder goes at the end, when everything in it went (section 5).
    if (mode != Mode::Copy)
        m_emptied.append({source.absoluteFilePath(), targetFolder, mode, {}, children.isEmpty()});
}

void TransferWorker::sameFile(const QFileInfo &source, const QFileInfo &existing, const QString &targetFolder,
                              Mode mode)
{
    const qint64 bytes = mode == Mode::Rename ? 0 : sizeOf(source);
    if (mode == Mode::Copy) { // nothing to do: it is there already
        bump(&TransferShared::alreadyThere);
        recordFile(ResultGroup::AlreadyThere, source.absoluteFilePath());
        addDone(1, bytes);
        return;
    }
    // A move: the same file is there, so the source goes and the file counts as moved.
    DoneObject gone{DoneObject::Kind::Gone, source.absoluteFilePath(), existing.absoluteFilePath()};
    gone.stamp = stampOf(gone.path);
    gone.fromStamp = stampOf(gone.from);
    gone.files = 1;
    QString detail;
    if (m_fs->removeFile(source.absoluteFilePath(), &detail)) {
        m_journal.append(gone);
        bump(&TransferShared::copiedFiles);
        recordFile(ResultGroup::SameRemoved, source.absoluteFilePath());
    } else {
        fail(source, targetFolder, TransferErrorKind::CannotRemoveMovedFile, detail);
    }
    addDone(1, bytes);
}

void TransferWorker::copyFolder(const QFileInfo &source, const QString &targetFolder,
                                const QString &name, Mode mode, int depth)
{
    const QString target = QDir(targetFolder).filePath(name);
    QString detail;
    if (!m_fs->createFolder(target, &detail)) {
        const Objects objects = objectsIn(source);
        fail(source, targetFolder, TransferErrorKind::CannotCreateFolder, detail);
        // Everything inside stays behind with it.
        record(ResultGroup::Failed, {}, objects.files, objects.folders);
        const Counts skipped = countTree(source);
        addDone(skipped.files, skipped.bytes);
        return;
    }
    bump(&TransferShared::copiedFolders);
    if (depth == 0)
        published(name, depth);
    const QFileInfoList children = childrenOf(source.absoluteFilePath());
    if (children.isEmpty()) // an empty folder is one object
        record(m_writeGroup, source.absoluteFilePath(), 0, 1);
    DoneObject made{DoneObject::Kind::MadeFolder, QFileInfo(target).absoluteFilePath()};
    if (mode != Mode::Copy)
        made.from = source.absoluteFilePath();
    made.folders = children.isEmpty() ? 1 : 0;
    m_journal.append(made);
    const Index empty; // a new folder: everything inside is new
    for (const QFileInfo &child : children) {
        processItem(child, target, child.fileName(), mode, depth + 1, empty);
        if (m_cancelled)
            break;
    }
    m_fs->copyFolderMetadata(source.absoluteFilePath(), target);
    if (!m_cancelled && mode == Mode::CopyThenRemove)
        m_emptied.append({source.absoluteFilePath(), targetFolder, mode, made.path});
}

void TransferWorker::copyLink(const QFileInfo &source, const QString &targetFolder,
                              const QString &name, Mode mode, bool replace, int depth)
{
    setCurrent(source.absoluteFilePath());
    const QString target = QDir(targetFolder).filePath(name);
    QString detail;
    ReplacedFile replaced;
    bool ok = false;
    if (replace) {
        const QString temporary = temporaryPath(targetFolder, name);
        ok = m_fs->copySymbolicLink(source.absoluteFilePath(), temporary, &detail);
        const std::optional<TransferErrorKind> stays = ok ? putAway(target, &detail, replaced) : std::nullopt;
        if (stays) {
            fail(source, targetFolder, *stays, detail, removeUnfinished(*m_fs, temporary, true));
            addDone(1, 0);
            return;
        }
        const bool published = ok && (m_volumes.trash ? m_fs->rename(temporary, target, &detail)
                                                       : m_fs->replace(temporary, target, &detail));
        if (ok && !published) {
            fail(source, targetFolder, TransferErrorKind::CannotReplace, detail,
                 removeUnfinished(*m_fs, temporary, true));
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
    noteCopied(source, target, replaced);
    if (mode == Mode::CopyThenRemove && !m_fs->removeFile(source.absoluteFilePath(), &detail)) {
        fail(source, targetFolder, TransferErrorKind::CannotRemoveSource, detail);
    } else {
        if (mode == Mode::CopyThenRemove)
            m_journal.last().kind = DoneObject::Kind::Moved;
        recordFile(replace ? replacedGroup() : m_writeGroup, source.absoluteFilePath());
    }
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
    setCurrent(source.absoluteFilePath(), m_clouds.downloadsFrom(*m_fs, source));
    const QString target = QDir(targetFolder).filePath(name);
    const QString temporary = temporaryPath(targetFolder, name);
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
    const auto failCopy = [&](TransferErrorKind kind, const QString &why) {
        fail(source, targetFolder, kind, why, removeUnfinished(*m_fs, temporary, result.created));
        finish();
    };

    switch (result.status) {
    case platform::CopyStatus::Copied:
        break;
    case platform::CopyStatus::Cancelled:
        removeUnfinished(*m_fs, temporary, result.created);
        m_cancelled = true;
        return;
    case platform::CopyStatus::ReadFailed:
        failCopy(TransferErrorKind::CannotRead, result.detail);
        return;
    case platform::CopyStatus::WriteFailed:
        failCopy(TransferErrorKind::CannotWrite, result.detail);
        return;
    }
    if (m_cancelled) { // cancelled after the last block
        removeUnfinished(*m_fs, temporary, result.created);
        return;
    }
    // The size check: every byte the source had when it was opened was written.
    if (result.bytes != result.sourceBytes) {
        failCopy(TransferErrorKind::SizeChanged, {});
        return;
    }

    QString detail;
    // The replaced file goes to the Trash first, where the disk has one (section 8); else it
    // is replaced in one step.
    ReplacedFile replaced;
    const std::optional<TransferErrorKind> stays = replace ? putAway(target, &detail, replaced) : std::nullopt;
    if (stays) {
        failCopy(*stays, detail);
        return;
    }
    const bool publishedOk = replace && !m_volumes.trash ? m_fs->replace(temporary, target, &detail)
                                                         : m_fs->rename(temporary, target, &detail);
    if (!publishedOk) {
        failCopy(replace ? TransferErrorKind::CannotReplace : TransferErrorKind::CannotPublish, detail);
        return;
    }
    {
        const std::lock_guard lock(m_shared->mutex);
        ++m_shared->copiedFiles;
    }
    published(name, depth);
    noteCopied(source, target, replaced);
    if (mode == Mode::CopyThenRemove && !m_fs->removeFile(source.absoluteFilePath(), &detail)) {
        fail(source, targetFolder, TransferErrorKind::CannotRemoveSource, detail);
    } else {
        if (mode == Mode::CopyThenRemove)
            m_journal.last().kind = DoneObject::Kind::Moved;
        recordFile(replace ? replacedGroup() : m_writeGroup, source.absoluteFilePath());
    }
    finish();
}

std::optional<ConflictAnswer> TransferWorker::waitForAnswer()
{
    std::unique_lock lock(m_shared->mutex);
    if (!m_shared->answer && !m_shared->question) {
        // The counting found no different file, but some turned up since: ask now, about
        // them as one place.
        TransferQuestion late = m_question;
        late.files.clear();
        late.folders.clear();
        ConflictFolder folder;
        for (Waiting &waiting : m_waiting) {
            TransferConflict conflict;
            conflict.source = waiting.source.absoluteFilePath();
            conflict.targetPath = waiting.existing.absoluteFilePath();
            conflict.incoming = sideOf(waiting.source);
            conflict.existing = sideOf(waiting.existing);
            late.files.append(conflict);
            if (!keepFor(ConflictOutcome::Newer, waiting.source, waiting.existing, waiting.volumes)
                     .versions.incoming)
                ++folder.existingNewer;
            folder.targetPath = waiting.targetFolder;
            waiting.folder = 0;
        }
        folder.fileCount = late.files.size();
        late.folders.append(folder);
        describeQuestion(late);
        m_question = late;
        m_shared->question = late;
    }
    if (!m_shared->answer.has_value()) {
        m_shared->state = TransferState::DecisionNeeded; // only the waiting ones are left
        m_shared->currentFile.clear();
        m_shared->downloadsFrom.reset();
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

TransferWorker::Keep TransferWorker::keepFor(ConflictOutcome outcome, const QFileInfo &source,
                                             const QFileInfo &existing, const Volumes &volumes) const
{
    Keep keep;
    // A row marked in the list keeps its own choice, whatever the button says (task 021).
    keep.versions = m_rows.value(source.absoluteFilePath());
    if (keep.versions.marked())
        return keep;
    switch (outcome) {
    case ConflictOutcome::Incoming:
        keep.versions.incoming = true;
        break;
    case ConflictOutcome::Existing:
    case ConflictOutcome::Separate: // not for one file: the existing one stays
        keep.versions.existing = true;
        break;
    case ConflictOutcome::Newer: {
        // Equal times (to the precision): nothing is lost by keeping what is there. Exactly
        // one hour apart on FAT or exFAT, the same size: a daylight-saving shift, maybe the
        // same file; never replaced by itself (A4).
        const QDateTime in = modifiedUtcOf(source);
        const QDateTime there = modifiedUtcOf(existing);
        const bool shifted = sizeOf(source) == sizeOf(existing)
                             && isHourShift(in, there, volumes.precision);
        if (!shifted && compareTimes(in, there, volumes.precision) > 0) {
            keep.versions.incoming = true;
            keep.older = true;
        } else {
            keep.versions.existing = true;
            keep.newerStays = true;
        }
        break;
    }
    case ConflictOutcome::Both:
        keep.versions.incoming = keep.versions.existing = true;
        break;
    case ConflictOutcome::PerFile: // not marked, or not in the list: the existing one stays
        keep.versions.existing = true;
        break;
    }
    return keep;
}

void TransferWorker::settle()
{
    const std::optional<ConflictAnswer> answer = waitForAnswer();
    if (!answer)
        return;
    for (qsizetype i = 0; i < m_question.files.size() && i < answer->perFile.size(); ++i)
        m_rows.insert(m_question.files[i].source, answer->perFile[i]);
    // The files chosen directly (and any that turned up late).
    for (const Waiting &waiting : std::as_const(m_waiting)) {
        if (!checkpoint())
            return;
        m_volumes = waiting.volumes;
        settleOne(waiting, keepFor(answer->outcomeOf(waiting.folder), waiting.source,
                                   waiting.existing, waiting.volumes));
        m_pending.removeOne(waiting.source.absoluteFilePath());
    }
    // The folders that waited as a whole: each as its own choice says (3.4).
    for (qsizetype i = 0; i < m_items.size(); ++i) {
        const int folder = m_itemFolder[i];
        if (folder < 0)
            continue;
        if (!checkpoint())
            return;
        m_volumes = m_itemVolumes[i];
        const ConflictOutcome outcome = answer->outcomeOf(folder);
        if (outcome == ConflictOutcome::Separate) {
            writeSeparate(i);
        } else {
            const TransferItem &item = m_items[i];
            const QFileInfo source(item.source);
            m_decision = outcome;
            processItem(source, item.targetFolder, source.fileName(), m_modes[i], 0,
                        indexOf(item.targetFolder));
            m_decision.reset();
        }
        if (m_cancelled)
            return;
        m_pending.removeOne(m_question.folders[folder].source);
    }
}

void TransferWorker::settleOne(const Waiting &waiting, Keep keep)
{
    const QFileInfo &source = waiting.source;
    const QString name = source.fileName();
    if (keep.versions.incoming && keep.versions.existing) { // both: the incoming one as "name (2).ext"
        bump(&TransferShared::savedAsNumbered);
        const ResultGroup before = std::exchange(m_writeGroup, ResultGroup::Numbered);
        write(source, waiting.targetFolder, numbered(waiting.targetFolder, name, false),
              waiting.mode, waiting.depth);
        m_writeGroup = before;
        return;
    }
    if (keep.versions.incoming) { // the new version replaces the existing one (also a read-only one)
        const QString existingName = waiting.existing.fileName();
        m_replacesOlder = keep.older;
        if (waiting.mode == Mode::Rename) {
            setCurrent(source.absoluteFilePath());
            const QString there = waiting.existing.absoluteFilePath();
            QString detail;
            ReplacedFile replaced;
            if (const std::optional<TransferErrorKind> stays = putAway(there, &detail, replaced)) {
                fail(source, waiting.targetFolder, *stays, detail);
            } else if (m_volumes.trash ? m_fs->rename(source.absoluteFilePath(), there, &detail)
                                       : m_fs->replace(source.absoluteFilePath(), there, &detail)) {
                noteMoved(source.absoluteFilePath(), there, 1, 0, replaced);
                bump(&TransferShared::copiedFiles);
                recordFile(replacedGroup(), source.absoluteFilePath());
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
        m_replacesOlder = false;
        return;
    }
    // The existing version stays. A copy leaves the incoming one alone; a move leaves it in
    // the source (and its folder with it), counted in the result.
    bump(waiting.mode == Mode::Copy ? &TransferShared::keptExisting : &TransferShared::leftInSource);
    recordFile(keep.newerStays ? ResultGroup::ExistingNewer : ResultGroup::KeptExisting,
               source.absoluteFilePath());
    addDone(1, waiting.mode == Mode::Rename ? 0 : sizeOf(source));
}

void TransferWorker::writeSeparate(qsizetype index)
{
    const TransferItem &item = m_items[index];
    const QFileInfo source(item.source);
    const QString name = keepBothName(item.targetFolder, source.fileName(), true);
    const Mode mode = m_modes[index];
    if (!isNameAllowed(name, m_volumes.names)) { // " (2)" made it too long
        fail(source, item.targetFolder, TransferErrorKind::NameNotAllowed, {});
        record(ResultGroup::Failed, {}, m_itemObjects[index].files, m_itemObjects[index].folders);
        addDone(m_itemTotals[index].files, m_itemTotals[index].bytes);
        return;
    }
    {
        const std::lock_guard lock(m_shared->mutex);
        m_shared->separateFolders.append(name);
    }
    if (mode == Mode::Rename) {
        // One rename of the whole folder; its objects were counted, so they count as moved.
        setCurrent(source.absoluteFilePath());
        QString detail;
        const QString target = QDir(item.targetFolder).filePath(name);
        if (m_fs->rename(source.absoluteFilePath(), target, &detail)) {
            const Objects objects = m_itemObjects[index];
            noteMoved(source.absoluteFilePath(), target, objects.files, objects.folders);
            const Counts totals = m_itemTotals[index];
            bump(&TransferShared::copiedFolders);
            record(ResultGroup::Separate, source.absoluteFilePath(), objects.files, objects.folders);
            published(name, 0);
            addDone(totals.files, totals.bytes);
            return;
        }
        // Not a rename after all: copied, then removed. Counted again, object by object.
        const Counts counts = countTree(source);
        addTotal(counts.files - m_itemTotals[index].files, counts.bytes - m_itemTotals[index].bytes);
        addObjects(objectsIn(source).total() - m_itemObjects[index].total());
        const ResultGroup before = std::exchange(m_writeGroup, ResultGroup::Separate);
        copyFolder(source, item.targetFolder, name, Mode::CopyThenRemove, 0);
        m_writeGroup = before;
        return;
    }
    // A copy writes everything that was counted, also the same files: the bytes of those are
    // in the totals already, and nothing else is.
    const ResultGroup before = std::exchange(m_writeGroup, ResultGroup::Separate);
    copyFolder(source, item.targetFolder, name, mode, 0);
    m_writeGroup = before;
}

void TransferWorker::removeEmptiedFolders()
{
    for (const Emptied &folder : std::as_const(m_emptied)) {
        if (!QDir(folder.path).isEmpty())
            continue; // something stayed in it: counted already (left, skipped or failed)
        QString detail;
        if (!m_fs->removeFolder(folder.path, &detail)) {
            // The folder itself stays: one more object, in "Помилка".
            addObjects(1);
            fail(QFileInfo(folder.path), folder.targetFolder,
                 folder.mode == Mode::Rename ? TransferErrorKind::CannotRemoveMovedFolder
                                             : TransferErrorKind::CannotRemoveSource,
                 detail);
            continue;
        }
        DoneObject removed{DoneObject::Kind::RemovedFolder, folder.path, folder.made};
        removed.folders = folder.empty ? 1 : 0;
        m_journal.append(removed);
    }
}

void TransferWorker::noteMoved(const QString &source, const QString &target, qint64 files, qint64 folders,
                               const ReplacedFile &replaced)
{
    DoneObject moved{DoneObject::Kind::Moved, QFileInfo(target).absoluteFilePath(), source};
    moved.stamp = stampOf(moved.path);
    moved.replaced = replaced;
    moved.files = files;
    moved.folders = folders;
    m_journal.append(moved);
}

void TransferWorker::noteCopied(const QFileInfo &source, const QString &target, const ReplacedFile &replaced)
{
    DoneObject copied{DoneObject::Kind::Appeared, QFileInfo(target).absoluteFilePath(), source.absoluteFilePath()};
    copied.stamp = stampOf(copied.path);
    copied.fromStamp = stampOf(copied.from);
    copied.replaced = replaced;
    copied.files = 1;
    m_journal.append(copied);
}

std::optional<TransferErrorKind> TransferWorker::putAway(const QString &target, QString *detail,
                                                         ReplacedFile &replaced)
{
    using Replaced = DoneObject::Replaced;
    if (!m_volumes.trash) { // it is replaced in one step, for good
        replaced = std::make_shared<Replaced>(Replaced{Replaced::State::Lost});
        return std::nullopt;
    }
    const QFileInfo info(target);
    if (const auto why = whyNotToTrash(*m_fs, info, m_fs->trashLimit(info.absolutePath()),
                                       [this] { return checkpoint(); }))
        return why; // Windows would delete it for good
    const ObjectStamp stamp = stampOf(target);
    QString where;
    if (!m_fs->moveToTrash(target, detail, &where))
        return TransferErrorKind::CannotMoveToTrash;
    replaced = std::make_shared<Replaced>(Replaced{Replaced::State::InTrash, where, stamp});
    return std::nullopt;
}

void TransferWorker::record(ResultGroup group, const QString &path, qint64 files, qint64 folders)
{
    const std::lock_guard lock(m_shared->mutex);
    ResultGroupInfo &info = m_shared->groups[size_t(group)];
    info.files += files;
    info.folders += folders;
    if (!path.isEmpty())
        info.paths.append(path);
    m_shared->dirty = true;
}

void TransferWorker::addObjects(qint64 by)
{
    const std::lock_guard lock(m_shared->mutex);
    m_shared->totalObjects += by;
    m_shared->dirty = true;
}

void TransferWorker::bump(qint64 TransferShared::*counter, qint64 by)
{
    const std::lock_guard lock(m_shared->mutex);
    m_shared.get()->*counter += by;
    m_shared->dirty = true;
}

void TransferWorker::fail(const QFileInfo &source, const QString &targetFolder,
                          TransferErrorKind kind, const QString &detail, const QString &leftOver)
{
    const platform::SystemErrorCause cause = m_fs->errorCause(detail);
    const TransferItem item =
        m_besideItems.value(source.absoluteFilePath(), TransferItem{source.absoluteFilePath(), targetFolder});
    const std::lock_guard lock(m_shared->mutex);
    m_shared->failures.append({item, kind, detail, cause, {}, leftOver});
    // In "Помилка": one object (a source folder that could not be removed is a folder). A
    // folder that could not be made counts what it holds (copyFolder, refuseName).
    ResultGroupInfo &failed = m_shared->groups[size_t(ResultGroup::Failed)];
    failed.paths.append(source.absoluteFilePath());
    if (kind != TransferErrorKind::CannotCreateFolder && kind != TransferErrorKind::NameNotAllowed) {
        const bool folder = kind == TransferErrorKind::CannotRemoveMovedFolder
                            || (kind == TransferErrorKind::CannotRemoveSource && isRealFolder(source));
        ++(folder ? failed.folders : failed.files);
    }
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

void TransferWorker::setCurrent(const QString &path, const std::optional<QString> &downloadsFrom)
{
    const std::lock_guard lock(m_shared->mutex);
    m_shared->currentFile = path;
    m_shared->downloadsFrom = downloadsFrom;
    m_shared->dirty = true;
}

} // namespace duo::core::transfers_detail
