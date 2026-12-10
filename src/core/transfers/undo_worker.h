#pragma once

#include "transfer_worker.h"

#include <QSet>

namespace duo::core::transfers_detail {

// Does the reverse of a step, on its own thread (task 025): the last thing done first. Before
// each object it looks: the object is where the step left it and unchanged, its old place is
// free, the file it replaced is still in the Trash. Otherwise the object is left as it is, with
// the reason. Nothing is ever overwritten. What it did is a journal of the same form, so a redo
// is the undo of an undo.
class UndoWorker
{
public:
    // `targetFolder`: the names that come back there are published. `forGood`: the user agreed
    // that copies on a disk without a Trash are deleted for good.
    UndoWorker(std::shared_ptr<TransferShared> shared, std::shared_ptr<platform::TransferFileSystem> fs,
               ActionStep step, const QString &targetFolder, bool forGood);

    void run();

private:
    using Replaced = DoneObject::Replaced;
    enum class Outcome {
        Done,
        Failed,  // fail() said why
        Later,   // the same, but it may work another time (in use, no access, no disk)
        Skipped, // a folder that only holds others: nothing to do
        Waits,   // the same, but it is needed while something in it waits for another time
        Stopped, // cancelled
    };

    bool checkpoint();
    // A copied folder that holds exactly what was copied goes to the Trash as one object.
    QList<DoneObject> withWholeFolders(const QList<DoneObject> &objects);
    bool holdsOnly(const QList<DoneObject> &objects, qsizetype folder, qsizetype end) const;

    Outcome undo(const DoneObject &object);
    Outcome undoMoved(const DoneObject &object);
    Outcome undoAppeared(const DoneObject &object);
    Outcome undoGone(const DoneObject &object);
    Outcome undoMadeFolder(const DoneObject &object);
    Outcome undoRemovedFolder(const DoneObject &object);

    // The checks. Empty: all is well; else what it is, with the reason noted.
    std::optional<Outcome> checkObject(const DoneObject &object, const QString &path, const ObjectStamp &stamp);
    std::optional<Outcome> checkPlace(const DoneObject &object, const QString &place);
    std::optional<Outcome> checkReplaced(const DoneObject &object);

    // The file an earlier undo put back at `place` goes to the Trash again; `put` says where.
    std::optional<Outcome> clearPlace(const DoneObject &object, const QString &place,
                                      std::shared_ptr<const Replaced> &put);
    // The work that needed `put` away failed: it comes back.
    void refillPlace(const QString &place, const std::shared_ptr<const Replaced> &put);
    // The file `object` replaced comes back to `object.path`.
    std::shared_ptr<const Replaced> bringBackReplaced(const DoneObject &object);

    // A file or a link, under the free name `target`.
    Outcome copy(const DoneObject &object, const QString &source, const QString &target);
    bool isSameVolume(const QString &a, const QString &b);
    bool hasTrash(const QString &path);
    // Why the Trash does not take `path` (a folder with all its contents), or nothing.
    std::optional<TransferErrorKind> whyNotInTrash(const QString &path);
    Outcome fail(const DoneObject &object, TransferErrorKind kind, const QString &detail = {},
                 const QString &stuck = {}, const QString &leftOver = {});
    void note(const DoneObject &object, ResultGroup which);
    void arrived(const QString &path);

    std::shared_ptr<TransferShared> m_shared;
    std::shared_ptr<platform::TransferFileSystem> m_fs;
    Clouds m_clouds;
    ActionStep m_step;
    QString m_targetFolder;
    bool m_forGood;
    bool m_cancelled = false;
    QList<DoneObject> m_journal;
    QList<DoneObject> m_left;
    QSet<QString> m_whole; // the folders withWholeFolders() has looked through
    QHash<QString, QString> m_volumes; // by folder
    QHash<QString, bool> m_trashes;
    QHash<QString, std::optional<qint64>> m_trashLimits;
};

} // namespace duo::core::transfers_detail
