#pragma once

#include "duo/core/state/json_file_store.h"
#include "duo/core/state/saved_state.h"

#include <QObject>
#include <QString>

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
// Saving (JsonFileStore): markChanged() is called for every change. The state is saved
// kQuietMs after the last change, but no later than kMaxDelayMs after the first unsaved one
// while changes keep coming. A save takes a snapshot on the calling (UI) thread (the snapshot
// function and its JSON form) and writes it on a worker thread through QSaveFile: a temporary
// file in the same folder, renamed over the old file when complete, so the file is never half
// written. Writes run one at a time, in order. A snapshot equal to what the file already holds
// is not written. flush() (on a normal exit) saves a pending change at once and waits for the
// writes to finish.
//
// A store without a file path (start option --no-state) reads nothing and writes nothing.
class StateStore : public QObject
{
    Q_OBJECT

public:
    static constexpr int kQuietMs = JsonFileStore::kQuietMs;
    static constexpr int kMaxDelayMs = JsonFileStore::kMaxDelayMs;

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

    const QString &filePath() const { return m_file.filePath(); }
    bool isEnabled() const { return m_file.isEnabled(); }

    LoadResult load(const SavedState &defaults);

    // What is saved: called on the UI thread when a save starts.
    void setSnapshot(std::function<SavedState()> snapshot);

    // For tests: other delays than kQuietMs and kMaxDelayMs.
    void setDelays(int quietMs, int maxDelayMs) { m_file.setDelays(quietMs, maxDelayMs); }

    // Something that is saved has changed.
    void markChanged() { m_file.markChanged(); }
    // A change is waiting to be saved.
    bool hasPendingChange() const { return m_file.hasPendingChange(); }
    // Saves a pending change now and waits until all writes are done.
    void flush() { m_file.flush(); }
    // Takes a snapshot and writes it now, even when nothing changed (for the probe that times
    // a save). Does not wait for the write.
    void saveNow() { m_file.saveNow(); }
    // Waits until the writes started so far are done.
    void waitForWrites() { m_file.waitForWrites(); }

    // Files written so far, and the failed writes (for tests and probes).
    int writeCount() const { return m_file.writeCount(); }
    int failedWriteCount() const { return m_file.failedWriteCount(); }
    // Time of the last save: the snapshot on the UI thread (incl. its JSON form), and the
    // write on the worker thread (to JSON text, written, renamed), in milliseconds.
    double lastSnapshotMs() const { return m_file.lastSnapshotMs(); }
    double lastWriteMs() const { return m_file.lastWriteMs(); }

signals:
    // A write failed (the folder cannot be created, the disk is full, ...). The file keeps its
    // last complete version.
    void writeFailed(const QString &error);

private:
    JsonFileStore m_file;
};

} // namespace duo::core
