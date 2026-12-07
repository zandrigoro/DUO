#include "duo/core/state/state_store.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMetaObject>
#include <QMutexLocker>
#include <QSaveFile>

#include <algorithm>
#include <utility>

namespace duo::core {

namespace {

// Moves a broken file out of the way, keeping it for the user: "<name>.broken-<date-time>".
// Returns the new path, or empty when it could not be moved.
QString moveBrokenFile(const QString &path)
{
    const QString base = path + QStringLiteral(".broken-")
                         + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString target = base;
    for (int i = 2; QFileInfo::exists(target) && i < 100; ++i)
        target = base + QLatin1Char('-') + QString::number(i);
    if (QFile::rename(path, target))
        return target;
    return {};
}

} // namespace

StateStore::StateStore(QString filePath, QObject *parent)
    : QObject(parent)
    , m_filePath(std::move(filePath))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &StateStore::save);
    m_writer.setMaxThreadCount(1); // one write at a time, in order
}

StateStore::~StateStore()
{
    m_writer.waitForDone();
}

void StateStore::setDelays(int quietMs, int maxDelayMs)
{
    m_quietMs = std::max(0, quietMs);
    m_maxDelayMs = std::max(m_quietMs, maxDelayMs);
}

StateStore::LoadResult StateStore::load(const SavedState &defaults)
{
    LoadResult result;
    result.state = defaults;
    if (!isEnabled() || !QFileInfo::exists(m_filePath))
        return result;

    QFile file(m_filePath);
    json::StateReadResult read = json::StateReadResult::Invalid;
    SavedState state = defaults;
    if (file.open(QIODevice::ReadOnly)) {
        QJsonParseError error; // set by fromJson()
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
        file.close();
        if (error.error == QJsonParseError::NoError && document.isObject())
            state = json::savedStateFromJson(document.object(), defaults, &read);
    }

    if (read == json::StateReadResult::Invalid) {
        result.broken = true;
        result.brokenCopy = moveBrokenFile(m_filePath);
        return result;
    }
    result.state = std::move(state);
    result.fromFile = true;
    result.newerVersion = read == json::StateReadResult::NewerVersion;
    // What the file holds, in the form this DUO writes: a save of the same state is skipped,
    // so a newer version's file is only replaced after a real change.
    m_onDisk = json::toJson(result.state);
    return result;
}

void StateStore::markChanged()
{
    if (!isEnabled())
        return;
    if (!m_dirty)
        m_firstChange.start();
    m_dirty = true;
    scheduleSave();
}

void StateStore::scheduleSave()
{
    const qint64 waited = m_firstChange.isValid() ? m_firstChange.elapsed() : 0;
    const qint64 left = m_maxDelayMs - waited;
    if (left <= 0) {
        save();
        return;
    }
    // Restarted by every change (a quiet moment), but never past the longest delay.
    m_timer.start(static_cast<int>(std::min<qint64>(m_quietMs, left)));
}

void StateStore::saveNow()
{
    if (!isEnabled())
        return;
    m_onDisk = {};
    m_dirty = true;
    save();
}

void StateStore::save()
{
    m_timer.stop();
    if (!m_dirty || !m_snapshot)
        return;
    m_dirty = false;
    m_firstChange.invalidate();

    QElapsedTimer timer;
    timer.start();
    const QJsonObject snapshot = json::toJson(m_snapshot());
    m_lastSnapshotMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
    if (snapshot == m_onDisk)
        return; // the file already holds this
    m_onDisk = snapshot;

    m_writer.start([this, snapshot, path = m_filePath] {
        QElapsedTimer writeTimer;
        writeTimer.start();
        QString error;
        const QFileInfo info(path);
        if (!QDir().mkpath(info.absolutePath())) {
            error = QStringLiteral("cannot create the folder %1").arg(info.absolutePath());
        } else {
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly)
                || file.write(QJsonDocument(snapshot).toJson(QJsonDocument::Indented)) < 0
                || !file.commit()) {
                error = file.errorString();
            }
        }
        {
            QMutexLocker lock(&m_timeMutex);
            m_lastWriteMs = static_cast<double>(writeTimer.nsecsElapsed()) / 1e6;
        }
        if (error.isEmpty()) {
            ++m_writes;
            return;
        }
        ++m_failedWrites;
        QMetaObject::invokeMethod(
            this,
            [this, error] {
                m_onDisk = {}; // not known what the file holds: the next save writes
                emit writeFailed(error);
            },
            Qt::QueuedConnection);
    });
}

void StateStore::flush()
{
    if (m_dirty)
        save();
    waitForWrites();
}

void StateStore::waitForWrites()
{
    m_writer.waitForDone();
}

double StateStore::lastWriteMs() const
{
    QMutexLocker lock(&m_timeMutex);
    return m_lastWriteMs;
}

} // namespace duo::core
