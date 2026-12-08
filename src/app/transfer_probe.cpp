#include "transfer_probe.h"

#include <QAbstractItemView>
#include <QScrollArea>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QTextStream>
#include <QThread>
#include <QTimer>

#include <functional>

#include "after_first_paint.h"
#include "duo/core/window_metrics.h"
#include "main_window.h"
#include "transfer_status_button.h"
#include "transfers_panel.h"

namespace duo::app {

namespace {

// Slow blocks, fake read failures ("unreadable" in the name) and a full disk ("no-space" in
// the target path), so the scenes look the same on every run.
class ShotsFileSystem : public core::platform::LocalTransferFileSystem
{
public:
    ShotsFileSystem() : LocalTransferFileSystem(256 * 1024) {}

    std::optional<qint64> freeBytes(const QString &folder) override
    {
        if (folder.contains(QLatin1String("no-space")))
            return 12LL * 1024 * 1024;
        return LocalTransferFileSystem::freeBytes(folder);
    }
    core::platform::CopyResult copyFile(const QString &source, const QString &target,
                                        const core::platform::CopyBlockCallback &onBlock) override
    {
        if (QFileInfo(source).fileName().contains(QLatin1String("unreadable"))) {
            core::platform::CopyResult result;
            result.status = core::platform::CopyStatus::ReadFailed;
            result.detail = QStringLiteral("Access is denied.");
            return result;
        }
        return LocalTransferFileSystem::copyFile(source, target, [&onBlock](qint64 bytes) {
            QThread::msleep(40);
            return onBlock(bytes);
        });
    }
};

void writeBytes(const QString &path, qint64 size)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    const QByteArray chunk(1024 * 1024, 'd');
    for (qint64 left = size; left > 0; left -= chunk.size())
        file.write(chunk.constData(), std::min<qint64>(left, chunk.size()));
}

// ---------------------------------------------------------------- measurement

class TransferProbe : public QObject
{
public:
    TransferProbe(MainWindow &window, core::TransferQueue &queue, const QString &logPath)
        : QObject(&window)
        , m_window(window)
        , m_queue(queue)
        , m_log(logPath)
        , m_keep(qEnvironmentVariableIsSet("DUO_TRANSFER_PROBE_KEEP"))
    {
        if (!m_log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("transfer probe: cannot write %s", qPrintable(logPath));
        runAfterFirstPaint(window, [this] { QTimer::singleShot(500, this, [this] { start(); }); });
    }

private:
    void start()
    {
        const QString source = qEnvironmentVariable("DUO_TRANSFER_PROBE_SOURCE");
        const QString target = qEnvironmentVariable("DUO_TRANSFER_PROBE_TARGET");
        connect(&m_queue, &core::TransferQueue::taskFinished, this, [this](quint64 id) {
            if (id == m_id)
                finish();
        });
        m_tick.setTimerType(Qt::PreciseTimer);
        m_tick.setInterval(10);
        connect(&m_tick, &QTimer::timeout, this, [this] {
            const qint64 gap = m_gapClock.restart();
            m_longestGap = std::max(m_longestGap, gap);
            if (gap > 50)
                ++m_gapsOver50;
            if (gap > 16)
                ++m_gapsOver16;
            ++m_ticks;
        });
        if (!qEnvironmentVariableIsSet("DUO_TRANSFER_PROBE_NO_LIST")) {
            m_window.transfersPanel()->show();
            m_window.transfersPanel()->refreshFromQueue();
        }
        m_clock.start();
        m_gapClock.start();
        m_tick.start();
        m_id = m_queue.add(core::TransferKind::Copy, {source}, target);
        log(QStringLiteral("started %1 -> %2").arg(source, target));
    }

    void finish()
    {
        m_tick.stop();
        const qint64 ms = m_clock.elapsed();
        const auto task = m_queue.task(m_id);
        const qint64 bytes = task ? task->doneBytes : 0;
        log(QStringLiteral("done ms %1 files %2 copied %3 bytes %4 MBps %5 failures %6")
                .arg(ms)
                .arg(task ? task->totalFiles : 0)
                .arg(task ? task->copiedFiles : 0)
                .arg(bytes)
                .arg(ms > 0 ? static_cast<double>(bytes) / 1048576.0 / (static_cast<double>(ms) / 1000.0) : 0.0, 0, 'f', 1)
                .arg(task ? task->failures.size() : -1));
        log(QStringLiteral("ui ticks %1 longest_gap_ms %2 gaps_over16 %3 gaps_over50 %4 notifications %5")
                .arg(m_ticks)
                .arg(m_longestGap)
                .arg(m_gapsOver16)
                .arg(m_gapsOver50)
                .arg(m_queue.notificationCount()));
        m_log.flush();
        if (!m_keep)
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
    }

    void log(const QString &line)
    {
        QTextStream(&m_log) << line << '\n';
        m_log.flush();
    }

    MainWindow &m_window;
    core::TransferQueue &m_queue;
    QFile m_log;
    bool m_keep = false;
    quint64 m_id = 0;
    QTimer m_tick;
    QElapsedTimer m_clock;
    QElapsedTimer m_gapClock;
    qint64 m_longestGap = 0;
    int m_gapsOver16 = 0;
    int m_gapsOver50 = 0;
    int m_ticks = 0;
};

// ---------------------------------------------------------------- screenshots

class TransferShots : public QObject
{
public:
    TransferShots(MainWindow &window, core::TransferQueue &queue, core::WindowLayoutState &state,
                  const QString &folder)
        : QObject(&window)
        , m_window(window)
        , m_queue(queue)
        , m_folder(folder)
        , m_data(qEnvironmentVariable("DUO_TRANSFER_SHOTS_DATA"))
    {
        QDir().mkpath(m_folder);
        const QString theme = qEnvironmentVariable("DUO_TRANSFER_SHOTS_THEME");
        if (theme == QLatin1String("dark") || theme == QLatin1String("light")) {
            m_theme = theme;
            state.setTheme(theme == QLatin1String("dark") ? core::ThemeChoice::Dark
                                                          : core::ThemeChoice::Light);
        }
        prepareData();
        runAfterFirstPaint(window, [this] { after(1500, [this] { scene1(); }); });
    }

private:
    QString data(const QString &name) const { return QDir(m_data).filePath(name); }
    void after(int ms, std::function<void()> step) { QTimer::singleShot(ms, this, std::move(step)); }

