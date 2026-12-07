#include "state_probe.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <utility>

#include "duo/core/state/state_store.h"

namespace duo::app {

namespace {

constexpr int kSaves = 20;
constexpr int kSaveIntervalMs = 250;
constexpr int kStartDelayMs = 1500;
constexpr int kIdleMs = 1000;
constexpr double kNearSaveMs = 50;

class StateProbe : public QObject
{
public:
    StateProbe(QWidget &window, core::StateStore &store, QString path)
        : QObject(&window)
        , m_store(store)
        , m_path(std::move(path))
    {
        m_tick.setTimerType(Qt::PreciseTimer);
        m_tick.setInterval(1);
        connect(&m_tick, &QTimer::timeout, this, [this] {
            const double now = static_cast<double>(m_clock.nsecsElapsed()) / 1e6;
            const double gap = now - m_lastTick;
            m_longestGap = std::max(m_longestGap, gap);
            // A gap that holds a save (it started before the save and ends within 50 ms).
            if (m_saveAt >= 0 && m_lastTick <= m_saveAt + 0.001 && now - m_saveAt < kNearSaveMs)
                m_saveGap = std::max(m_saveGap, gap);
            m_lastTick = now;
        });
        QTimer::singleShot(kStartDelayMs, this, [this] { startIdle(); });
    }

private:
    void startGapClock()
    {
        m_clock.start();
        m_lastTick = 0;
        m_longestGap = 0;
        m_tick.start();
    }

    void startIdle()
    {
        startGapClock();
        QTimer::singleShot(kIdleMs, this, [this] {
            m_idleGap = m_longestGap;
            startGapClock();
            saveNext();
        });
    }

    void saveNext()
    {
        if (m_done > 0) {
            m_store.waitForWrites(); // done long ago: the next save is 250 ms later
            m_lines << QStringLiteral("save %1 snapshot_ms %2 write_ms %3 bytes %4")
                           .arg(m_done)
                           .arg(m_store.lastSnapshotMs(), 0, 'f', 3)
                           .arg(m_store.lastWriteMs(), 0, 'f', 3)
                           .arg(QFileInfo(m_store.filePath()).size());
        }
        if (m_done == kSaves) {
            finish();
            return;
        }
        ++m_done;
        m_saveAt = static_cast<double>(m_clock.nsecsElapsed()) / 1e6;
        m_store.saveNow();
        QTimer::singleShot(kSaveIntervalMs, this, [this] { saveNext(); });
    }

    void finish()
    {
        m_tick.stop();
        m_lines << QStringLiteral("idle_longest_gap_ms %1").arg(m_idleGap, 0, 'f', 3)
                << QStringLiteral("saving_longest_gap_ms %1").arg(m_longestGap, 0, 'f', 3)
                << QStringLiteral("gap_holding_a_save_longest_ms %1").arg(m_saveGap, 0, 'f', 3)
                << QStringLiteral("failed_writes %1").arg(m_store.failedWriteCount());
        QFile file(m_path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            QTextStream out(&file);
            for (const QString &line : std::as_const(m_lines))
                out << line << '\n';
        }
        QCoreApplication::quit();
    }

    core::StateStore &m_store;
    QString m_path;
    QTimer m_tick;
    QElapsedTimer m_clock;
    double m_lastTick = 0;
    double m_longestGap = 0;
    double m_idleGap = 0;
    double m_saveAt = -1;
    double m_saveGap = 0;
    int m_done = 0;
    QStringList m_lines;
};

} // namespace

void installStateProbe(QWidget &window, core::StateStore &store)
{
    const QString path = qEnvironmentVariable("DUO_STATE_PROBE");
    if (path.isEmpty())
        return;
    new StateProbe(window, store, path);
}

} // namespace duo::app
