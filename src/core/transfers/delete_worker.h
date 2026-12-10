#pragma once

#include "transfer_worker.h"

namespace duo::core::transfers_detail {

// Runs one Delete task on its own thread (task 022). To the Trash: each chosen object goes as
// a whole. For good: the chosen folders are counted, then emptied object by object; links and
// junctions are removed themselves, never what they point to. One object's error does not stop
// the others. Pause and cancel act between objects; what is deleted stays deleted.
class DeleteWorker
{
public:
    DeleteWorker(std::shared_ptr<TransferShared> shared, std::shared_ptr<platform::TransferFileSystem> fs,
                 QList<TransferItem> items, bool forGood);

    void run();

private:
    bool checkpoint();
    void count(const QFileInfo &info);
    bool toTrash(const QFileInfo &info, const TransferItem &item);
    // Deletes `info` and what is inside. False: something stayed (or the task was cancelled).
    bool deleteTree(const QFileInfo &info, const TransferItem &item);
    // The first object at or inside `info` that may not be removed; empty when none is found.
    QString findStuck(const QFileInfo &info, QString *detail, int &budget);
    void fail(const TransferItem &item, TransferErrorKind kind, const QString &detail,
              const QString &stuck = {});
    void step(const QString &path); // one object is handled

    std::shared_ptr<TransferShared> m_shared;
    std::shared_ptr<platform::TransferFileSystem> m_fs;
    QList<TransferItem> m_items;
    bool m_forGood;
    bool m_cancelled = false;
    QList<DoneObject> m_journal; // what went to the Trash, for undo
    qint64 m_files = 0;
    qint64 m_folders = 0;
};

} // namespace duo::core::transfers_detail