    void prepareData()
    {
        // Photos to copy: one big file and small ones; a target with a conflict.
        writeBytes(data(QStringLiteral("Фото/відпустка.mp4")), 24LL * 1024 * 1024);
        for (int i = 1; i <= 12; ++i)
            writeBytes(data(QStringLiteral("Фото/IMG_%1.jpg").arg(i, 4, 10, QLatin1Char('0'))), 300 * 1024);
        writeBytes(data(QStringLiteral("Документи/звіт.docx")), 40 * 1024);
        writeBytes(data(QStringLiteral("Документи/unreadable-договір.pdf")), 10 * 1024);
        writeBytes(data(QStringLiteral("Документи/unreadable-рахунок.pdf")), 10 * 1024);
        writeBytes(data(QStringLiteral("Документи/план.xlsx")), 20 * 1024);
        writeBytes(data(QStringLiteral("Архів/звіт.docx")), 25 * 1024);
        QDir().mkpath(data(QStringLiteral("Архів/Фото")));
        QDir().mkpath(data(QStringLiteral("Копія")));
        QDir().mkpath(data(QStringLiteral("no-space")));
        QDir().mkpath(data(QStringLiteral("Копія 2")));
        QDir().mkpath(data(QStringLiteral("Копія 3")));
    }

    void openList()
    {
        TransfersPanel *panel = m_window.transfersPanel();
        panel->refreshFromQueue();
        panel->show();
    }

    // A copy running: the block in the status bar.
    void scene1()
    {
        m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Фото/відпустка.mp4"))},
                            data(QStringLiteral("Архів/Фото")));
        after(4000, [this] {
            grab(QStringLiteral("1-status-block"));
            scene2();
        });
    }

