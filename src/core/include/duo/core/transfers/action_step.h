#pragma once

#include <QList>
#include <QString>

#include <memory>

namespace duo::core {

// What an object was like when an action left it, to see later that nobody changed it.
struct ObjectStamp
{
    enum class Kind { Missing, File, Folder, Link };
    Kind kind = Kind::Missing;
    qint64 size = 0;       // a file
    qint64 modifiedMs = 0; // a file
    // A link: where it points. A folder, where it matters: a digest of all that is inside.
    QString content = {};

    // The same kind, size and time (a link: the same target). What is inside a folder is not
    // compared here.
    bool matches(const ObjectStamp &other) const;
};
ObjectStamp stampOf(const QString &path);
// Names, sizes and times of everything inside `folder`, links not followed, as a digest.
QString folderDigest(const QString &folder);

// One thing an action did on the disk, with what it takes to do the reverse (task 025). The
// reverse of each kind is one of these kinds too, so what an undo did is undone (that is the
// redo) by the same code.
struct DoneObject
{
    enum class Kind {
        Moved,         // from -> path (renamed, or copied and removed)
        Appeared,      // at `path`: a copy of `from`, or back from the Trash
        Gone,          // from `path`: into the Trash, or deleted while `from` has the same
        MadeFolder,    // the folder `path`, without what is inside
        RemovedFolder, // the empty folder `path`
    };
    // The other file this one replaced.
    struct Replaced
    {
        enum class State {
            InTrash, // it was at `path`, it is at `trashed`
            Back,    // an undo put it back, where this object was
            Lost,    // it was deleted for good: this object cannot be undone
        };
        State state = State::InTrash;
        QString trashed = {};
        ObjectStamp stamp = {};
    };

    Kind kind = Kind::Moved;
    QString path = {};
    // Also MadeFolder and RemovedFolder of a move between disks: the same folder on the other one.
    QString from = {};
    ObjectStamp stamp = {};     // of the object where it is now
    ObjectStamp fromStamp = {}; // Appeared and Gone: of `from`
    QString trashed = {};       // Gone: its place in the Trash
    std::shared_ptr<const Replaced> replaced = {};
    // How many objects of the result it is: none for a folder that only holds others.
    qint64 files = 0;
    qint64 folders = 0;

    bool counts() const { return files + folders > 0; }
};

enum class ActionKind { Copy, Move, Rename, NewFolder, NewFile, Delete };

// One step of the history: a finished action, its objects in the order they were done.
struct ActionStep
{
    quint64 id = 0;   // given by the history
    quint64 task = 0; // the task of the queue that did it; 0: rename, new folder, new file
    ActionKind kind = ActionKind::Copy;
    QString name = {};    // the one chosen object; empty: several
    QString newName = {}; // Rename
    QString sourceFolder = {};
    QString targetFolder = {}; // Rename, NewFolder, NewFile, Delete: the same
    QList<DoneObject> objects = {};

    qint64 files() const;
    qint64 folders() const;
};

} // namespace duo::core
