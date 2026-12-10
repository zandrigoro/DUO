#include "duo/core/actions/file_actions.h"

#include "duo/core/targets/target_comparer.h"
#include "duo/core/transfers/transfer_names.h"
#include "duo/core/transfers/transfer_queue.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QThread>

namespace duo::core {

namespace {

// A folder just read in the background (here, by an indexer) may be busy for a moment.
constexpr int kRenameTries = 5;
constexpr int kRenameWaitMs = 20;

constexpr int kMaxFolderNumber = 10000;

bool existsAt(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymbolicLink() || info.isShortcut() || info.isJunction();
}

// A folder of its own: not a link, not a shortcut to one.
bool isRealFolder(const QFileInfo &info)
{
    return info.isDir() && !info.isShortcut() && !info.isSymbolicLink() && !info.isJunction();
}

} // namespace

FileActions::FileActions(std::shared_ptr<platform::TransferFileSystem> fs, TransferQueue &queue,
                         WindowLayoutState &state, QObject *parent)
    : QObject(parent)
    , m_fs(std::move(fs))
    , m_queue(queue)
    , m_state(state)
    , m_history(m_fs, queue)
{
    connect(&m_queue, &TransferQueue::taskStarting, this, &FileActions::onTaskStarting);
    connect(&m_queue, &TransferQueue::taskFinished, this, &FileActions::onTaskFinished);
}

void FileActions::addPane(PaneList *list, PaneTree *tree)
{
    m_panes.append({list, tree});
}

void FileActions::setAsks(bool withoutTrash, bool forGood)
{
    if (m_askWithoutTrash == withoutTrash && m_askForGood == forGood)
        return;
    m_askWithoutTrash = withoutTrash;
    m_askForGood = forGood;
    emit asksChanged();
}

DeleteRequest FileActions::prepareDelete(const QString &folder, const QStringList &names, bool forGood)
{
    DeleteRequest request;
    if (folder.isEmpty())
        return request;
    QSet<QString> seen;
    for (const QString &name : names) {
        if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..")
            || name.contains(QLatin1Char('/')) || name.contains(QDir::separator()))
            continue;
        const QString path = QDir(folder).filePath(name);
        if (seen.contains(path))
            continue;
        seen.insert(path);
        request.paths.append(path);
        ++(isRealFolder(QFileInfo(path)) ? request.folders : request.files);
    }
    if (request.isEmpty())
        return request;
    request.hasTrash = m_fs->hasTrash(folder);
    request.forGood = forGood || !request.hasTrash;
    // Shift+Delete asks its own question, also on a disk without a Trash.
    request.ask = forGood ? m_askForGood : !request.hasTrash && m_askWithoutTrash;
    request.withShift = forGood;
    return request;
}

quint64 FileActions::startDelete(const DeleteRequest &request, bool doNotAskAgain)
{
    if (request.isEmpty())
        return 0;
    if (doNotAskAgain && request.ask)
        setAsks(m_askWithoutTrash && request.withShift, m_askForGood && !request.withShift);
    return m_queue.addDelete(request.paths, request.forGood);
}

DeleteRequest FileActions::questionFor(const StepRequest &request)
{
    DeleteRequest question;
    question.paths = request.forGood;
    question.files = request.files;
    question.folders = request.folders;
    if (question.paths.size() == 1 && isRealFolder(QFileInfo(question.paths.first()))) { // named itself
        question.files = 0;
        question.folders = 1;
    }
    question.forGood = true;
    question.hasTrash = false;
    question.ask = request.asks();
    question.mayStopAsking = false; // Ctrl+Z never deletes for good by itself
    return question;
}

NameCheck FileActions::checkName(const QString &path, const QString &newName)
{
    const QFileInfo info(path);
    const QString folder = info.absolutePath();
    if (newName == info.fileName())
        return {};
    const NameCheck check = checkItemName(newName, m_fs->nameRules(folder));
    if (!check.ok())
        return check;
    const QString there = QDir(folder).filePath(newName);
    if (!existsAt(there))
        return {};
    // "photo.jpg" to "Photo.jpg" on a disk that ignores case finds the file itself.
    const bool sameName = nameKey(newName, Qt::CaseInsensitive) == nameKey(info.fileName(), Qt::CaseInsensitive);
    if (sameName && m_fs->fileIdentity(there) == m_fs->fileIdentity(path))
        return {};
    return {NameProblem::Taken};
}

NameCheck FileActions::checkNewName(const QString &folder, const QString &name) const
{
    const NameCheck check = checkItemName(name, m_fs->nameRules(folder));
    if (!check.ok())
        return check;
    return existsAt(QDir(folder).filePath(name)) ? NameCheck{NameProblem::Taken} : NameCheck{};
}

