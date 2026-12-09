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
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QTimeZone>
#include <QTreeWidget>

#include <atomic>
#include <cstdlib>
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
    ShotsFileSystem()
        : LocalTransferFileSystem(256 * 1024)
        , m_trash(qEnvironmentVariable("DUO_TRANSFER_SHOTS_DATA") + QStringLiteral("/_trash"))
    {
    }

    // A fake Trash in the scene folder, so the scenes never fill the real one; a target path
    // with "no-trash" in it has none (020-fix-12, 3.7).
    bool hasTrash(const QString &folder) override
    {
        return !folder.contains(QLatin1String("no-trash"));
    }
    bool moveToTrash(const QString &path, QString *detail) override
    {
        QDir().mkpath(m_trash);
        static std::atomic<int> count{0};
        return rename(path, QDir(m_trash).filePath(QStringLiteral("%1-%2").arg(count++).arg(QFileInfo(path).fileName())),
                      detail);
    }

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

private:
    QString m_trash;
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
        // When the counting pass ended (to the queue's notification, about 0.1 s).
        connect(&m_queue, &core::TransferQueue::changed, this, [this] {
            const auto task = m_queue.task(m_id);
            if (m_countedMs < 0 && task && !task->counting) {
                m_countedMs = m_clock.elapsed();
                log(QStringLiteral("counted ms %1 files %2").arg(m_countedMs).arg(task->totalFiles));
            }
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

    qint64 m_countedMs = -1;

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
                m_queue.answer(m_conflict, core::ConflictAnswer::all(core::ConflictOutcome::Existing));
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

    // The author's case, part 2 (020-fix-8): "02" copied back from B to A unchanged asks
    // nothing and says "12 вже були". With two files changed in B, one question opens the list
    // by itself; Hide does not bring it back for the same question; opened again from the
    // block, "Нові": it closes by itself and the block says what was done.
    void scene9()
    {
        m_window.pane(core::PaneSide::Left)->listView()->setFocus();
        const quint64 same = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("B/02"))},
                                         data(QStringLiteral("A")));
        after(1500, [this, same] {
            const auto info = m_queue.task(same);
            check(QStringLiteral("copied back unchanged: no question"),
                  info && info->state == core::TransferState::Done && info->alreadyThere == 12
                      && info->copiedFiles == 0 && !panel()->isVisible(),
                  info ? TransferTexts::result(*info) : QString());
            check(QStringLiteral("result: nothing copied, with Details"),
                  info && block()->showsResult() && block()->shownText() == TransferTexts::resultLine(*info)
                      && TransferTexts::hasDetails(*info),
                  block()->shownText());
            block()->clearResult();
            writeBytes(data(QStringLiteral("B/02/doc-01.txt")), 5 * 1024); // changed in B
            writeBytes(data(QStringLiteral("B/02/doc-02.txt")), 6 * 1024);
            m_back = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("B/02"))},
                                 data(QStringLiteral("A")));
            after(1500, [this] {
                check(QStringLiteral("decision opened the list"), panel()->isVisible());
                check(QStringLiteral("the list did not take the keyboard"), !panelHasFocus());
                check(QStringLiteral("only the current task is listed"), listedRows() == 1,
                      QStringLiteral("rows %1").arg(listedRows()));
                checkInView(QStringLiteral("8-decision-opened"));
                // Since 020-fix-12 each choice has its outcome next to it, so the card is taller
                // than in fix-5 (232 px); it must still be wholly in view (checkInView).
                constexpr int kFix12Height = 300;
                check(QStringLiteral("panel height with outcomes"), panel()->height() <= kFix12Height,
                      QStringLiteral("%1 px").arg(panel()->height()));
                grabBoth(QStringLiteral("8-decision-opened"), [this] {
                    panel()->findChild<HideChevron *>()->click();
                    after(1200, [this] {
                        check(QStringLiteral("not reopened for the same decision after Hide"),
                              !panel()->isVisible());
                        clickBlock();
                        after(400, [this] {
                            check(QStringLiteral("block click opens the list for the decision"),
                                  panel()->isVisible());
                            clickAnswer(m_back, core::ConflictOutcome::Newer);
                            after(1500, [this] {
                                check(QStringLiteral("closed by itself after the answer"),
                                      !panel()->isVisible());
                                check(QStringLiteral("new ones: the two changed files replaced"),
                                      QFileInfo(data(QStringLiteral("A/02/doc-01.txt"))).size() == 5 * 1024
                                          && QFileInfo(data(QStringLiteral("A/02/doc-02.txt"))).size() == 6 * 1024);
                                check(QStringLiteral("result in the block"), block()->showsResult(),
                                      block()->shownText());
                                scene10();
                            });
                        });
                    });
                });
            });
        });
    }

    // Clicks the button with `text` on the question card that is shown.
    void clickOutcome(const QString &text)
    {
        for (TransferRow *row : panel()->findChildren<TransferRow *>()) {
            if (!row->needsDecision())
                continue;
            for (QPushButton *button : row->card()->findChildren<QPushButton *>()) {
                if (button->text() == text && button->isVisibleTo(row)) {
                    button->click();
                    return;
                }
            }
        }
        check(QStringLiteral("button found"), false, text);
    }

    // Clicks the button of `outcome` on the card of task `id`, by the text the card gives it.
    void clickAnswer(quint64 id, core::ConflictOutcome outcome)
    {
        const auto info = m_queue.task(id);
        if (!info || !info->question) {
            check(QStringLiteral("question there"), false, QString::number(id));
            return;
        }
        clickOutcome(TransferTexts::outcomeButton(TransferTexts::summarize(*info->question), outcome));
    }

    QuestionCard *shownCard(quint64 id) const
    {
        TransferRow *row = panel()->row(id);
        return row && row->needsDecision() ? row->card() : nullptr;
    }

    QStringList visibleButtons(QWidget *card) const
    {
        QStringList texts;
        if (card) {
            for (QPushButton *button : card->findChildren<QPushButton *>()) {
                if (button->isVisibleTo(card))
                    texts << button->text();
            }
        }
        return texts;
    }

    bool anyDefault(QWidget *card) const
    {
        if (!card)
            return true;
        for (QPushButton *button : card->findChildren<QPushButton *>()) {
            if (button->isDefault() || button->autoDefault())
                return true;
        }
        return false;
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
                            QStringList expected{TransferRow::tr("Show"), TransferRow::tr("Retry failed"),
                                                 TransferTexts::detailsLink()};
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

    // The author's case at 785x597: a move of 67 objects back on one volume, two of them
    // changed. One question for the two; "Оновити до новіших": the source folder is gone.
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
        after(4000, [this, copy] {
            check(QStringLiteral("author's case: copy done"),
                  m_queue.task(copy) && m_queue.task(copy)->state == core::TransferState::Done);
            writeBytes(data(QStringLiteral("Downloads/Telegram Desktop/file-01.dat")), 2048);
            writeBytes(data(QStringLiteral("Downloads/Telegram Desktop/file-02.dat")), 2048);
            m_author = m_queue.add(core::TransferKind::Move,
                                   {data(QStringLiteral("Downloads/Telegram Desktop"))},
                                   data(QStringLiteral("AZ")));
            after(1500, [this] {
                TransferRow *row = firstRowOf(m_author);
                check(QStringLiteral("author's case: one line"),
                      row && row->needsDecision(),
                      row ? row->lineText() : QString());
                checkInView(QStringLiteral("13-author-case-785x597"));
                clickAnswer(m_author, core::ConflictOutcome::Newer);
                after(2500, [this] {
                    const auto info = m_queue.task(m_author);
                    check(QStringLiteral("author's case: the source folder is gone"),
                          info && info->state == core::TransferState::Done && info->failures.isEmpty()
                              && info->copiedFiles == 67
                              && !QFileInfo::exists(data(QStringLiteral("Downloads/Telegram Desktop"))),
                          info ? TransferTexts::result(*info) : QString());
                    scene18();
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

    // ------------------------------------------------ 020-fix-8: one question per task

    // Writes `size` bytes of `fill` and sets the modification time.
    void writeTimed(const QString &path, qint64 size, const QDateTime &time, char fill = 'n')
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return;
        file.write(QByteArray(size, fill));
        file.flush();
        file.setFileTime(time, QFileDevice::FileModificationTime);
    }

    static QDateTime older() { return QDateTime(QDate(2025, 11, 26), QTime(14, 30), QTimeZone::UTC); }
    static QDateTime newer() { return QDateTime(QDate(2026, 12, 8), QTime(19, 50), QTimeZone::UTC); }

    // 140 different files and 300 same ones in 5 folders that exist on both sides: one
    // question, no default, Enter does nothing; "Нові" replaces the 140.
    void scene18()
    {
        m_queue.cancelAllAndWait();
        m_queue.clearFinished();
        panel()->hide();
        block()->clearResult();
        m_window.resize(core::minimumWindowSize());
        QStringList sources;
        for (int d = 1; d <= 5; ++d) {
            const QString folder = QStringLiteral("Звіти %1").arg(d);
            sources << data(QStringLiteral("Downloads 18/") + folder);
            for (int i = 0; i < 28; ++i) {
                const QString name = folder + QStringLiteral("/звіт-%1.txt").arg(i, 2, 10, QLatin1Char('0'));
                writeTimed(data(QStringLiteral("Downloads 18/") + name), 4096, newer());
                writeTimed(data(QStringLiteral("AZ/") + name), 2048, older(), 'o');
            }
            for (int i = 0; i < 60; ++i) {
                const QString name = folder + QStringLiteral("/лист-%1.txt").arg(i, 2, 10, QLatin1Char('0'));
                writeTimed(data(QStringLiteral("Downloads 18/") + name), 1024, older());
                writeTimed(data(QStringLiteral("AZ/") + name), 1024, older());
            }
        }
        m_many = m_queue.add(core::TransferKind::Copy, sources, data(QStringLiteral("AZ")));
        after(2500, [this] {
            QuestionCard *card = shownCard(m_many);
            const auto info = m_queue.task(m_many);
            check(QStringLiteral("one question for 140 files"),
                  card && info && info->question && info->question->files.size() == 140
                      && info->question->sameFiles == 300 && info->question->mergedFolders == 5,
                  info && info->question ? QStringLiteral("%1 different, %2 same, %3 folders")
                                               .arg(info->question->files.size())
                                               .arg(info->question->sameFiles)
                                               .arg(info->question->mergedFolders)
                                         : QStringLiteral("no question"));
            // Five folders, each with same files too: one card (3.4) with the choices of 3.2.
            const TransferTexts::ConflictSummary summary =
                info && info->question ? TransferTexts::summarize(*info->question) : TransferTexts::ConflictSummary();
            QStringList expected;
            for (const core::ConflictOutcome outcome : TransferTexts::outcomes(summary))
                expected << TransferTexts::outcomeButton(summary, outcome);
            check(QStringLiteral("five folders: the choices of 3.2"),
                  summary.folders == 5 && expected.size() == 3, expected.join(QStringLiteral(", ")));
            QStringList shown = visibleButtons(card);
            expected.sort();
            shown.sort();
            check(QStringLiteral("the three answers"), shown == expected, shown.join(QStringLiteral(", ")));
            check(QStringLiteral("no default button"), !anyDefault(card));
            QStringList labels;
            if (card) {
                for (QLabel *label : card->findChildren<QLabel *>())
                    labels << label->text();
            }
            const QString all = labels.join(QLatin1Char('|'));
            check(QStringLiteral("question with the counts"),
                  all.contains(QStringLiteral("140")) && all.contains(QStringLiteral(" 5 ")), all);
            if (card) {
                card->setFocus();
                sendKey(card, Qt::Key_Return);
            }
            after(400, [this] {
                const auto info = m_queue.task(m_many);
                check(QStringLiteral("Enter does nothing"), info && info->question.has_value());
                checkInView(QStringLiteral("18-one-question"));
                grabBoth(QStringLiteral("18-one-question"), [this] {
                    clickAnswer(m_many, core::ConflictOutcome::Newer);
                    after(9000, [this] {
                        const auto done = m_queue.task(m_many);
                        check(QStringLiteral("Update to the newer: the 140 replaced, the 300 left alone"),
                              done && done->state == core::TransferState::Done && done->copiedFiles == 140
                                  && done->alreadyThere == 300
                                  && QFileInfo(data(QStringLiteral("AZ/Звіти 3/звіт-07.txt"))).size() == 4096,
                              done ? TransferTexts::result(*done) : QString());
                        outcome(QStringLiteral("existing"), core::ConflictOutcome::Existing, [this](const QString &dst) {
                            const auto info = m_queue.task(m_outcome);
                            check(QStringLiteral("Existing ones: nothing replaced"),
                                  size(dst, "a.txt") == 1000 && size(dst, "b.txt") == 1000
                                      && size(dst, "c.txt") == 1000 && info && info->keptExisting == 3,
                                  info ? TransferTexts::result(*info) : QString());
                        }, [this] {
                            outcome(QStringLiteral("replace"), core::ConflictOutcome::Incoming, [this](const QString &dst) {
                                check(QStringLiteral("Replace: all three"),
                                      size(dst, "a.txt") == 3000 && size(dst, "b.txt") == 3000
                                          && size(dst, "c.txt") == 3000);
                            }, [this] {
                                outcome(QStringLiteral("both"), core::ConflictOutcome::Both,
                                        [this](const QString &dst) {
                                    const auto info = m_queue.task(m_outcome);
                                    check(QStringLiteral("Both: the new ones as (2)"),
                                          size(dst, "a.txt") == 1000 && size(dst, "a (2).txt") == 3000
                                              && size(dst, "c (2).txt") == 3000 && info && info->savedAsNumbered == 3,
                                          info ? TransferTexts::result(*info) : QString());
                                }, [this] { scene19(); });
                            });
                        });
                    });
                });
            });
        });
    }

    qint64 size(const QString &folder, const char *name) const
    {
        return QFileInfo(QDir(folder).filePath(QString::fromUtf8(name))).size();
    }

    // Three files, a and b newer than what is there, c older; `button` answers.
    void outcome(const QString &name, core::ConflictOutcome button, std::function<void(const QString &)> verify,
                 std::function<void()> next)
    {
        const QString src = data(QStringLiteral("O/") + name);
        const QString dst = data(QStringLiteral("O/") + name + QStringLiteral("-there"));
        for (const char *file : {"a.txt", "b.txt"}) {
            writeTimed(QDir(src).filePath(QString::fromUtf8(file)), 3000, newer());
            writeTimed(QDir(dst).filePath(QString::fromUtf8(file)), 1000, older(), 'o');
        }
        writeTimed(QDir(src).filePath(QStringLiteral("c.txt")), 3000, older());
        writeTimed(QDir(dst).filePath(QStringLiteral("c.txt")), 1000, newer(), 'o');
        m_outcome = m_queue.add(core::TransferKind::Copy,
                                {QDir(src).filePath(QStringLiteral("a.txt")), QDir(src).filePath(QStringLiteral("b.txt")),
                                 QDir(src).filePath(QStringLiteral("c.txt"))},
                                dst);
        after(1200, [this, button, verify, next, dst] {
            clickAnswer(m_outcome, button);
            after(1500, [verify, next, dst] {
                verify(dst);
                next();
            });
        });
    }

    // One different file: the file itself, two versions, Новий / Наявний / Обидва.
    void scene19()
    {
        m_queue.clearFinished();
        writeTimed(data(QStringLiteral("Downloads 19/звіт.pdf")), 1200 * 1024, newer());
        writeTimed(data(QStringLiteral("Documents/звіт.pdf")), 1100 * 1024, older(), 'o');
        m_one = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Downloads 19/звіт.pdf"))},
                            data(QStringLiteral("Documents")));
        after(1500, [this] {
            QuestionCard *card = shownCard(m_one);
            QStringList expected{QuestionCard::tr("New", "keep one version"),
                                 QuestionCard::tr("Existing", "keep one version"),
                                 QuestionCard::tr("Both", "versions of one file")};
            QStringList shown = visibleButtons(card);
            expected.sort();
            shown.sort();
            check(QStringLiteral("one file: Новий / Наявний / Обидва"), shown == expected,
                  shown.join(QStringLiteral(", ")));
            check(QStringLiteral("one file: no default button"), card && !anyDefault(card));
            QStringList labels;
            if (card) {
                for (QLabel *label : card->findChildren<QLabel *>())
                    labels << label->text();
            }
            check(QStringLiteral("one file: size and date columns"),
                  labels.contains(QuestionCard::tr("Size")) && labels.contains(QuestionCard::tr("Modified")),
                  labels.join(QLatin1Char('|')));
            checkInView(QStringLiteral("19-one-file"));
            grabBoth(QStringLiteral("19-one-file"), [this] {
                clickOutcome(QuestionCard::tr("New", "keep one version"));
                after(1500, [this] {
                    check(QStringLiteral("one file: New replaces"),
                          QFileInfo(data(QStringLiteral("Documents/звіт.pdf"))).size() == 1200 * 1024);
                    oneMore(QStringLiteral("existing"), QuestionCard::tr("Existing", "keep one version"), [this](const QString &dst) {
                        check(QStringLiteral("one file: Existing keeps it"), size(dst, "лист.txt") == 1000);
                    }, [this] {
                        oneMore(QStringLiteral("both"), QuestionCard::tr("Both", "versions of one file"), [this](const QString &dst) {
                            check(QStringLiteral("one file: Both keeps both"),
                                  size(dst, "лист.txt") == 1000 && size(dst, "лист (2).txt") == 3000);
                        }, [this] { scene20(); });
                    });
                });
            });
        });
    }

    void oneMore(const QString &name, const QString &button, std::function<void(const QString &)> verify,
                 std::function<void()> next)
    {
        const QString src = data(QStringLiteral("O1/") + name);
        const QString dst = data(QStringLiteral("O1/") + name + QStringLiteral("-there"));
        writeTimed(QDir(src).filePath(QStringLiteral("лист.txt")), 3000, newer());
        writeTimed(QDir(dst).filePath(QStringLiteral("лист.txt")), 1000, older(), 'o');
        m_queue.add(core::TransferKind::Copy, {QDir(src).filePath(QStringLiteral("лист.txt"))}, dst);
        after(1200, [this, button, verify, next, dst] {
            clickOutcome(button);
            after(1200, [verify, next, dst] {
                verify(dst);
                next();
            });
        });
    }

    // "Вирішити для кожного…": two check boxes per row, nothing ticked, "Готово" only when
    // every row has a tick; "усі нові" ticks a whole column.
    void scene20()
    {
        m_queue.clearFinished();
        for (int i = 0; i < 4; ++i) {
            writeTimed(data(QStringLiteral("Downloads 20/рахунок-%1.pdf").arg(i)), 3000, newer());
            writeTimed(data(QStringLiteral("AZ 20/рахунок-%1.pdf").arg(i)), 1000, older(), 'o');
        }
        QStringList sources;
        for (int i = 0; i < 4; ++i)
            sources << data(QStringLiteral("Downloads 20/рахунок-%1.pdf").arg(i));
        m_each = m_queue.add(core::TransferKind::Copy, sources, data(QStringLiteral("AZ 20")));
        after(1500, [this] {
            if (QuestionCard *card = shownCard(m_each))
                card->showList(); // the link "[4 файли]" (3.6)
            after(400, [this] {
                QuestionCard *card = shownCard(m_each);
                const bool list = card && card->showsList() && card->incomingBoxes().size() == 4
                                  && card->existingBoxes().size() == 4;
                check(QStringLiteral("each: one row per file, two check boxes"), list);
                if (!list) {
                    scene21();
                    return;
                }
                bool none = true;
                for (QCheckBox *box : card->incomingBoxes() + card->existingBoxes())
                    none = none && !box->isChecked();
                check(QStringLiteral("each: nothing ticked, Done off"), none && !card->doneButton()->isEnabled());
                check(QStringLiteral("each: no default button"), !anyDefault(card));
                card->allIncomingBox()->click();
                bool allIn = true;
                for (QCheckBox *box : card->incomingBoxes())
                    allIn = allIn && box->isChecked();
                check(QStringLiteral("each: all new ticks the column, Done on"), allIn && card->doneButton()->isEnabled());
                card->allIncomingBox()->click();
                check(QStringLiteral("each: again: untick, Done off"),
                      !card->incomingBoxes().first()->isChecked() && !card->doneButton()->isEnabled());
                card->incomingBoxes()[0]->setChecked(true);  // new
                card->existingBoxes()[1]->setChecked(true);  // existing
                card->incomingBoxes()[2]->setChecked(true);  // both
                card->existingBoxes()[2]->setChecked(true);
                check(QStringLiteral("each: one row without a tick: Done off"), !card->doneButton()->isEnabled());
                card->incomingBoxes()[3]->setChecked(true);  // new
                check(QStringLiteral("each: every row ticked: Done on"), card->doneButton()->isEnabled());
                checkInView(QStringLiteral("20-decide-each"));
                grabBoth(QStringLiteral("20-decide-each"), [this] {
                    if (QuestionCard *card = shownCard(m_each))
                        card->doneButton()->click();
                    after(1500, [this] {
                        const QString dst = data(QStringLiteral("AZ 20"));
                        check(QStringLiteral("each: every row as ticked"),
                              size(dst, "рахунок-0.pdf") == 3000 && size(dst, "рахунок-1.pdf") == 1000
                                  && size(dst, "рахунок-2.pdf") == 1000 && size(dst, "рахунок-2 (2).pdf") == 3000
                                  && size(dst, "рахунок-3.pdf") == 3000);
                        escapeCancels();
                    });
                });
            });
        });
    }

    // Escape on the card cancels the task; nothing is replaced.
    void escapeCancels()
    {
        writeTimed(data(QStringLiteral("Esc/лист.txt")), 3000, newer());
        writeTimed(data(QStringLiteral("Esc there/лист.txt")), 1000, older(), 'o');
        const quint64 id = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Esc/лист.txt"))},
                                       data(QStringLiteral("Esc there")));
        after(1200, [this, id] {
            if (QuestionCard *card = shownCard(id)) {
                card->setFocus();
                sendKey(card, Qt::Key_Escape);
            }
            after(1000, [this, id] {
                const auto info = m_queue.task(id);
                check(QStringLiteral("Escape cancels the task"),
                      info && info->state == core::TransferState::Cancelled
                          && QFileInfo(data(QStringLiteral("Esc there/лист.txt"))).size() == 1000);
                scene21();
            });
        });
    }

    // The result line: only the parts that apply.
    void scene21()
    {
        m_queue.clearFinished();
        panel()->hide();
        block()->clearResult();
        QStringList sources;
        for (int i = 0; i < 9; ++i) {
            const QString name = QStringLiteral("фото-%1.jpg").arg(i);
            writeTimed(data(QStringLiteral("Downloads 21/") + name), 2048, older());
            sources << data(QStringLiteral("Downloads 21/") + name);
        }
        for (int i = 0; i < 20; ++i) { // the same on both sides
            const QString name = QStringLiteral("лист-%1.txt").arg(i);
            writeTimed(data(QStringLiteral("Downloads 21/") + name), 512, older());
            writeTimed(data(QStringLiteral("AZ 21/") + name), 512, older());
            sources << data(QStringLiteral("Downloads 21/") + name);
        }
        for (int i = 0; i < 3; ++i) { // a file where a folder is
            const QString name = QStringLiteral("Архів %1").arg(i);
            writeTimed(data(QStringLiteral("Downloads 21/") + name), 100, older());
            QDir().mkpath(data(QStringLiteral("AZ 21/") + name));
            sources << data(QStringLiteral("Downloads 21/") + name);
        }
        const quint64 id = m_queue.add(core::TransferKind::Copy, sources, data(QStringLiteral("AZ 21")));
        after(3000, [this, id] {
            const auto info = m_queue.task(id);
            const QString expected = info ? TransferTexts::resultLine(*info) : QString();
            check(QStringLiteral("result line: copied, already there, saved as (2)"),
                  info && info->copiedFiles == 12 && info->alreadyThere == 20 && info->savedAsNumbered == 3
                      && block()->showsResult() && block()->shownText() == expected,
                  block()->shownText());
            grabBoth(QStringLiteral("21-result-line"), [this] { scene22(); });
        });
    }


    // ------------------------------------------------ 020-fix-12: safe folder conflicts

    // The photographer (3.1): "Маки/9.12.2026" into "Мальви" where "9.12.2026" has other
    // photos. Nothing goes into it before the answer; the card, the new names, the list;
    // "Окремою папкою" puts all 50 into "9.12.2026 (2)".
    void scene22()
    {
        m_queue.clearFinished();
        panel()->hide();
        block()->clearResult();
        m_window.resize(core::minimumWindowSize());
        for (int i = 1; i <= 20; ++i)
            writeTimed(data(QStringLiteral("Мальви/9.12.2026/%1.png").arg(i)), 2000 + i, older(), 'm');
        for (int i = 1; i <= 50; ++i)
            writeTimed(data(QStringLiteral("Маки/9.12.2026/%1.png").arg(i)), 3000 + i, newer(), 'p');
        m_photo = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Маки/9.12.2026"))},
                              data(QStringLiteral("Мальви")));
        after(1500, [this] {
            QuestionCard *card = shownCard(m_photo);
            const auto info = m_queue.task(m_photo);
            check(QStringLiteral("photographer: the folder waits as a whole"),
                  QDir(data(QStringLiteral("Мальви/9.12.2026"))).entryList(QDir::Files).size() == 20,
                  QString::number(QDir(data(QStringLiteral("Мальви/9.12.2026"))).entryList(QDir::Files).size()));
            QStringList expected{TransferTexts::tr("Separate folder"), TransferTexts::tr("Replace %1").arg(20),
                                 TransferTexts::tr("Keep the existing %1").arg(20),
                                 TransferTexts::tr("Keep both", "many files")};
            check(QStringLiteral("photographer: the four choices of 3.1"), visibleButtons(card) == expected,
                  visibleButtons(card).join(QStringLiteral(", ")));
            check(QStringLiteral("photographer: no default button"), card && !anyDefault(card));
            QStringList labels;
            if (card) {
                for (QLabel *label : card->findChildren<QLabel *>())
                    labels << label->text();
            }
            check(QStringLiteral("photographer: outcomes in numbers"),
                  info && info->question
                      && labels.contains(TransferTexts::outcomeText(TransferTexts::summarize(*info->question),
                                                                    core::ConflictOutcome::Incoming)),
                  labels.join(QLatin1Char('|')));
            checkInView(QStringLiteral("22-card-folder-exists"));
            grabBoth(QStringLiteral("22-card-folder-exists"), [this] {
                if (QuestionCard *card = shownCard(m_photo))
                    card->showNewNames();
                after(300, [this] {
                    grabBoth(QStringLiteral("23-new-names"), [this] {
                        if (QuestionCard *card = shownCard(m_photo))
                            card->showList();
                        after(300, [this] {
                            QuestionCard *card = shownCard(m_photo);
                            check(QStringLiteral("photographer: the list has the 20"),
                                  card && card->incomingBoxes().size() == 20);
                            grabBoth(QStringLiteral("24-list"), [this] {
                                if (QuestionCard *card = shownCard(m_photo))
                                    card->showCard();
                                after(300, [this] { // new buttons show at the next event loop turn
                                clickAnswer(m_photo, core::ConflictOutcome::Separate);
                                after(2500, [this] {
                                    const auto info = m_queue.task(m_photo);
                                    check(QStringLiteral("separate folder: 50 in “9.12.2026 (2)”, mallows unchanged"),
                                          QDir(data(QStringLiteral("Мальви/9.12.2026 (2)"))).entryList(QDir::Files).size() == 50
                                              && QFileInfo(data(QStringLiteral("Мальви/9.12.2026/1.png"))).size() == 2001,
                                          info ? TransferTexts::resultLine(*info) : QString());
                                    check(QStringLiteral("separate folder: the line"),
                                          block()->shownText() == TransferTexts::tr("Copied %1 to “%2”")
                                                                      .arg(50).arg(QStringLiteral("9.12.2026 (2)")),
                                          block()->shownText());
                                    scene23();
                                });
                                });
                            });
                        });
                    });
                });
            });
        });
    }

    // The backup (3.2): 30 same, 4 changed (in 1 the existing one is newer), 6 new;
    // "Оновити до новіших"; then "Подробиці" from the block.
    void scene23()
    {
        m_queue.clearFinished();
        panel()->hide();
        block()->clearResult();
        for (int i = 0; i < 30; ++i) {
            writeTimed(data(QStringLiteral("Фото 23/Фото/same-%1.jpg").arg(i)), 1500, older());
            writeTimed(data(QStringLiteral("Резерв 23/Фото/same-%1.jpg").arg(i)), 1500, older());
        }
        for (int i = 0; i < 4; ++i) {
            writeTimed(data(QStringLiteral("Фото 23/Фото/edited-%1.jpg").arg(i)), 2500, i == 0 ? older() : newer());
            writeTimed(data(QStringLiteral("Резерв 23/Фото/edited-%1.jpg").arg(i)), 2400, i == 0 ? newer() : older(), 'o');
        }
        for (int i = 0; i < 6; ++i)
            writeTimed(data(QStringLiteral("Фото 23/Фото/new-%1.jpg").arg(i)), 1800, newer());
        m_backup = m_queue.add(core::TransferKind::Copy, {data(QStringLiteral("Фото 23/Фото"))},
                               data(QStringLiteral("Резерв 23")));
        after(1500, [this] {
            QuestionCard *card = shownCard(m_backup);
            QStringList expected{TransferTexts::tr("Update to the newer ones"),
                                 TransferTexts::tr("Keep the existing ones"),
                                 TransferTexts::tr("Keep both", "many files")};
            check(QStringLiteral("backup: the three choices of 3.2"), visibleButtons(card) == expected,
                  visibleButtons(card).join(QStringLiteral(", ")));
            checkInView(QStringLiteral("25-card-updated"));
            grabBoth(QStringLiteral("25-card-updated"), [this] {
                clickAnswer(m_backup, core::ConflictOutcome::Newer);
                after(2500, [this] {
                    const auto info = m_queue.task(m_backup);
                    check(QStringLiteral("backup: 3 replaced, 1 newer kept, 6 added"),
                          info && info->group(core::ResultGroup::ReplacedToTrash).objects() == 3
                              && info->group(core::ResultGroup::ExistingNewer).objects() == 1
                              && info->group(core::ResultGroup::Done).objects() == 6,
                          info ? TransferTexts::resultLine(*info) : QString());
                    check(QStringLiteral("backup: the line with Details"),
                          info && block()->shownText() == TransferTexts::resultLine(*info)
                              && TransferTexts::hasDetails(*info),
                          block()->shownText());
                    block()->click(); // opens "Подробиці"
                    after(600, [this] {
                        TransferRow *row = panel()->row(m_backup);
                        check(QStringLiteral("block click opens Details"),
                              panel()->isVisible() && row && row->showsDetails());
                        if (row && row->detailsTree()->topLevelItemCount() > 0)
                            row->detailsTree()->topLevelItem(0)->setExpanded(true);
                        after(300, [this] {
                            grabBoth(QStringLiteral("26-details"), [this] { scene24(); });
                        });
                    });
                });
            });
        });
    }

    // No Trash on the target disk (3.7): "назавжди" in bold before anything happens.
    void scene24()
    {
        m_queue.clearFinished();
        panel()->hide();
        block()->clearResult();
        for (int i = 0; i < 3; ++i) {
            writeTimed(data(QStringLiteral("Флешка 24/лист-%1.txt").arg(i)), 3000, newer());
            writeTimed(data(QStringLiteral("no-trash 24/лист-%1.txt").arg(i)), 1000, older(), 'o');
        }
        const quint64 id = m_queue.add(core::TransferKind::Copy,
                                       {data(QStringLiteral("Флешка 24/лист-0.txt")),
                                        data(QStringLiteral("Флешка 24/лист-1.txt")),
                                        data(QStringLiteral("Флешка 24/лист-2.txt"))},
                                       data(QStringLiteral("no-trash 24")));
        after(1500, [this, id] {
            QuestionCard *card = shownCard(id);
            QStringList labels;
            if (card) {
                for (QLabel *label : card->findChildren<QLabel *>())
                    labels << label->text();
            }
            const QString bold = QStringLiteral("<b>%1</b>").arg(TransferTexts::forGood());
            check(QStringLiteral("no Trash: “for good” in bold"), labels.join(QLatin1Char('|')).contains(bold),
                  labels.join(QLatin1Char('|')));
            checkInView(QStringLiteral("27-card-no-trash"));
            grabBoth(QStringLiteral("27-card-no-trash"), [this, id] {
                m_queue.cancel(id);
                after(800, [this] { scene25(); });
            });
        });
    }

    // Several folders (3.4): one card; the list grouped by folder, a choice per folder.
    void scene25()
    {
        m_queue.clearFinished();
        panel()->hide();
        block()->clearResult();
        QStringList sources;
        for (const QString &folder : {QStringLiteral("Травень"), QStringLiteral("Червень")}) {
            for (int i = 0; i < 2; ++i) {
                writeTimed(data(QStringLiteral("Звіти 25/%1/звіт-%2.pdf").arg(folder).arg(i)), 3000, newer());
                writeTimed(data(QStringLiteral("Архів 25/%1/звіт-%2.pdf").arg(folder).arg(i)), 1000, older(), 'o');
            }
            sources << data(QStringLiteral("Звіти 25/") + folder);
        }
        m_folders = m_queue.add(core::TransferKind::Copy, sources, data(QStringLiteral("Архів 25")));
        after(1500, [this] {
            if (QuestionCard *card = shownCard(m_folders))
                card->showList();
            after(400, [this] {
                QuestionCard *card = shownCard(m_folders);
                check(QStringLiteral("several folders: a choice per folder"),
                      card && card->folderChoices().size() == 2 && !card->doneButton()->isEnabled());
                if (card && card->folderChoices().size() == 2) {
                    QComboBox *first = card->folderChoices()[0];
                    first->setCurrentIndex(first->findData(int(core::ConflictOutcome::Separate)));
                    QComboBox *second = card->folderChoices()[1];
                    second->setCurrentIndex(second->findData(int(core::ConflictOutcome::Incoming)));
                    check(QStringLiteral("several folders: Done on when each folder chose"),
                          card->doneButton()->isEnabled());
                }
                checkInView(QStringLiteral("28-list-folders"));
                grabBoth(QStringLiteral("28-list-folders"), [this] {
                    if (QuestionCard *card = shownCard(m_folders))
                        card->doneButton()->click();
                    after(1500, [this] {
                        check(QStringLiteral("several folders: each as chosen"),
                              QFileInfo(data(QStringLiteral("Архів 25/Травень (2)/звіт-0.pdf"))).size() == 3000
                                  && QFileInfo(data(QStringLiteral("Архів 25/Травень/звіт-0.pdf"))).size() == 1000
                                  && QFileInfo(data(QStringLiteral("Архів 25/Червень/звіт-0.pdf"))).size() == 3000);
                        scene14Many();
                    });
                });
            });
        });
    }

    // Three tasks, two of them paused, and a question last: wholly in view in the
    // smallest window (020-fix-3, checked again in 020-fix-7).
    void scene14Many()
    {
        m_queue.clearFinished();
        panel()->hide();
        m_window.resize(core::minimumWindowSize());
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
                writeTimed(data(QStringLiteral("Downloads 14/звіт.pdf")), 3000, newer());
                writeTimed(data(QStringLiteral("Копія 14/звіт.pdf")), 1000, older(), 'o');
                m_twice = m_queue.add(core::TransferKind::Copy,
                                      {data(QStringLiteral("Downloads 14/звіт.pdf"))},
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
        // A shot of the screen shows whatever is on top: compare it with the window's own
        // rendering, so another program's window never ends up in a screenshot.
        const QPoint inside = m_window.geometry().topLeft() - frame.topLeft();
        const QImage own = m_window.grab().toImage();
        const QImage seen = shot.toImage();
        qint64 differ = 0;
        qint64 total = 0;
        for (int y = 0; y < own.height(); y += 7) {
            for (int x = 0; x < own.width(); x += 7) {
                const QPoint at = inside + QPoint(x, y) * own.devicePixelRatio();
                if (!seen.valid(at))
                    continue;
                const QColor a = own.pixelColor(x * own.devicePixelRatio(), y * own.devicePixelRatio());
                const QColor b = seen.pixelColor(at);
                ++total;
                if (std::abs(a.red() - b.red()) + std::abs(a.green() - b.green())
                        + std::abs(a.blue() - b.blue()) > 60)
                    ++differ;
            }
        }
        const bool covered = total == 0 || differ * 100 > total * 5;
        check(QStringLiteral("%1: nothing covers the window").arg(name), !covered,
              QStringLiteral("%1 of %2 points differ").arg(differ).arg(total));
        if (covered)
            return; // never saved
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
    quint64 m_many = 0;
    quint64 m_outcome = 0;
    quint64 m_one = 0;
    quint64 m_each = 0;
    quint64 m_photo = 0;
    quint64 m_backup = 0;
    quint64 m_folders = 0;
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