    // Two tasks: one running, one queued.
    void scene2()
    {
        QStringList photos;
        for (int i = 1; i <= 12; ++i)
            photos << data(QStringLiteral("Фото/IMG_%1.jpg").arg(i, 4, 10, QLatin1Char('0')));
        m_queue.add(core::TransferKind::Copy, photos, data(QStringLiteral("Копія")));
        after(400, [this] {
            openList();
            after(500, [this] {
                grab(QStringLiteral("2-list-two-tasks"));
                m_queue.cancelAll();
                after(1000, [this] { scene3(); });
            });
        });
    }

    // A conflict waits for a decision in its row.
    void scene3()
    {
        m_queue.clearFinished();
        m_conflict = m_queue.add(core::TransferKind::Copy,
                                 {data(QStringLiteral("Документи/звіт.docx"))},
                                 data(QStringLiteral("Архів")));
        after(1200, [this] {
            openList();
            after(400, [this] {
                grab(QStringLiteral("3-conflict"));
                m_queue.answer(m_conflict, {core::ConflictChoice::Skip, {}, false});
                after(800, [this] { scene4(); });
            });
        });
    }

    // Failed files with their reasons.
    void scene4()
    {
        m_queue.clearFinished();
        m_queue.add(core::TransferKind::Copy,
                    {data(QStringLiteral("Документи/unreadable-договір.pdf")),
                     data(QStringLiteral("Документи/план.xlsx")),
                     data(QStringLiteral("Документи/unreadable-рахунок.pdf"))},
                    data(QStringLiteral("Копія")));
        after(1500, [this] {
            openList(); // the reasons are open by default (020-fix-3)
            after(400, [this] {
                grab(QStringLiteral("4-failed-files"));
                scene5();
            });
        });
    }

    // Not enough space on the target.
    void scene5()
    {
        m_queue.clearFinished();
        m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Фото"))},
                    data(QStringLiteral("no-space")));
        after(1200, [this] {
            openList();
            after(400, [this] {
                grab(QStringLiteral("5-not-enough-space"));
                scene6();
            });
        });
    }

