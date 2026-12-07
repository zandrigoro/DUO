#pragma once

#include "duo/core/state/saved_state.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <functional>

namespace duo::core {

// Keeps the saved state in one JSON file (task 017).
//
// Loading: load() reads the file once at start. A file that cannot be read or parsed, or is
// not a saved state of DUO, is renamed to "<name>.broken-<date and time>" and the defaults
// are used; LoadResult::broken says so (the window says it once). A file from a newer DUO
// (a higher "version") is read as far as it is known and not overwritten until something
// changes.
//
// Saving: markChanged() is called for every change. The state is saved kQuietMs after the
// last change, but no later than kMaxDelayMs after the first unsaved one while changes keep
// coming. A save takes a snapshot on the calling (UI) thread (the snapshot function and its
// JSON form) and writes it on a worker thread through QSaveFile: a temporary file in the same
// folder, renamed over the old file when complete, so the file is never half written.
// Writes run one at a time, in order. A snapshot equal to what the file already holds is not
// written. flush() (on a normal exit) saves a pending change at once and waits for the
// writes to finish.
//
// A store without a file path (start option --no-state) reads nothing and writes nothing.
class StateStore : public QObject
{
    Q_OBJECT

public:
    static constexpr int kQuietMs = 1000;
    static constexpr int kMaxDelayMs = 5000;

    struct LoadResult
    {
        SavedState state;
        // A file was there and gave the state (also for a newer version).
        bool fromFile = false;
        // The file was broken: renamed to `brokenCopy` (empty when even that failed).
        bool broken = false;
        QString brokenCopy;
        // Written by a newer DUO.
        bool newerVersion = false;
    };

    // `filePath` empty: no state is read or written.
    explicit StateStore(QString filePath, QObject *parent = nullptr);
    // Waits for running writes; a pending change that was not flushed is not written.
    ~StateStore() override;

    const QString &filePath() const { return m_filePath; }
    bool isEnabled() const { return !m_filePath.isEmpty(); }

    LoadResult load(const SavedState &defaults);

    // What is saved: called on the UI thread when a save starts.
    void setSnapshot(std::function<SavedState()> snapshot) { m_snapshot = std::move(snapshot); }

    // For tests: other delays than kQuietMs and kMaxDelayMs.
    void setDelays(int quietMs, int maxDelayMs);

    // Something that is saved has changed.
    void markChanged();
    // A change is waiting to be saved.
    bool hasPendingChange() const { return m_dirty; }
    // Saves a pending change now and waits until all writes are done.
    void flush();
    // Takes a snapshot and writes it now, even when nothing changed (for the probe that times
    // a save). Does not wait for the write.
    void saveNow();
    // Waits until the writes started so far are done.
    void waitForWrites();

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
    std::function<SavedState()> m_snapshot;
    int m_quietMs = kQuietMs;
    int m_maxDelayMs = kMaxDelayMs;
    QTimer m_timer;
    QElapsedTimer m_firstChange; // since the first unsaved change
    bool m_dirty = false;
    // The state the file holds (as read, or as last written), in the form this DUO writes.
    QJsonObject m_onDisk;
    QThreadPool m_writer;
    std::atomic<int> m_writes{0};
    std::atomic<int> m_failedWrites{0};
    double m_lastSnapshotMs = 0;
    mutable QMutex m_timeMutex;
    double m_lastWriteMs = 0;
};

} // namespace duo::core
