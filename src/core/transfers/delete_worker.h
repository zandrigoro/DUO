#pragma once

#include "transfer_worker.h"

#include <QHash>

namespace duo::core::transfers_detail {

// Runs one Delete task on its own thread (task 022). To the Trash: each chosen object goes as
// a whole. For good: the chosen folders are counted, then emptied object by object; links and
// junctions are removed themselves, never what they point to. One object's error does not stop
// the others. Pause and cancel act between objects; what is deleted stays deleted.
// Windows deletes for good what is too large for the Recycle Bin (task 028). So before the first
// object goes, each is measured; when some do not fit, the task waits for the user: yes, and only
// those are deleted for good; no, and nothing is.
class DeleteWorker
{
public:
    DeleteWorker(std::shared_ptr<TransferShared> shared, std::shared_ptr<platform::TransferFileSystem> fs,
                 QList<TransferItem> items, bool forGood);

    void run();

private:
    bool checkpoint();
    void count(const QFileInfo &info);
    // The items that the Trash does not take go into m_notToTrash.
    void measure();
    // False: the user said no.
    bool askToDeleteForGood();
    bool isForGood(qsizetype item) const { return m_forGood || m_notToTrash.contains(item); }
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
    QHash<qsizetype, TransferErrorKind> m_notToTrash; // by index in m_items: why
    bool m_cancelled = false;
    QList<DoneObject> m_journal; // what went to the Trash, for undo
    qint64 m_files = 0;
    qint64 m_folders = 0;
};

} // namespace duo::core::transfers_detail