    // The smallest window, three tasks, and a conflict in the last row: the whole conflict
    // row is in view, "For all" before the choices (020-fix-3).
    void scene6()
    {
        m_queue.clearFinished();
        m_window.transfersPanel()->hide();
        m_window.showNormal();
        m_window.resize(core::minimumWindowSize());
        m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Документи/план.xlsx"))},
                    data(QStringLiteral("Копія 2")));
        m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Фото/відпустка.mp4"))},
                    data(QStringLiteral("Копія 2")));
        m_conflict = m_queue.add(core::TransferKind::Copy,
                                 {data(QStringLiteral("Документи/звіт.docx"))},
                                 data(QStringLiteral("Архів")));
        after(1500, [this] {
            clickBlock();
            after(600, [this] {
                checkInView(QStringLiteral("6-conflict-smallest-window"));
                grab(QStringLiteral("6-conflict-smallest-window"));
                m_queue.cancelAll();
                after(800, [this] { scene7(); });
            });
        });
    }

    // "Transfers: something failed" in the block; one click opens the list at the failed
    // task, its reasons open, though it is below two other tasks.
    void scene7()
    {
        m_queue.clearFinished();
        m_window.transfersPanel()->hide();
        m_queue.add(core::TransferKind::Copy,
                    {data(QStringLiteral("Фото/IMG_0001.jpg"))}, data(QStringLiteral("Копія 3")));
        m_queue.add(core::TransferKind::Copy,
                    {data(QStringLiteral("Фото/IMG_0002.jpg"))}, data(QStringLiteral("Копія 3")));
        m_queue.add(core::TransferKind::Copy,
                    {data(QStringLiteral("Документи/unreadable-договір.pdf")),
                     data(QStringLiteral("Документи/звіт.docx"))},
                    data(QStringLiteral("Копія 3")));
        after(800, [this] {
            after(2500, [this] {
                grab(QStringLiteral("7a-something-failed-block"));
                clickBlock();
                after(600, [this] {
                    checkInView(QStringLiteral("7b-something-failed-opened"));
                    grab(QStringLiteral("7b-something-failed-opened"));
                    m_queue.cancelAllAndWait(); // no "transfers are running" question on exit
                    QTimer::singleShot(200, qApp, &QCoreApplication::quit);
                });
            });
        });
    }

    void clickBlock()
    {
        if (auto *block = m_window.findChild<TransferStatusButton *>())
            block->click();
    }

    // Writes to DUO_TRANSFER_SHOTS_LOG whether the row that needs attention is wholly in view.
    void checkInView(const QString &scene)
    {
        const QString path = qEnvironmentVariable("DUO_TRANSFER_SHOTS_LOG");
        if (path.isEmpty())
            return;
        QFile file(path);
        if (!file.open(QIODevice::Append | QIODevice::Text))
            return;
        QTextStream out(&file);
        TransfersPanel *panel = m_window.transfersPanel();
        auto *viewport = panel->findChild<QScrollArea *>()->viewport();
        const QRect view(viewport->mapToGlobal(QPoint(0, 0)), viewport->size());
        out << scene << " window " << m_window.width() << 'x' << m_window.height()
            << " panel " << panel->height() << '\n';
        for (TransferRow *row : panel->findChildren<TransferRow *>()) {
            if (!row->needsDecision() && !row->hasProblem())
                continue;
            const QRect rect(row->mapToGlobal(QPoint(0, 0)), row->size());
            out << "  row " << row->id() << (row->needsDecision() ? " decision" : " problem")
                << " in view: " << (view.contains(rect) ? "yes" : "NO");
            for (QWidget *part : row->findChildren<QWidget *>()) {
                if (!part->isVisible())
                    continue;
                const QRect partRect(part->mapToGlobal(QPoint(0, 0)), part->size());
                if (!view.contains(partRect))
                    out << " [cut: " << part->metaObject()->className() << ' '
                        << (qobject_cast<QAbstractButton *>(part)
                                ? qobject_cast<QAbstractButton *>(part)->text()
                                : QString())
                        << ']';
            }
            out << '\n';
        }
    }

    void grab(const QString &name)
    {
        m_window.raise();
        QScreen *screen = m_window.screen();
        const QRect frame = m_window.frameGeometry();
        const QRect area = screen->geometry();
        const QPixmap shot = screen->grabWindow(0, frame.x() - area.x(), frame.y() - area.y(),
                                                frame.width(), frame.height());
        const int scale = qRound(m_window.devicePixelRatioF() * 100);
        const QString suffix = m_theme.isEmpty() ? QString() : QLatin1Char('-') + m_theme;
        shot.save(QDir(m_folder).filePath(
            QStringLiteral("%1-%2%3.png").arg(name).arg(scale).arg(suffix)));
    }

    MainWindow &m_window;
    core::TransferQueue &m_queue;
    QString m_folder;
    QString m_data;
    QString m_theme;
    quint64 m_conflict = 0;
};

} // namespace

std::shared_ptr<core::platform::TransferFileSystem> transferProbeFileSystem()
{
    if (qEnvironmentVariable("DUO_TRANSFER_SHOTS").isEmpty())
        return nullptr;
    return std::make_shared<ShotsFileSystem>();
}

void installTransferProbe(MainWindow &window, core::TransferQueue &queue,
                          core::WindowLayoutState &state)
{
    const QString log = qEnvironmentVariable("DUO_TRANSFER_PROBE");
    if (!log.isEmpty())
        new TransferProbe(window, queue, log);
    const QString shots = qEnvironmentVariable("DUO_TRANSFER_SHOTS");
    if (!shots.isEmpty() && !qEnvironmentVariable("DUO_TRANSFER_SHOTS_DATA").isEmpty())
        new TransferShots(window, queue, state, shots);
}

} // namespace duo::app
