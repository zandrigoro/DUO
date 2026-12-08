#include "duo/core/state/json_file_store.h"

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

JsonFileStore::JsonFileStore(QString filePath, QObject *parent)
    : QObject(parent)
    , m_filePath(std::move(filePath))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &JsonFileStore::save);
    m_writer.setMaxThreadCount(1); // one write at a time, in order
}

JsonFileStore::~JsonFileStore()
{
    m_writer.waitForDone();
}

JsonFileStore::ReadResult JsonFileStore::read(const QString &filePath)
{
    ReadResult result;
    if (filePath.isEmpty() || !QFileInfo::exists(filePath))
        return result;
    QFile file(filePath);
    if (file.open(QIODevice::ReadOnly)) {
        QJsonParseError error; // set by fromJson()
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
        file.close();
        if (error.error == QJsonParseError::NoError && document.isObject()) {
            result.object = document.object();
            return result;
        }
    }
    result.broken = true;
    result.brokenCopy = renameBroken(filePath);
    return result;
}

QString JsonFileStore::renameBroken(const QString &filePath)
{
    // Kept for the user: "<name>.broken-<date-time>".
    const QString base = filePath + QStringLiteral(".broken-")
                         + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString target = base;
    for (int i = 2; QFileInfo::exists(target) && i < 100; ++i)
        target = base + QLatin1Char('-') + QString::number(i);
    if (QFile::rename(filePath, target))
        return target;
    return {};
}

void JsonFileStore::setDelays(int quietMs, int maxDelayMs)
{
    m_quietMs = std::max(0, quietMs);
    m_maxDelayMs = std::max(m_quietMs, maxDelayMs);
}

void JsonFileStore::markChanged()
{
    if (!isEnabled())
        return;
    if (!m_dirty)
        m_firstChange.start();
    m_dirty = true;
    scheduleSave();
}

void JsonFileStore::dropPendingChange()
{
    m_timer.stop();
    m_dirty = false;
    m_firstChange.invalidate();
}

void JsonFileStore::scheduleSave()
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

void JsonFileStore::saveNow()
{
    if (!isEnabled())
        return;
    m_onDisk = {};
    m_dirty = true;
    save();
}

void JsonFileStore::save()
{
    m_timer.stop();
    if (!m_dirty || !m_snapshot)
        return;
    m_dirty = false;
    m_firstChange.invalidate();

    QElapsedTimer timer;
    timer.start();
    const QJsonObject snapshot = m_snapshot();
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

void JsonFileStore::flush()
{
    if (m_dirty)
        save();
    waitForWrites();
}

void JsonFileStore::waitForWrites()
{
    m_writer.waitForDone();
}

bool JsonFileStore::removeFile()
{
    dropPendingChange();
    waitForWrites();
    m_onDisk = {};
    if (!isEnabled() || !QFileInfo::exists(m_filePath))
        return true;
    return QFile::remove(m_filePath);
}

double JsonFileStore::lastWriteMs() const
{
    QMutexLocker lock(&m_timeMutex);
    return m_lastWriteMs;
}

} // namespace duo::core
