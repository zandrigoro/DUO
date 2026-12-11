#pragma once

#include "duo/core/actions/action_history.h"
#include "duo/core/actions/item_name.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/platform/file_templates.h"
#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_types.h"
#include "duo/core/tree/pane_tree.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QStringList>

#include <memory>
#include <optional>

namespace duo::core {

class TransferQueue;

// What the Delete key is about to do. Nothing is deleted before FileActions::startDelete().
struct DeleteRequest
{
    QStringList paths;
    qint64 files = 0;
    qint64 folders = 0;
    bool forGood = false;  // asked with Shift, or the disk has no Trash
    bool hasTrash = true;  // the disk has a Trash
    bool withShift = false; // asked with Shift
    bool ask = false;      // the question comes first (see FileActions)
    bool mayStopAsking = true; // "do not ask again" is offered
    bool tooLarge = false; // the disk has a Trash, but these do not fit in it (task 028)
    bool tooLong = false;  // the same, with too long a path for it (028-fix-1)
    bool hasRest = false;  // tooLarge, tooLong: other chosen objects go to the Trash

    bool isEmpty() const { return paths.isEmpty(); }
};

// The answer of rename(), createFolder() and createFile().
struct FileActionResult
{
    bool ok = false;
    QString path;    // the object under its new name
    NameCheck check; // the name is wrong; nothing was tried
    platform::SystemErrorCause cause = platform::SystemErrorCause::Other; // the system refused
    QString detail;  // its text
    bool folderMissing = false; // nothing could be created: the folder is no longer there
};

// Delete, rename, new folder (task 022), new file (task 027): the actions behind the commands, for
// both panes. Delete runs in the transfer queue; the others are done at once. The panes, the
// trees and the tabs follow a renamed folder, also when an undo renames it back. Holds the
// history of all file actions (task 025).
class FileActions : public QObject
{
    Q_OBJECT

public:
    // `queue` and `state` must outlive this object; `fs` is the queue's.
    FileActions(std::shared_ptr<platform::TransferFileSystem> fs, TransferQueue &queue,
                WindowLayoutState &state, QObject *parent = nullptr);

    // The panes that follow, with their trees (nullptr: none).
    void addPane(PaneList *list, PaneTree *tree);

    // The question before deleting for good: on a disk without a Trash, and after
    // Shift+Delete. Each has its own "do not ask again".
    bool asksWithoutTrash() const { return m_askWithoutTrash; }
    bool asksForGood() const { return m_askForGood; }
    void setAsks(bool withoutTrash, bool forGood);

    // `names` of the shown folder `folder`: what would be deleted. "..", the folder itself and
    // anything that is not a name in it or a path below it ("a/b.txt", search results) are left
    // out. `folders`: how many of them are folders, when
    // the list knows it; otherwise each is looked at.
    DeleteRequest prepareDelete(const QString &folder, const QStringList &names, bool forGood,
                                std::optional<qint64> folders = {});
    // The user agreed, or request.ask is false. `doNotAskAgain` turns off the question that
    // was asked. Returns the task's id, or 0 (nothing to delete, or the same task waits).
    quint64 startDelete(const DeleteRequest &request, bool doNotAskAgain = false);

    // The question before a step of the history that deletes copies for good (StepRequest::asks()).
    static DeleteRequest questionFor(const StepRequest &request);
    // The question of a Delete that waits with TransferTaskInfo::trashQuestion.
    static DeleteRequest questionFor(const TransferTaskInfo &task);

    // The name `newName` for the existing object `path`, against its folder and disk.
    NameCheck checkName(const QString &path, const QString &newName);
    // The name `name` for a copy of something in `folder`: also never the original's own.
    NameCheck checkNewName(const QString &folder, const QString &name) const;
    // `newObject`: the first name of a folder or file just created; one step of the history with it.
    FileActionResult rename(const QString &path, const QString &newName, bool newObject = false);
    // Creates `baseName` in `folder`, or "baseName (2)", "(3)"... when it is taken.
    FileActionResult createFolder(const QString &folder, const QString &baseName);
    // The name `name` typed for a new file in `folder` (task 034): also no "/" or "\\" in it.
    NameCheck checkNewFileName(const QString &folder, const QString &name) const;
    // Creates the file `name` in `folder`, from the system's template for its extension when there
    // is one (FileTemplates), otherwise empty. `numbered`: when the name is taken, "name (2).txt",
    // "(3)"... (the number goes before the extension); otherwise a taken name is refused
    // (check.problem Taken) and nothing is created. The name is taken exactly as it is: no extension
    // is ever added. The file gets its name only when it is whole, and never takes the name of another.
    FileActionResult createFile(const QString &folder, const QString &name, bool numbered = true);
    // The templates of new files; the system's by default.
    void setFileTemplates(std::shared_ptr<platform::FileTemplates> templates);

    ActionHistory &history() { return m_history; }
    const ActionHistory &history() const { return m_history; }

signals:
    void asksChanged();

private:
    void onTaskStarting(quint64 id);
    void onTaskFinished(quint64 id);
    // The panes, trees and tabs go on under the new name.
    void followRename(const QString &from, const QString &to, bool isFolder);
    void refreshPanes(const TransferTaskInfo &task);
    // `made` is new in `folder`: the panes look again, the history has a step more.
    void noteCreated(const QString &folder, ActionKind kind, const DoneObject &made);
    // Nothing of DUO keeps these folders open (PaneList::setHeldFolders).
    void hold(const PathSet &extra = {});

    struct Pane
    {
        QPointer<PaneList> list;
        QPointer<PaneTree> tree;
    };

    // The data a new file named `name` starts with; false: the template could not be read.
    bool templateData(const QString &name, QByteArray *data, QString *detail);

    std::shared_ptr<platform::TransferFileSystem> m_fs;
    std::shared_ptr<platform::FileTemplates> m_templates; // made when first needed
    TransferQueue &m_queue;
    WindowLayoutState &m_state;
    QList<Pane> m_panes;
    ActionHistory m_history;
    QHash<quint64, PathSet> m_held; // by started Delete, Undo or Redo task: its objects
    bool m_askWithoutTrash = true;
    bool m_askForGood = true;
};

} // namespace duo::core
