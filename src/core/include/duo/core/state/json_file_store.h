#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <functional>
#include <optional>

namespace duo::core {

// One JSON file of DUO's own data, written the safe way (tasks 017 and 018): the saved state
// (StateStore) and the history journal (HistoryStore) use it.
//
// Reading: read() reads the file once. A file that cannot be read or is not a JSON object is
// renamed to "<name>.broken-<date and time>" (renameBroken() does the same for a file whose
// content the caller cannot use), so the next start finds no file and says nothing.
//
// Saving: markChanged() is called for every change. The file is saved kQuietMs after the
// last change, but no later than kMaxDelayMs after the first unsaved one while changes keep
// coming. A save takes a snapshot on the calling (UI) thread and writes it on a worker thread
// through QSaveFile: a temporary file in the same folder, renamed over the old file when
// complete, so the file is never half written. Writes run one at a time, in order. A snapshot
// equal to what the file already holds is not written. flush() saves a pending change at once
// and waits for the writes to finish.
//
// A store without a file path reads nothing and writes nothing.
class JsonFileStore : public QObject
{
    Q_OBJECT

public:
    static constexpr int kQuietMs = 1000;
    static constexpr int kMaxDelayMs = 5000;

    struct ReadResult
    {
        // The file's JSON object; empty when there was no file or it was broken.
        std::optional<QJsonObject> object;
        // The file was broken: renamed to `brokenCopy` (empty when even that failed).
        bool broken = false;
        QString brokenCopy;
    };

    explicit JsonFileStore(QString filePath, QObject *parent = nullptr);
    // Waits for running writes; a pending change that was not flushed is not written.
    ~JsonFileStore() override;

    const QString &filePath() const { return m_filePath; }
    bool isEnabled() const { return !m_filePath.isEmpty(); }

    // Reads the file (any thread; it touches no member).
    static ReadResult read(const QString &filePath);
    // Moves a file that is not usable out of the way; returns the new path (empty: failed).
    static QString renameBroken(const QString &filePath);

    // What the file holds now (as read and normalized, or empty): a save of the same object
    // is skipped.
    void setOnDisk(QJsonObject object) { m_onDisk = std::move(object); }

    // What is saved: called on the UI thread when a save starts.
    void setSnapshot(std::function<QJsonObject()> snapshot) { m_snapshot = std::move(snapshot); }

    // For tests: other delays than kQuietMs and kMaxDelayMs.
    void setDelays(int quietMs, int maxDelayMs);

    // Something that is saved has changed.
    void markChanged();
    bool hasPendingChange() const { return m_dirty; }
    // Forgets a pending change (nothing is written for it).
    void dropPendingChange();
    // Saves a pending change now and waits until all writes are done.
    void flush();
    // Takes a snapshot and writes it now, even when nothing changed. Does not wait.
    void saveNow();
    // Waits until the writes started so far are done.
    void waitForWrites();
    // Forgets a pending change, waits for the writes and deletes the file. True when there is
    // no file afterwards.
    bool removeFile();

    // Files written so far, and the failed writes (for tests and probes).
    int writeCount() const { return m_writes.load(); }
    int failedWriteCount() const { return m_failedWrites.load(); }
    // Time of the last save: the snapshot on the UI thread, and the write on the worker
    // thread (to JSON text, written, renamed), in milliseconds.
    double lastSnapshotMs() const { return m_lastSnapshotMs; }
    double lastWriteMs() const;

signals:
    // A write failed (the folder cannot be created, the disk is full, ...). The file keeps its
    // last complete version.
    void writeFailed(const QString &error);

private:
    void save();
    void scheduleSave();

    QString m_filePath;
    std::function<QJsonObject()> m_snapshot;
    int m_quietMs = kQuietMs;
    int m_maxDelayMs = kMaxDelayMs;
    QTimer m_timer;
    QElapsedTimer m_firstChange; // since the first unsaved change
    bool m_dirty = false;
    // What the file holds (as read, or as last written), in the form this DUO writes.
    QJsonObject m_onDisk;
    QThreadPool m_writer;
    std::atomic<int> m_writes{0};
    std::atomic<int> m_failedWrites{0};
    double m_lastSnapshotMs = 0;
    mutable QMutex m_timeMutex;
    double m_lastWriteMs = 0;
};

} // namespace duo::core
