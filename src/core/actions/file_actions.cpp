#include "duo/core/actions/file_actions.h"

#include "duo/core/list/file_list_model.h"
#include "duo/core/targets/target_comparer.h"
#include "duo/core/transfers/transfer_names.h"
#include "duo/core/transfers/transfer_queue.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSet>
#include <QThread>

#include <algorithm>

namespace duo::core {

namespace {

// A folder just read in the background (here, by an indexer) may be busy for a moment.
constexpr int kRenameTries = 5;
constexpr int kRenameWaitMs = 20;

constexpr int kMaxNumber = 10000;

// A template is a small file; a large one is not read at all.
constexpr qint64 kMaxTemplateBytes = 32 * 1024 * 1024;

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

DeleteRequest FileActions::prepareDelete(const QString &folder, const QStringList &names, bool forGood,
                                         std::optional<qint64> folders)
{
    DeleteRequest request;
    if (folder.isEmpty())
        return request;
    QSet<QString> seen;
    request.paths.reserve(names.size());
    const QString in = QDir(folder).filePath(QStringLiteral("x")).chopped(1);
    for (const QString &name : names) {
        // A name, or a path below the folder ("Reports/2025/a.pdf": search results, task 035).
        if (name.isEmpty() || (QDir::separator() != QLatin1Char('/') && name.contains(QDir::separator()))
            || QDir::isAbsolutePath(name)
            || QDir::cleanPath(name) != name || name == QLatin1String(".") || name == QLatin1String("..")
            || name.startsWith(QLatin1String("../")))
            continue;
        if (!folders) { // a list that has counted its folders gives each name once
            const qsizetype before = seen.size();
            seen.insert(name);
            if (seen.size() == before)
                continue;
        }
        request.paths.append(in + name);
        if (!folders && isRealFolder(QFileInfo(request.paths.last())))
            ++request.folders;
    }
    if (folders)
        request.folders = std::min<qint64>(*folders, request.paths.size());
    request.files = request.paths.size() - request.folders;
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
    return m_queue.addDelete(request.paths, request.forGood, request.folders);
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

DeleteRequest FileActions::questionFor(const TransferTaskInfo &task)
{
    DeleteRequest question;
    if (!task.trashQuestion)
        return question;
    question.paths = task.trashQuestion->paths;
    question.files = task.trashQuestion->files;
    question.folders = task.trashQuestion->folders;
    question.forGood = true;
    question.ask = true;
    question.mayStopAsking = false;
    question.tooLarge = task.trashQuestion->tooLarge;
    question.tooLong = task.trashQuestion->tooLong;
    question.hasRest = question.paths.size() < task.items.size();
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

FileActionResult FileActions::rename(const QString &path, const QString &newName, bool newObject)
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
        hold(QStringList{from});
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
        if (!newObject || !m_history.nameNewObject(from, to)) {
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
        if (!pane.list)
            continue;
        if (pane.list->showsResults())
            pane.list->resultRenamed(from, to); // anywhere below the folder searched
        else if (TargetComparer::standard().pathsEqual(pane.list->folderPath(), before.absolutePath()))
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
    for (int n = 1; n < kMaxNumber; ++n) {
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
        result.folderMissing = !QFileInfo::exists(folder);
        return result;
    }
    DoneObject made{DoneObject::Kind::MadeFolder, QFileInfo(result.path).absoluteFilePath()};
    made.folders = 1;
    noteCreated(folder, ActionKind::NewFolder, made);
    return result;
}

NameCheck FileActions::checkNewFileName(const QString &folder, const QString &name) const
{
    if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')))
        return {NameProblem::PathSeparator};
    return checkNewName(folder, name);
}

void FileActions::setFileTemplates(std::shared_ptr<platform::FileTemplates> templates)
{
    m_templates = std::move(templates);
}

bool FileActions::templateData(const QString &name, QByteArray *data, QString *detail)
{
    const QString extension = splitFileName(name, false).ext;
    if (extension.isEmpty())
        return true; // no extension: an empty file
    if (!m_templates)
        m_templates = platform::createFileTemplates();
    const platform::FileTemplate found = m_templates->templateFor(extension);
    if (found.file.isEmpty()) {
        *data = found.data;
        return true;
    }
    QFile file(found.file);
    if (file.size() > kMaxTemplateBytes || !file.open(QIODevice::ReadOnly)) {
        *detail = file.errorString();
        return false;
    }
    *data = file.readAll();
    return true;
}

FileActionResult FileActions::createFile(const QString &folder, const QString &name, bool numbered)
{
    FileActionResult result;
    if (!numbered) {
        result.check = checkNewFileName(folder, name);
        if (!result.check.ok())
            return result;
    }
    QByteArray data;
    if (!templateData(name, &data, &result.detail)) {
        data.clear(); // a template that cannot be read: the file is made empty, as with none
        result.detail.clear();
    }
    const QString temporary = QDir(folder).filePath(
        QStringLiteral(".duo-%1.tmp").arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0')));
    if (!m_fs->createFile(temporary, &result.detail)) {
        result.cause = m_fs->errorCause(result.detail);
        result.folderMissing = !QFileInfo::exists(folder);
        return result;
    }
    if (!data.isEmpty()) {
        QFile file(temporary);
        if (!file.open(QIODevice::WriteOnly | QIODevice::ExistingOnly) || file.write(data) != data.size()
            || !file.flush()) {
            result.detail = file.errorString();
            file.close();
            result.cause = m_fs->errorCause(result.detail);
            m_fs->removeFile(temporary, nullptr);
            return result;
        }
    }
    for (int n = 1; n < kMaxNumber; ++n) {
        const QString path = QDir(folder).filePath(n == 1 ? name : numberedName(name, n, false));
        if (existsAt(path)) {
            if (!numbered) {
                result.check = {NameProblem::Taken};
                break;
            }
            continue;
        }
        result.detail.clear();
        result.ok = m_fs->rename(temporary, path, &result.detail);
        if (!result.ok && existsAt(path)) {
            if (!numbered) {
                result.check = {NameProblem::Taken}; // somebody else was faster
                break;
            }
            continue;
        }
        result.path = path;
        break;
    }
    if (!result.ok) {
        if (result.check.ok()) {
            result.cause = m_fs->errorCause(result.detail);
            result.folderMissing = !QFileInfo::exists(folder);
        }
        m_fs->removeFile(temporary, nullptr);
        return result;
    }
    DoneObject made{DoneObject::Kind::Appeared, QFileInfo(result.path).absoluteFilePath()};
    made.stamp = stampOf(made.path);
    made.files = 1;
    noteCreated(folder, ActionKind::NewFile, made);
    return result;
}

void FileActions::noteCreated(const QString &folder, ActionKind kind, const DoneObject &made)
{
    for (const Pane &pane : std::as_const(m_panes)) {
        if (pane.list && TargetComparer::standard().pathsEqual(pane.list->folderPath(), folder))
            pane.list->refreshAfterChange();
    }
    m_history.add({.kind = kind,
                   .name = QFileInfo(made.path).fileName(),
                   .sourceFolder = folder,
                   .targetFolder = folder,
                   .objects = {made}});
}

void FileActions::onTaskStarting(quint64 id)
{
    const std::optional<TransferTaskInfo> task = m_queue.task(id);
    if (!task || (task->kind != TransferKind::Delete && !task->takesStep()))
        return;
    QStringList paths;
    paths.reserve(task->items.size());
    for (const TransferItem &item : task->items)
        paths.append(item.source);
    if (task->kind == TransferKind::Delete) { // of one folder, maybe very many
        m_held.insert(id, PathSet::ofFolder(task->targetFolder, paths));
        hold();
        return;
    }
    // Of a step: the folders chosen then, not all that is inside them.
    const TargetComparer &comparer = TargetComparer::standard();
    for (const DoneObject &object : task->step.objects) {
        const bool folder = object.stamp.kind != ObjectStamp::Kind::File;
        const QString parent = folder ? QFileInfo(object.path).absolutePath() : QString();
        if (folder && (comparer.pathsEqual(parent, task->step.targetFolder)
                       || comparer.pathsEqual(parent, task->step.sourceFolder)))
            paths.append(object.path);
    }
    m_held.insert(id, paths);
    hold();
}

void FileActions::onTaskFinished(quint64 id)
{
    // Search results show items of many folders, none of them watched: each task of the queue
    // may have taken some of them away (task 035).
    for (const Pane &pane : std::as_const(m_panes)) {
        if (pane.list)
            pane.list->resultsMayHaveChanged();
    }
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

void FileActions::hold(const PathSet &extra)
{
    PathSet paths = extra;
    for (const PathSet &held : std::as_const(m_held))
        paths.add(held);
    for (const Pane &pane : std::as_const(m_panes)) {
        if (pane.list)
            pane.list->setHeldFolders(paths);
        if (pane.tree)
            pane.tree->model()->setHeldFolders(paths);
    }
}

} // namespace duo::core
