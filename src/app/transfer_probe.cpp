#include "transfer_probe.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QStatusBar>
#include <QKeyEvent>
#include <QMouseEvent>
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
#include "file_list_view.h"
#include "pane_widget.h"
#include "transfer_texts.h"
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
                    m_queue.cancelAllAndWait();
                    after(300, [this] { scene8(); });
                });
            });
        });
    }

    // Opens the list with a click on the block, unless it is open already (a decision opens
    // it by itself since 020-fix-5).
    void clickBlock()
    {
        if (m_window.transfersPanel()->isVisible())
            return;
        if (auto *block = m_window.findChild<TransferStatusButton *>())
            block->click();
    }

    // ------------------------------------------------ 020-fix-5: checks and scenes 8-10

    void check(const QString &name, bool ok, const QString &detail = {})
    {
        const QString path = qEnvironmentVariable("DUO_TRANSFER_SHOTS_LOG");
        if (path.isEmpty())
            return;
        QFile file(path);
        if (!file.open(QIODevice::Append | QIODevice::Text))
            return;
        QTextStream(&file) << (ok ? "PASS " : "FAIL ") << name
                           << (detail.isEmpty() ? QString() : QStringLiteral(" (") + detail + QLatin1Char(')'))
                           << '\n';
    }

    TransferStatusButton *block() const { return m_window.transferButton(); }
    TransfersPanel *panel() const { return m_window.transfersPanel(); }
    bool panelHasFocus() const
    {
        const QWidget *focus = QApplication::focusWidget();
        return focus && panel()->isAncestorOf(focus);
    }
    int listedRows() const
    {
        panel()->refreshFromQueue(); // a hidden list is not kept up to date
        int rows = 0;
        for (const TransferRow *row : panel()->findChildren<TransferRow *>())
            rows += panel()->row(row->id()) == row ? 1 : 0; // removed rows wait for deleteLater
        return rows;
    }

    // The same scene in the smallest window and in a wide one.
    void grabBoth(const QString &name, std::function<void()> next)
    {
        m_window.resize(core::minimumWindowSize());
        after(400, [this, name, next] {
            grab(name + QStringLiteral("-780"));
            const QRect area = m_window.screen()->availableGeometry();
            m_window.resize(std::min(1900, area.width() - 20), core::minimumWindowSize().height());
            m_window.move(area.left() + 5, m_window.y());
            after(400, [this, name, next] {
                grab(name + QStringLiteral("-wide"));
                m_window.resize(core::minimumWindowSize());
                after(300, next);
            });
        });
    }

    void sendKey(QWidget *to, int key)
    {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QCoreApplication::sendEvent(to, &press);
        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
        QCoreApplication::sendEvent(to, &release);
    }

    void sendClick(QWidget *to)
    {
        const QPointF local = QRectF(to->rect()).center();
        const QPointF global = to->mapToGlobal(local);
        QMouseEvent press(QEvent::MouseButtonPress, local, global, Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QCoreApplication::sendEvent(to, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, local, global, Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(to, &release);
    }

    // The author's case, part 1: folder "02" copied from A to B ends well. Not listed; the
    // block shows the result until the next click or key, not earlier than 1.5 s, not while
    // DUO is in the background; that key still does its job.
    void scene8()
    {
        m_queue.clearFinished();
        panel()->hide();
        for (int i = 1; i <= 12; ++i)
            writeBytes(data(QStringLiteral("A/02/doc-%1.txt").arg(i, 2, 10, QLatin1Char('0'))), 4 * 1024);
        QDir().mkpath(data(QStringLiteral("B")));
        m_window.resize(core::minimumWindowSize());
        m_window.activateWindow();
        m_window.pane(core::PaneSide::Left)->listView()->setFocus();
        m_first = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("A/02"))},
                              data(QStringLiteral("B")));
        after(2500, [this] {
            const auto info = m_queue.task(m_first);
            check(QStringLiteral("copy A->B ended well"),
                  info && info->state == core::TransferState::Done && info->failures.isEmpty());
            check(QStringLiteral("successful task not in the list"),
                  listedRows() == 0 && !panel()->row(m_first),
                  QStringLiteral("rows %1").arg(listedRows()));
            check(QStringLiteral("panel did not open for a task that ended well"), !panel()->isVisible());
            check(QStringLiteral("result shown in the block"), block()->showsResult(),
                  block()->shownText());
            grabBoth(QStringLiteral("9-result-in-block"), [this] { scene8Input(); });
        });
    }

    void scene8Input()
    {
        // Input in the first 1.5 s: a new result, then a key at once.
        block()->showResult(block()->shownText(), m_first);
        QWidget *list = m_window.pane(core::PaneSide::Left)->listView();
        sendKey(list, Qt::Key_End);
        check(QStringLiteral("key in the first 1.5 s keeps the result"), block()->showsResult());

        // DUO in the background: another window of this program is active for 2 s.
        auto *other = new QWidget(nullptr, Qt::Tool);
        other->resize(200, 100);
        other->show();
        other->activateWindow();
        after(600, [this, other, list] {
            const bool background = !m_window.isActiveWindow();
            block()->showResult(block()->shownText(), m_first); // appears while DUO is in the background
            after(2000, [this, other, list, background] {
                other->close();
                other->deleteLater();
                m_window.activateWindow();
                after(150, [this, list, background] {
                    sendKey(list, Qt::Key_Home);
                    check(QStringLiteral("result waits while DUO is in the background"),
                          block()->showsResult(),
                          background ? QStringLiteral("DUO was in the background")
                                     : QStringLiteral("DUO stayed active, check not meaningful"));
                    after(TransferStatusButton::kResultMinMs + 200, [this, list] {
                        const int before = qobject_cast<QAbstractItemView *>(list)->currentIndex().row();
                        sendKey(list, Qt::Key_Down);
                        const int afterRow = qobject_cast<QAbstractItemView *>(list)->currentIndex().row();
                        check(QStringLiteral("next key hides the result"), !block()->showsResult());
                        check(QStringLiteral("that key still did its job"), afterRow == before + 1,
                              QStringLiteral("row %1 -> %2").arg(before).arg(afterRow));
                        // The same with a click: "One pane" still switches.
                        block()->showResult(QStringLiteral("x"), m_first);
                        after(TransferStatusButton::kResultMinMs + 200, [this] {
                            QPushButton *onePane = nullptr;
                            for (QPushButton *button : m_window.findChildren<QPushButton *>()) {
                                if (button->isCheckable() && button->text() == MainWindow::tr("One pane"))
                                    onePane = button;
                            }
                            const bool was = onePane && onePane->isChecked();
                            if (onePane)
                                sendClick(onePane);
                            check(QStringLiteral("next click hides the result"), !block()->showsResult());
                            check(QStringLiteral("that click still did its job"),
                                  onePane && onePane->isChecked() != was);
                            if (onePane && onePane->isChecked() != was)
                                onePane->click(); // back to two panes
                            after(500, [this] { scene9(); });
                        });
                    });
                });
            });
        });
    }

    // The author's case, part 2: "02" copied back from B to A. The list opens by itself with
    // only this task; Hide does not bring it back for the same question; opened again from the
    // block, Merge, then For all + Skip: it closes by itself.
    void scene9()
    {
        m_window.pane(core::PaneSide::Left)->listView()->setFocus();
        m_back = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("B/02"))},
                             data(QStringLiteral("A")));
        after(1500, [this] {
            check(QStringLiteral("decision opened the list"), panel()->isVisible());
            check(QStringLiteral("the list did not take the keyboard"), !panelHasFocus());
            check(QStringLiteral("only the current task is listed"), listedRows() == 1,
                  QStringLiteral("rows %1").arg(listedRows()));
            checkInView(QStringLiteral("8-decision-opened"));
            // fix-5 logged 232 px for this scene in the same window (title line, task title,
            // bar, numbers, buttons, card); one line per task saves at least three lines.
            // fix-6 was 175 px; 020-fix-7 adds the "Same-name files" line to a folder card.
            constexpr int kFix5Height = 232;
            check(QStringLiteral("still lower than fix-5"), panel()->height() < kFix5Height,
                  QStringLiteral("fix-5 %1 px, fix-6 175 px, now %2 px")
                      .arg(kFix5Height)
                      .arg(panel()->height()));
            grabBoth(QStringLiteral("8-decision-opened"), [this] {
                panel()->findChild<HideChevron *>()->click();
                after(1200, [this] {
                    check(QStringLiteral("not reopened for the same decision after Hide"),
                          !panel()->isVisible());
                    clickBlock();
                    after(400, [this] {
                        check(QStringLiteral("block click opens the list for the decision"),
                              panel()->isVisible());
                        // Merge with "Keep the newer ones": one answer for the folder and the
                        // files inside (020-fix-7). The files are the same age: all skipped.
                        choose(core::ConflictChoice::Merge, false);
                        after(1500, [this] {
                            const auto info = m_queue.task(m_back);
                            check(QStringLiteral("one answer: no question about the files inside"),
                                  info && info->state == core::TransferState::Done,
                                  info ? QStringLiteral("state %1").arg(int(info->state)) : QString());
                            check(QStringLiteral("closed by itself after the answer"),
                                  !panel()->isVisible());
                            check(QStringLiteral("all skipped: result in the block"),
                                  block()->showsResult(), block()->shownText());
                            scene10();
                        });
                    });
                });
            });
        });
    }

    void choose(core::ConflictChoice choice, bool forAll)
    {
        for (TransferRow *row : panel()->findChildren<TransferRow *>()) {
            if (!row->needsDecision())
                continue;
            if (forAll)
                row->card()->findChild<QCheckBox *>()->setChecked(true);
            for (QPushButton *button : row->card()->findChildren<QPushButton *>()) {
                if (button->text() == TransferTexts::choice(choice)) {
                    button->click();
                    return;
                }
            }
        }
        check(QStringLiteral("choice button found"), false, TransferTexts::choice(choice));
    }

    // Opened by the user while a copy runs: when the copy is cancelled before anything was
    // published, the list is empty and hides itself (020-fix-7). Then a failed task stays in
    // the list, reasons shown, no "Remove": hiding the list means it was seen.
    void scene10()
    {
        block()->clearResult();
        const quint64 copy = m_queue.add(core::TransferKind::Copy,
                                         {data(QStringLiteral("Фото/відпустка.mp4"))},
                                         data(QStringLiteral("B")));
        after(300, [this, copy] { m_queue.pause(copy); }); // still there for the click
        after(800, [this] {
            clickBlock();
            after(400, [this] {
                const bool opened = panel()->isVisible();
                m_queue.cancelAll();
                after(1500, [this, opened] {
                    check(QStringLiteral("list emptied: the panel hid itself"),
                          opened && !panel()->isVisible() && panel()->isEmpty());
                    panel()->hide();
                    m_failed = m_queue.add(core::TransferKind::Copy,
                                           {data(QStringLiteral("Документи/unreadable-рахунок.pdf")),
                                            data(QStringLiteral("Документи/план.xlsx"))},
                                           data(QStringLiteral("B")));
                    after(1500, [this] {
                        const auto failed = m_queue.task(m_failed);
                        check(QStringLiteral("failed task: the block says something failed"),
                              block()->showsProblem(),
                              block()->shownText()
                                  + (failed ? QStringLiteral(" | state %1 failures %2 copied %3 done %4/%5")
                                                  .arg(int(failed->state))
                                                  .arg(failed->failures.size())
                                                  .arg(failed->copiedFiles)
                                                  .arg(failed->doneFiles)
                                                  .arg(failed->totalFiles)
                                            : QStringLiteral(" | gone")));
                        clickBlock();
                        after(500, [this] {
                            TransferRow *row = panel()->row(m_failed);
                            check(QStringLiteral("failed task stays in the list"),
                                  row && row->isVisibleTo(panel()));
                            QStringList buttons;
                            if (row) {
                                for (QPushButton *button : row->findChildren<QPushButton *>()) {
                                    if (button->isVisibleTo(row))
                                        buttons << button->text();
                                }
                            }
                            // Only these two: no "Remove", no "Hide reasons" (020-fix-7).
                            buttons.sort();
                            QStringList expected{TransferRow::tr("Show"), TransferRow::tr("Retry failed")};
                            expected.sort();
                            check(QStringLiteral("failed row: no Remove, no reasons toggle"),
                                  row && buttons == expected, buttons.join(QStringLiteral(", ")));
                            QPlainTextEdit *reasons = row ? row->findChild<QPlainTextEdit *>() : nullptr;
                            check(QStringLiteral("failed row: reasons shown"),
                                  reasons && reasons->isVisibleTo(row)
                                      && !reasons->toPlainText().isEmpty());
                            grabBoth(QStringLiteral("16-failed-no-buttons"), [this] {
                                after(300, [this] { hideMeansSeen(); });
                            });
                        });
                    });
                });
            });
        });
    }

    // ------------------------------------------------ 020-fix-6: one line per task

    TransferRow *firstRowOf(quint64 id) const { return panel()->row(id); }

    // Two tasks, one paused: "Cancel all" next to ⌄; each task one line with its buttons.
    void scene11()
    {
        m_queue.clearFinished();
        panel()->hide();
        QDir().mkpath(data(QStringLiteral("Копія 11a")));
        QDir().mkpath(data(QStringLiteral("Копія 11b")));
        m_paused = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Фото/відпустка.mp4"))},
                               data(QStringLiteral("Копія 11a")));
        after(700, [this] {
            m_queue.pause(m_paused);
            // Many small files: each one is slowed down, so this task is still running for the
            // picture (one big file is copied natively in well under a second).
            for (int i = 0; i < 150; ++i)
                writeBytes(data(QStringLiteral("Звіти/звіт %1.txt").arg(i, 3, 10, QLatin1Char('0'))),
                           4096);
            m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Звіти"))},
                        data(QStringLiteral("Копія 11b")));
            after(1500, [this] {
                clickBlock();
                after(500, [this] {
                    QPushButton *cancelAll = nullptr;
                    for (QPushButton *button : panel()->findChildren<QPushButton *>()) {
                        if (button->text() == TransfersPanel::tr("Cancel all"))
                            cancelAll = button;
                    }
                    check(QStringLiteral("two active tasks: Cancel all shown"),
                          cancelAll && cancelAll->isVisible());
                    const TransferRow *row = firstRowOf(m_paused);
                    check(QStringLiteral("paused task on one line"),
                          row && row->info().state == core::TransferState::Paused,
                          row ? row->lineText() : QString());
                    grabBoth(QStringLiteral("11-one-line-running"), [this] { scene12(); });
                });
            });
        });
    }

    // Long folder names in a narrow window: the route is shortened in the middle, the buttons
    // stay whole. Then ⌄ and Escape hide the panel.
    void scene12()
    {
        m_queue.cancelAllAndWait();
        m_queue.clearFinished();
        const QString from = QStringLiteral("Дуже довга назва папки з фотографіями відпустки 2026 року");
        const QString to = QStringLiteral("Ще одна дуже довга назва цільової папки для копій фотографій");
        writeBytes(data(from + QStringLiteral("/відео.mp4")), 24LL * 1024 * 1024);
        QDir().mkpath(data(to));
        m_long = m_queue.add(core::TransferKind::Copy, {data(from + QStringLiteral("/відео.mp4"))}, data(to));
        m_window.resize(core::minimumWindowSize());
        after(300, [this] { m_queue.pause(m_long); }); // stays on screen with its buttons
        after(1200, [this] {
            clickBlock();
            after(500, [this] {
                TransferRow *row = firstRowOf(m_long);
                const QString line = row ? row->lineText() : QString();
                bool buttonsWhole = row != nullptr;
                if (row) {
                    const QRect area(row->mapToGlobal(QPoint(0, 0)), row->size());
                    for (QPushButton *button : row->findChildren<QPushButton *>()) {
                        if (button->isVisible() && !area.contains(QRect(button->mapToGlobal(QPoint(0, 0)),
                                                                        button->size())))
                            buttonsWhole = false;
                    }
                }
                const auto info = m_queue.task(m_long);
                check(QStringLiteral("narrow: route shortened in the middle"),
                      row && !row->info().counting && line.contains(QChar(0x2026))
                          && !line.endsWith(QStringLiteral(" · ")),
                      line + QStringLiteral(" | state %1 counting %2 panel %3")
                                 .arg(info ? int(info->state) : -1)
                                 .arg(info ? int(info->counting) : -1)
                                 .arg(panel()->isVisible()));
                check(QStringLiteral("narrow: buttons whole"), buttonsWhole);
                grabBoth(QStringLiteral("12-narrow-path-shortened"), [this] { hideChecks(); });
            });
        });
    }

    void hideChecks()
    {
        panel()->findChild<HideChevron *>()->click();
        after(300, [this] {
            check(QStringLiteral("chevron hides the panel"), !panel()->isVisible());
            clickBlock();
            after(300, [this] {
                QPushButton *focusable = nullptr;
                if (TransferRow *row = firstRowOf(m_long)) {
                    for (QPushButton *button : row->findChildren<QPushButton *>()) {
                        if (button->isVisible() && !focusable)
                            focusable = button;
                    }
                }
                if (focusable) {
                    focusable->setFocus();
                    sendKey(focusable, Qt::Key_Escape);
                }
                after(300, [this] {
                    check(QStringLiteral("Escape in the panel hides it"), !panel()->isVisible());
                    scene13();
                });
            });
        });
    }

    // The author's case at 785x597: a move of 67 objects on one volume waits for a decision.
    void scene13()
    {
        m_queue.cancelAllAndWait();
        m_queue.clearFinished();
        for (int i = 1; i <= 67; ++i)
            writeBytes(data(QStringLiteral("AZ/Telegram Desktop/file-%1.dat").arg(i, 2, 10, QLatin1Char('0'))), 1024);
        QDir().mkpath(data(QStringLiteral("Downloads")));
        m_window.resize(785, 597);
        const quint64 copy = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("AZ/Telegram Desktop"))},
                                         data(QStringLiteral("Downloads")));
        after(3000, [this, copy] {
            check(QStringLiteral("author's case: copy done"),
                  m_queue.task(copy) && m_queue.task(copy)->state == core::TransferState::Done);
            m_author = m_queue.add(core::TransferKind::Move,
                                   {data(QStringLiteral("Downloads/Telegram Desktop"))},
                                   data(QStringLiteral("AZ")));
            after(1500, [this] {
                TransferRow *row = firstRowOf(m_author);
                check(QStringLiteral("author's case: one line"),
                      row && row->needsDecision(),
                      row ? row->lineText() : QString());
                checkInView(QStringLiteral("13-author-case-785x597"));
                // The folder's answer covers the 67 files (020-fix-7): no question follows.
                choose(core::ConflictChoice::Merge, false);
                after(2500, [this] {
                    const auto info = m_queue.task(m_author);
                    check(QStringLiteral("author's case: Merge asks nothing more"),
                          info && info->state == core::TransferState::Done && info->failures.isEmpty(),
                          info ? QStringLiteral("state %1 failures %2").arg(int(info->state)).arg(info->failures.size())
                               : QString());
                    scene14();
                });
            });
        });
    }

    // ⌄ on a list with a failed task: it was seen, so it leaves; the block is calm again.
    void hideMeansSeen()
    {
        clickBlock();
        after(300, [this] {
            panel()->findChild<HideChevron *>()->click();
            after(500, [this] {
                check(QStringLiteral("hiding the list: the seen failed task leaves"),
                      !m_queue.task(m_failed) && listedRows() == 0);
                check(QStringLiteral("then the block has nothing to show"),
                      !block()->isVisible() && !block()->showsProblem());
                m_queue.cancelAllAndWait();
                after(300, [this] { scene11(); });
            });
        });
    }

    // ------------------------------------------------ 020-fix-7

    // A folder copied twice: one card with the count of same-name files and the rule.
    void scene14()
    {
        m_queue.cancelAllAndWait();
        m_queue.clearFinished();
        panel()->hide();
        block()->clearResult();
        m_window.resize(core::minimumWindowSize());
        QDir().mkpath(data(QStringLiteral("Копія 14")));
        const quint64 first = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Фото"))},
                                          data(QStringLiteral("Копія 14")));
        after(3500, [this, first] {
            check(QStringLiteral("folder copied once"),
                  m_queue.task(first) && m_queue.task(first)->state == core::TransferState::Done);
            m_twice = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Фото"))},
                                  data(QStringLiteral("Копія 14")));
            after(1500, [this] {
                TransferRow *row = firstRowOf(m_twice);
                const auto info = m_queue.task(m_twice);
                const bool counted = info && info->conflict && info->conflict->sameNameFiles;
                check(QStringLiteral("folder card: count of same-name files"),
                      counted && *info->conflict->sameNameFiles == 13,
                      counted ? QString::number(*info->conflict->sameNameFiles) : QStringLiteral("none"));
                QComboBox *rule = row ? row->card()->findChild<QComboBox *>() : nullptr;
                check(QStringLiteral("folder card: same-name files rule, keep the newer first"),
                      rule && rule->isVisibleTo(row) && rule->count() == 5
                          && rule->currentText() == TransferTexts::sameFilesRule(core::ConflictChoice::ReplaceIfNewer),
                      rule ? rule->currentText() : QString());
                checkInView(QStringLiteral("14-folder-card-with-file-rule"));
                grabBoth(QStringLiteral("14-folder-card-with-file-rule"), [this] {
                    choose(core::ConflictChoice::Merge, false);
                    after(1500, [this] {
                        const auto done = m_queue.task(m_twice);
                        check(QStringLiteral("folder card: Merge answers the whole folder"),
                              done && done->state == core::TransferState::Done && done->failures.isEmpty(),
                              done ? QStringLiteral("state %1").arg(int(done->state)) : QString());
                        scene14Many();
                    });
                });
            });
        });
    }

    // Three tasks, two of them paused, and the folder question last: wholly in view in the
    // smallest window (020-fix-3, checked again in 020-fix-7).
    void scene14Many()
    {
        m_queue.clearFinished();
        panel()->hide();
        QDir().mkpath(data(QStringLiteral("Копія 14a")));
        QDir().mkpath(data(QStringLiteral("Копія 14b")));
        const quint64 a = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Звіти"))},
                                      data(QStringLiteral("Копія 14a")));
        after(400, [this, a] {
            m_queue.pause(a);
            const quint64 b = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Звіти"))},
                                          data(QStringLiteral("Копія 14b")));
            after(400, [this, b] {
                m_queue.pause(b);
                m_twice = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Фото"))},
                                      data(QStringLiteral("Копія 14")));
                after(1500, [this] {
                    int active = 0;
                    for (const core::TransferTaskInfo &task : m_queue.tasks())
                        active += core::isActiveTransferState(task.state) ? 1 : 0;
                    TransferRow *row = firstRowOf(m_twice);
                    bool inView = false;
                    if (row && row->needsDecision()) {
                        auto *viewport = panel()->findChild<QScrollArea *>()->viewport();
                        const QRect view(viewport->mapToGlobal(QPoint(0, 0)), viewport->size());
                        const QRect rect(row->mapToGlobal(QPoint(0, 0)), row->size());
                        inView = view.contains(rect);
                    }
                    check(QStringLiteral("3 tasks: the waiting card wholly in view"), active >= 3 && inView,
                          QStringLiteral("active %1, panel %2 px").arg(active).arg(panel()->height()));
                    m_queue.cancelAllAndWait();
                    after(500, [this] { scene15(); });
                });
            });
        });
    }

    // F5 pressed 8 times on the same selection: one task, and the status bar says so.
    void scene15()
    {
        m_queue.clearFinished();
        panel()->hide();
        block()->clearResult();
        for (int i = 0; i < 150; ++i)
            writeBytes(data(QStringLiteral("F5/Пачка/лист %1.txt").arg(i, 3, 10, QLatin1Char('0'))), 4096);
        QDir().mkpath(data(QStringLiteral("F5 ціль")));
        m_window.resize(core::minimumWindowSize());
        m_window.activateWindow();
        PaneWidget *left = m_window.pane(core::PaneSide::Left);
        left->openFolder(data(QStringLiteral("F5")));
        left->selectNamesWhenShown({QStringLiteral("Пачка")});
        m_window.pane(core::PaneSide::Right)->openFolder(data(QStringLiteral("F5 ціль")));
        left->listView()->setFocus();
        after(1500, [this] {
            QWidget *list = m_window.pane(core::PaneSide::Left)->listView();
            for (int i = 0; i < 8; ++i)
                sendKey(list, Qt::Key_F5);
            after(200, [this] {
                int same = 0;
                for (const core::TransferTaskInfo &task : m_queue.tasks())
                    same += QFileInfo(task.targetFolder).fileName() == QStringLiteral("F5 ціль") ? 1 : 0;
                check(QStringLiteral("F5 eight times: one task"), same == 1,
                      QStringLiteral("%1 tasks").arg(same));
                QString message;
                for (QLabel *label : m_window.statusBar()->findChildren<QLabel *>()) {
                    if (label->text() == MainWindow::tr("This copy is already in the queue"))
                        message = label->text();
                }
                check(QStringLiteral("status bar: already in the queue"), !message.isEmpty(), message);
                grabBoth(QStringLiteral("15-already-queued"), [this] {
                    m_queue.cancelAllAndWait(); // no "transfers are running" question on exit
                    QTimer::singleShot(200, qApp, &QCoreApplication::quit);
                });
            });
        });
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
    quint64 m_paused = 0;
    quint64 m_conflict = 0;
    quint64 m_first = 0;
    quint64 m_back = 0;
    quint64 m_failed = 0;
    quint64 m_long = 0;
    quint64 m_author = 0;
    quint64 m_twice = 0;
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
