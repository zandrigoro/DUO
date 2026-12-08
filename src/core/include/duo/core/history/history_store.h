#pragma once

#include "duo/core/history/history_journal.h"
#include "duo/core/state/json_file_store.h"

#include <QDateTime>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThreadPool>

#include <optional>
#include <vector>

namespace duo::core {

// Keeps the history journal in its own file, "history.json" next to the saved state
// (task 018), written as the saved state is (JsonFileStore: debounced, on a worker thread,
// QSaveFile).
//
// Loading: startLoading() reads the file on a worker thread (the app calls it after the first
// paint, so the first window never waits for it); the entries read are merged after the ones
// recorded meanwhile (HistoryJournal::mergeOlder), so no visit is lost. A file that is not a
// history file of DUO is renamed to "history.json.broken-<date and time>" and an empty journal
// is used, without a message. Nothing is written before the file was read.
//
// "Save history" (on by default): off deletes the file and clears the journal; while off,
// the journal still records in memory for this run, but nothing is written. On again: saving
// resumes from that moment (places visited while it was off are written only when visited
// again).
//
// A store without a file path (--no-state, the probes) reads and writes nothing.
class HistoryStore : public QObject
{
    Q_OBJECT

public:
    // `filePath` empty: nothing is read or written.
    HistoryStore(HistoryJournal &journal, QString filePath, bool savingEnabled = true,
                 QObject *parent = nullptr);
    // Waits for a running read and the writes; a pending change that was not flushed is not
    // written.
    ~HistoryStore() override;

    HistoryJournal &journal() const { return m_journal; }
    const QString &filePath() const { return m_file.filePath(); }
    bool isEnabled() const { return m_file.isEnabled(); }

    // Starts reading the file on a worker thread (once). With saving off, a file left over is
    // deleted instead.
    void startLoading();
    // The file was read and merged (or there was nothing to read).
    bool isLoaded() const { return m_load == Load::Done; }
    // Waits for a running read and merges it now.
    void finishLoading();
    // The file read was broken and was renamed to brokenCopy() (empty when that failed).
    bool loadedBrokenFile() const { return m_broken; }
    const QString &brokenCopy() const { return m_brokenCopy; }

    bool savingEnabled() const { return m_saving; }
    // Emits savingEnabledChanged() once for a real change. Off: the journal is cleared and the
    // file deleted.
    void setSavingEnabled(bool enabled);
    // "Clear history": the journal is cleared and the file deleted.
    void clearHistory();

    // For tests: other delays than JsonFileStore::kQuietMs and kMaxDelayMs.
    void setDelays(int quietMs, int maxDelayMs) { m_file.setDelays(quietMs, maxDelayMs); }
    bool hasPendingChange() const { return m_file.hasPendingChange(); }
    // Finishes loading, saves a pending change now and waits until all writes are done.
    void flush();
    int writeCount() const { return m_file.writeCount(); }
    int failedWriteCount() const { return m_file.failedWriteCount(); }

signals:
    void savingEnabledChanged(bool enabled);
    // The file was read and merged.
    void loaded();

private:
    enum class Load {
        NotStarted,
        Reading,
        Done,
    };
    struct ReadOutcome
    {
        std::vector<HistoryEntry> entries;
        bool broken = false;
        QString brokenCopy;
    };

    void applyRead();
    void onJournalChanged();
    QJsonObject snapshot() const;

    HistoryJournal &m_journal;
    JsonFileStore m_file;
    bool m_saving = true;
    // Saving was turned on again during this run at this time: older visits are not written.
    QDateTime m_savingSince;
    Load m_load = Load::NotStarted;
    bool m_changedBeforeLoad = false;
    bool m_broken = false;
    QString m_brokenCopy;
    QThreadPool m_reader;
    QMutex m_readMutex;
    std::optional<ReadOutcome> m_read; // set by the reader, taken by applyRead()
};

} // namespace duo::core