FileActionResult FileActions::rename(const QString &path, const QString &newName, bool newFolder)
{
    FileActionResult result;
    const QFileInfo info(path);
    const QString folder = info.absolutePath();
    const QString from = info.absoluteFilePath();
    const QString to = QDir(folder).filePath(newName);
    result.path = from;
    if (newName == info.fileName()) {
        result.ok = true;
        return result;
    }
    result.check = checkName(path, newName);
    if (!result.check.ok())
        return result;

    const bool isFolder = info.isDir() && !info.isShortcut(); // also a link to one: panes may be in it
    if (isFolder)
        hold({from});
    for (int i = 0; i < kRenameTries && !result.ok; ++i) {
        if (i > 0)
            QThread::msleep(kRenameWaitMs);
        result.detail.clear();
        result.ok = m_fs->rename(from, to, &result.detail);
        result.cause = result.ok ? platform::SystemErrorCause::Other : m_fs->errorCause(result.detail);
        if (!isFolder || (result.cause != platform::SystemErrorCause::NoAccess
                          && result.cause != platform::SystemErrorCause::InUse))
            break;
    }
    if (result.ok) {
        result.path = to;
        followRename(from, to, isFolder);
        if (!newFolder || !m_history.nameNewFolder(from, to)) {
            DoneObject renamed{DoneObject::Kind::Moved, to, from, stampOf(to)};
            ++(renamed.stamp.kind == ObjectStamp::Kind::Folder ? renamed.folders : renamed.files);
            m_history.add({.kind = ActionKind::Rename,
                           .name = info.fileName(),
                           .newName = newName,
                           .sourceFolder = folder,
                           .targetFolder = folder,
                           .objects = {renamed}});
        }
    }
    if (isFolder)
        hold();
    return result;
}

void FileActions::followRename(const QString &from, const QString &to, bool isFolder)
{
    const QFileInfo before(from);
    for (const Pane &pane : std::as_const(m_panes)) {
        if (pane.list && TargetComparer::standard().pathsEqual(pane.list->folderPath(), before.absolutePath()))
            pane.list->itemRenamed(before.fileName(), QFileInfo(to).fileName());
    }
    if (!isFolder)
        return;
    // The lists and trees first: when the tabs follow, they find nothing to move to.
    for (const Pane &pane : std::as_const(m_panes)) {
        if (pane.list)
            pane.list->folderRenamed(from, to);
        if (pane.tree)
            pane.tree->model()->renameFolder(from, to);
    }
    m_state.renameFolder(from, to);
}

FileActionResult FileActions::createFolder(const QString &folder, const QString &baseName)
{
    FileActionResult result;
    for (int n = 1; n < kMaxFolderNumber; ++n) {
        const QString name = n == 1 ? baseName : numberedName(baseName, n, true);
        const QString path = QDir(folder).filePath(name);
        if (existsAt(path))
            continue;
        result.detail.clear();
        result.ok = m_fs->createFolder(path, &result.detail);
        if (!result.ok && existsAt(path))
            continue; // somebody else was faster
        result.path = path;
        break;
    }
    if (!result.ok) {
        result.cause = m_fs->errorCause(result.detail);
        return result;
    }
    for (const Pane &pane : std::as_const(m_panes)) {
        if (pane.list && TargetComparer::standard().pathsEqual(pane.list->folderPath(), folder))
            pane.list->refreshAfterChange();
    }
    DoneObject made{DoneObject::Kind::MadeFolder, QFileInfo(result.path).absoluteFilePath()};
    made.folders = 1;
    m_history.add({.kind = ActionKind::NewFolder,
                   .name = QFileInfo(result.path).fileName(),
                   .sourceFolder = folder,
                   .targetFolder = folder,
                   .objects = {made}});
    return result;
}

void FileActions::onTaskStarting(quint64 id)
{
    const std::optional<TransferTaskInfo> task = m_queue.task(id);
    if (!task || (task->kind != TransferKind::Delete && !task->takesStep()))
        return;
    QStringList &paths = m_held[id];
    for (const TransferItem &item : task->items)
        paths.append(item.source);
    // Of a step: the folders chosen then, not all that is inside them.
    const TargetComparer &comparer = TargetComparer::standard();
    for (const DoneObject &object : task->step.objects) {
        const bool folder = object.stamp.kind != ObjectStamp::Kind::File;
        const QString parent = folder ? QFileInfo(object.path).absolutePath() : QString();
        if (folder && (comparer.pathsEqual(parent, task->step.targetFolder)
                       || comparer.pathsEqual(parent, task->step.sourceFolder)))
            paths.append(object.path);
    }
    hold();
}

void FileActions::onTaskFinished(quint64 id)
{
    if (m_held.remove(id) == 0)
        return; // another kind, or it never started
    const std::optional<TransferTaskInfo> task = m_queue.task(id);
    if (task && task->takesStep() && task->step.kind == ActionKind::Rename && !task->journal.isEmpty()) {
        // Before the panes look again, or they would leave a folder that is only renamed.
        const DoneObject &renamed = task->journal.first();
        const QFileInfo info(renamed.path);
        followRename(renamed.from, renamed.path, info.isDir() && !info.isShortcut());
    }
    hold();
    if (task)
        refreshPanes(*task);
}

void FileActions::refreshPanes(const TransferTaskInfo &task)
{
    const TargetComparer &comparer = TargetComparer::standard();
    for (const Pane &pane : std::as_const(m_panes)) {
        if (!pane.list)
            continue;
        const QString shown = pane.list->folderPath();
        if (comparer.pathsEqual(shown, task.targetFolder)
            || (task.takesStep()
                && (comparer.pathsEqual(shown, task.step.sourceFolder)
                    || comparer.pathsEqual(shown, task.step.targetFolder))))
            pane.list->refreshAfterChange();
    }
}

void FileActions::hold(const QStringList &extra)
{
    QStringList paths = extra;
    for (const QStringList &held : std::as_const(m_held))
        paths.append(held);
    for (const Pane &pane : std::as_const(m_panes)) {
        if (pane.list)
            pane.list->setHeldFolders(paths);
        if (pane.tree)
            pane.tree->model()->setHeldFolders(paths);
    }
}

} // namespace duo::core
