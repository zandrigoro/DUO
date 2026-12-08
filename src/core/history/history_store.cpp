#include "duo/core/history/history_store.h"

#include <QMetaObject>
#include <QMutexLocker>

#include <utility>

namespace duo::core {

HistoryStore::HistoryStore(HistoryJournal &journal, QString filePath, bool savingEnabled,
                           QObject *parent)
    : QObject(parent)
    , m_journal(journal)
    , m_file(std::move(filePath))
    , m_saving(savingEnabled)
{
    m_reader.setMaxThreadCount(1);
    m_file.setSnapshot([this] { return snapshot(); });
    connect(&m_journal, &HistoryJournal::changed, this, &HistoryStore::onJournalChanged);
}

HistoryStore::~HistoryStore()
{
    m_reader.waitForDone();
}

void HistoryStore::startLoading()
{
    if (m_load != Load::NotStarted)
        return;
    if (!isEnabled()) {
        m_load = Load::Done;
        return;
    }
    if (!m_saving) {
        // Nothing is kept while history is not saved: a file left over goes.
        m_file.removeFile();
        m_load = Load::Done;
        return;
    }
    m_load = Load::Reading;
    m_reader.start([this, path = m_file.filePath(), comparer = m_journal.comparer()] {
        ReadOutcome outcome;
        const JsonFileStore::ReadResult file = JsonFileStore::read(path);
        if (file.broken) {
            outcome.broken = true;
            outcome.brokenCopy = file.brokenCopy;
        } else if (file.object) {
            bool valid = false;
            outcome.entries = json::historyFromJson(*file.object, comparer, &valid);
            if (!valid) {
                outcome.broken = true;
                outcome.brokenCopy = JsonFileStore::renameBroken(path);
            }
        }
        {
            QMutexLocker lock(&m_readMutex);
            m_read = std::move(outcome);
        }
        QMetaObject::invokeMethod(this, &HistoryStore::applyRead, Qt::QueuedConnection);
    });
}

void HistoryStore::finishLoading()
{
    if (m_load != Load::Reading)
        return;
    m_reader.waitForDone();
    applyRead();
}

void HistoryStore::applyRead()
{
    std::optional<ReadOutcome> outcome;
    {
        QMutexLocker lock(&m_readMutex);
        outcome = std::exchange(m_read, std::nullopt);
    }
    if (m_load != Load::Reading || !outcome)
        return; // already applied (finishLoading)
    m_load = Load::Done;
    m_broken = outcome->broken;
    m_brokenCopy = outcome->brokenCopy;
    if (!m_broken) {
        // What the file holds, in the form this DUO writes: no write when nothing changes.
        m_file.setOnDisk(json::historyToJson(outcome->entries));
    }
    m_journal.mergeOlder(std::move(outcome->entries)); // may notify: saved when it changed
    if (m_changedBeforeLoad)
        m_file.markChanged();
    emit loaded();
}

void HistoryStore::onJournalChanged()
{
    if (!m_saving)
        return;
    if (m_load == Load::Reading || m_load == Load::NotStarted) {
        // Not written before the file is read: that would replace the older entries.
        m_changedBeforeLoad = true;
        return;
    }
    m_file.markChanged();
}

QJsonObject HistoryStore::snapshot() const
{
    if (!m_savingSince.isValid())
        return json::historyToJson(m_journal.entries());
    std::vector<HistoryEntry> since;
    for (const HistoryEntry &entry : m_journal.entries()) {
        if (entry.visited >= m_savingSince)
            since.push_back(entry);
    }
    return json::historyToJson(since);
}

void HistoryStore::setSavingEnabled(bool enabled)
{
    if (enabled == m_saving)
        return;
    if (!enabled) {
        finishLoading();
        m_saving = false;
        m_journal.clear();
        m_file.removeFile();
        m_load = Load::Done; // nothing left to read
    } else {
        m_saving = true;
        m_savingSince = QDateTime::currentDateTimeUtc();
        m_file.markChanged();
    }
    emit savingEnabledChanged(enabled);
}

void HistoryStore::clearHistory()
{
    finishLoading();
    m_journal.clear();
    m_file.removeFile();
    m_load = Load::Done; // nothing left to read
}

void HistoryStore::flush()
{
    finishLoading();
    if (m_saving)
        m_file.flush();
    else
        m_file.waitForWrites();
}

} // namespace duo::core
