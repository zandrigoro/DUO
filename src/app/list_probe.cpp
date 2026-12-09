#include "list_probe.h"

#include <QAccessible>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QHeaderView>
#include <QLabel>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScrollBar>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>
#include <vector>

#include "file_list_view.h"
#include "icon_list_view.h"
#include "main_window.h"
#include "pane_widget.h"
#include "refresh_button.h"
#include "tab_bar.h"
#include "view_mode_button.h"

namespace duo::app {

namespace {

qint64 wallMicros()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(now).count();
}

class ListProbe : public QObject
{
public:
    ListProbe(MainWindow &window, core::PaneList &list, QString path)
        : QObject(&window)
        , m_list(list)
        , m_pane(window.pane(core::PaneSide::Left))
        , m_file(std::move(path))
        , m_enterName(qEnvironmentVariable("DUO_LIST_PROBE_ENTER"))
        , m_refreshRun(qEnvironmentVariableIsSet("DUO_LIST_PROBE_REFRESH"))
        , m_tabsRun(qEnvironmentVariableIsSet("DUO_LIST_PROBE_TABS"))
    {
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("list probe: cannot write %s", qPrintable(m_file.fileName()));
        log("probe_installed"); // the reads have started just before (PaneList constructors)
        log("view_mode", m_list.viewMode() == core::ViewMode::Icons ? QStringLiteral("icons")
                                                                    : QStringLiteral("table"));
        connect(&m_list, &core::PaneList::statusChanged, this, [this] {
            // DUO_LIST_PROBE_ENTER: the start folder is the parent of the test folder; when it
            // is ready, the test folder is opened with Enter and measured from that press.
            if (waitingForEnter()) {
                if (!m_enterScheduled && m_list.status() == core::PaneList::Status::Ready) {
                    m_enterScheduled = true;
                    QTimer::singleShot(1000, this, [this] { pressEnter(); });
                }
                return;
            }
            if (!m_listReady && m_list.status() == core::PaneList::Status::Ready) {
                m_listReady = true;
                log("list_ready"); // the prepared rows arrived on the UI thread
            }
        });
        m_pane->listView()->viewport()->installEventFilter(this);
        m_pane->iconView()->viewport()->installEventFilter(this);
        // Connected after the views: runs when the view has handled the signal.
        connect(m_list.model(), &QAbstractItemModel::modelAboutToBeReset, this, [this] {
            if (m_sortTimer.isValid())
                m_aboutToResetMs = static_cast<double>(m_sortTimer.nsecsElapsed()) / 1e6;
        });
        connect(m_list.model(), &QAbstractItemModel::modelReset, this, [this] {
            if (m_sortTimer.isValid())
                m_resetMs = static_cast<double>(m_sortTimer.nsecsElapsed()) / 1e6;
        });
        m_tick.setTimerType(Qt::PreciseTimer);
        m_tick.setInterval(16);
        connect(&m_tick, &QTimer::timeout, this, [this] { m_onTick(); });
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() != QEvent::Paint || waitingForEnter())
            return false;
        // A tab switch is done when the list of the new tab is painted complete.
        if (!m_tabWait.isEmpty() && m_list.status() == core::PaneList::Status::Ready
            && m_list.folderPath() == m_tabWait) {
            m_tabWait.clear();
            QTimer::singleShot(0, this, [this] { endTabSwitch(); });
        }
        // Queued: runs after this paint has been handled.
        if (!m_firstRows && m_list.model()->rowCount() > 0) {
            m_firstRows = true;
            QTimer::singleShot(0, this, [this] {
                log("first_rows", QString::number(m_list.model()->rowCount()));
            });
        }
        if (!m_fullList && m_list.status() == core::PaneList::Status::Ready) {
            m_fullList = true;
            QTimer::singleShot(0, this, [this] {
                log("full_list", QString::number(m_list.model()->totalCount()));
                QTimer::singleShot(1000, this, [this] {
                    log("memory_point");
                    log("accessibility_active", QString::number(QAccessible::isActive()));
                    if (qEnvironmentVariableIsSet("DUO_LIST_PROBE_SELECT"))
                        QTimer::singleShot(1000, this, [this] { runSelection(); });
                    else if (m_tabsRun)
                        QTimer::singleShot(1000, this, [this] { runTabSwitches(0); });
                    else if (m_refreshRun)
                        QTimer::singleShot(1000, this, [this] { runRefresh(); });
                    else
                        QTimer::singleShot(1000, this, [this] { runSorts(0); });
                });
            });
        }
        return false;
    }

private:
    bool waitingForEnter() const { return !m_enterName.isEmpty() && !m_entered; }

    // Focuses the test folder's row in the parent folder and sends Enter to the list, as a
    // key press of the user would (through the pane's key handling).
    void pressEnter()
    {
        const core::FileListModel *model = m_list.model();
        int row = -1;
        for (int r = 0; r < model->rowCount(); ++r) {
            if (model->itemAt(r).name == m_enterName) {
                row = r;
                break;
            }
        }
        if (row < 0) {
            log("enter_failed", m_enterName);
            return;
        }
        m_list.model()->setFocusedRow(row);
        if (m_list.viewMode() == core::ViewMode::Icons)
            m_pane->iconView()->restoreFocus();
        else
            m_pane->listView()->restoreFocus();
        view()->setFocus();
        m_entered = true;
        log("enter_pressed", m_enterName);
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(view(), &press);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(view(), &release);
    }

    void log(const char *event, const QString &value = {})
    {
        QByteArray line = QByteArray(event) + ' ' + QByteArray::number(wallMicros());
        if (!value.isEmpty())
            line += ' ' + value.toUtf8();
        m_file.write(line + '\n');
        m_file.flush();
    }

    // Task 015 (DUO_LIST_PROBE_REFRESH): the table scrolled to the middle and the row there
    // focused; a click on the refresh button, timed until the re-read is merged; then
    // "watch_ready", after which the list-probe tool creates and deletes files in the folder
    // from outside. Every change of the rows is logged with the row count and the scroll
    // position ("rows"). The tool ends DUO.
    // Task 016 (DUO_LIST_PROBE_TABS, DUO started with --tabs N): 10 clicks on the tab row,
    // alternating tab 2 (the small parent folder) and tab 1 (the test folder), 700 ms apart;
    // each timed from the click to the new tab's complete list painted.
    void runTabSwitches(int step)
    {
        if (step >= 10) {
            log("done");
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            return;
        }
        m_tabStep = step;
        const int target = step % 2 == 0 ? 1 : 0;
        TabBar *bar = m_pane->tabBar();
        bar->ensureVisible(target);
        const QPoint at = bar->tabRect(target).center() - QPoint(20, 0);
        const QString label = QStringLiteral("%1-to-%2")
                                  .arg(target == 1 ? QStringLiteral("big") : QStringLiteral("small"),
                                       target == 1 ? QStringLiteral("small") : QStringLiteral("big"));
        log("tab_switch_begin", label + QString::number(step));
        m_tabLabel = label + QString::number(step);
        m_tabTimer.start();
        QMouseEvent press(QEvent::MouseButtonPress, at, bar->mapToGlobal(at), Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(bar, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, at, bar->mapToGlobal(at), Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(bar, &release);
        m_tabClickMs = static_cast<double>(m_tabTimer.nsecsElapsed()) / 1e6;
        m_tabWait = m_list.folderPath();
        if (m_list.status() == core::PaneList::Status::Ready)
            view()->viewport()->update(); // painted with the kept rows
    }

    void endTabSwitch()
    {
        const double totalMs = static_cast<double>(m_tabTimer.nsecsElapsed()) / 1e6;
        log("tab_switch_end", QStringLiteral("%1 %2 click %3 paint %4 rows %5")
                                  .arg(m_tabLabel)
                                  .arg(totalMs, 0, 'f', 2)
                                  .arg(m_tabClickMs, 0, 'f', 2)
                                  .arg(totalMs - m_tabClickMs, 0, 'f', 2)
                                  .arg(m_list.model()->rowCount()));
        QTimer::singleShot(700, this, [this] { runTabSwitches(m_tabStep + 1); });
    }

    // Task 023. A step: the key (or sort) and the repaint of the list and the status line.
    void timeSelection(const char *label, const std::function<void()> &step)
    {
        QElapsedTimer pause;
        pause.start();
        while (pause.elapsed() < 400) // the status line is free to update at once
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        QElapsedTimer timer;
        timer.start();
        step();
        const double stepMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        view()->viewport()->repaint();
        m_pane->statusLabel()->repaint();
        const double totalMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        log("select", QStringLiteral("%1 %2 total %3 step %4 paint %5 line %6")
                          .arg(m_list.viewMode() == core::ViewMode::Icons ? QStringLiteral("icons")
                                                                          : QStringLiteral("table"),
                               QString::fromLatin1(label))
                          .arg(totalMs, 0, 'f', 2)
                          .arg(stepMs, 0, 'f', 2)
                          .arg(totalMs - stepMs, 0, 'f', 2)
                          .arg(m_pane->statusLabel()->text()));
    }

    void runSelection()
    {
        const auto key = [this](int code, Qt::KeyboardModifiers modifiers) {
            return [this, code, modifiers] {
                QKeyEvent press(QEvent::KeyPress, code, modifiers);
                QCoreApplication::sendEvent(view(), &press);
            };
        };
        const Qt::KeyboardModifiers ctrlShift = Qt::ControlModifier | Qt::ShiftModifier;
        core::FileListModel *model = m_list.model();
        for (int round = 0; round < 2; ++round) {
            view()->setFocus();
            timeSelection("ctrl-a", key(Qt::Key_A, Qt::ControlModifier));
            timeSelection("invert-all", key(Qt::Key_A, ctrlShift));
            timeSelection("space", key(Qt::Key_Space, Qt::NoModifier));
            timeSelection("invert-one", key(Qt::Key_A, ctrlShift));
            timeSelection("esc", key(Qt::Key_Escape, Qt::NoModifier));
            QList<core::FileListModel::RowRun> everySecond;
            for (int row = 0; row < model->rowCount(); row += 2)
                everySecond.append({row, row});
            timeSelection("every-second", [&] {
                model->beginBand(false);
                model->setBandRows(everySecond);
                model->endBand();
            });
            timeSelection("invert-scattered", key(Qt::Key_A, ctrlShift));
            timeSelection("sort-scattered", [this] { m_list.sortBy(core::FileListColumn::Name); });
            timeSelection("page-down-scattered", key(Qt::Key_PageDown, Qt::ControlModifier));
            m_pane->viewModeButton()->click();
        }
        if (qEnvironmentVariable("DUO_LIST_PROBE_SELECT") == QLatin1String("copy")) {
            timeSelection("ctrl-a", key(Qt::Key_A, Qt::ControlModifier));
            timeSelection("f5", key(Qt::Key_F5, Qt::NoModifier));
            timeSelection("f5-again", key(Qt::Key_F5, Qt::NoModifier));
        }
        log("done");
        // exit(), not quit(): quit() would ask about the running copy.
        QTimer::singleShot(200, qApp, [] { QCoreApplication::exit(0); });
    }

    void runRefresh()
    {
        QScrollBar *bar = view()->verticalScrollBar();
        bar->setValue(bar->maximum() / 2);
        const QModelIndex middle = view()->indexAt(QPoint(8, view()->viewport()->height() / 2));
        if (middle.isValid()) {
            m_list.model()->setFocusedRow(middle.row());
            m_pane->listView()->restoreFocus();
        }
        view()->viewport()->repaint();
        log("scroll_value", QString::number(bar->value()));
        const auto logRows = [this] {
            log("rows", QStringLiteral("%1 scroll %2 focused %3")
                            .arg(m_list.model()->rowCount())
                            .arg(view()->verticalScrollBar()->value())
                            .arg(m_list.model()->focusedRow() >= 0
                                     ? m_list.model()->itemAt(m_list.model()->focusedRow()).name
                                     : QString()));
        };
        for (auto signal : {&QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved}) {
            connect(m_list.model(), signal, this, [this, logRows] {
                // Once per change, after the views have handled all of its signals.
                if (!m_rowsLogQueued) {
                    m_rowsLogQueued = true;
                    QTimer::singleShot(0, this, [this, logRows] {
                        m_rowsLogQueued = false;
                        logRows();
                    });
                }
            });
        }
        connect(m_list.model(), &QAbstractItemModel::layoutChanged, this, [this, logRows] {
            if (!m_rowsLogQueued) {
                m_rowsLogQueued = true;
                QTimer::singleShot(0, this, [this, logRows] {
                    m_rowsLogQueued = false;
                    logRows();
                });
            }
        });

        log("refresh_begin");
        m_refreshClock.start();
        m_pane->refreshButton()->click();
        m_poll.setInterval(1);
        connect(&m_poll, &QTimer::timeout, this, [this] {
            if (m_list.isReading())
                return;
            m_poll.stop();
            view()->viewport()->repaint();
            log("refresh_end", QStringLiteral("%1 scroll %2 reads %3")
                                   .arg(static_cast<double>(m_refreshClock.nsecsElapsed()) / 1e6, 0, 'f', 1)
                                   .arg(view()->verticalScrollBar()->value())
                                   .arg(m_list.readsStarted()));
            QTimer::singleShot(1000, this, [this] { log("watch_ready"); });
        });
        m_poll.start();
    }

    // The view now shown (table or icons).
    QAbstractItemView *view() const { return m_pane->currentView(); }

    // Header clicks: Name (ascending at start) -> descending -> ascending; Size ascending ->
    // descending; Modified ascending -> descending. In icon view (no header) the same sorts
    // go to Core directly, as a sort menu would do.
    void runSorts(int step)
    {
        static const std::pair<core::FileListColumn, const char *> kClicks[] = {
            {core::FileListColumn::Name, "name-desc"},
            {core::FileListColumn::Name, "name-asc"},
            {core::FileListColumn::Size, "size-asc"},
            {core::FileListColumn::Size, "size-desc"},
            {core::FileListColumn::Modified, "modified-asc"},
            {core::FileListColumn::Modified, "modified-desc"},
        };
        if (step >= static_cast<int>(std::size(kClicks))) {
            QTimer::singleShot(500, this, [this] { runSwitches(0); });
            return;
        }
        const auto &[column, label] = kClicks[step];
        log("sort_begin", QString::fromLatin1(label));
        QElapsedTimer &timer = m_sortTimer;
        timer.start();
        m_aboutToResetMs = m_resetMs = -1;
        if (m_list.viewMode() == core::ViewMode::Table)
            m_pane->listView()->sortByHeaderSection(static_cast<int>(column)); // a header click
        else
            m_list.sortBy(column);
        const double clickMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        view()->viewport()->repaint();
        const double totalMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        log("sort_end", QStringLiteral("%1 %2 click %3 paint %4")
                            .arg(QString::fromLatin1(label))
                            .arg(totalMs, 0, 'f', 2)
                            .arg(clickMs, 0, 'f', 2)
                            .arg(totalMs - clickMs, 0, 'f', 2));
        // Where the sort step spent its time: until the views handled "about to reset",
        // until they handled "reset" (the model's own sort lies between the two).
        log("sort_detail", QStringLiteral("%1 about_to_reset %2 reset_done %3")
                               .arg(QString::fromLatin1(label))
                               .arg(m_aboutToResetMs, 0, 'f', 2)
                               .arg(m_resetMs, 0, 'f', 2));
        QTimer::singleShot(700, this, [this, step] { runSorts(step + 1); });
    }

    // Two presses of the view mode button: to the other mode and back, 700 ms apart, each timed
    // from the click to the repainted list of the new mode.
    void runSwitches(int step)
    {
        if (step >= 2) {
            view()->scrollToTop();
            QTimer::singleShot(500, this, [this] { startPageDown(); });
            return;
        }
        const QString label = m_list.viewMode() == core::ViewMode::Table
                                  ? QStringLiteral("table-to-icons")
                                  : QStringLiteral("icons-to-table");
        log("switch_begin", label);
        QElapsedTimer timer;
        timer.start();
        m_pane->viewModeButton()->click();
        const double clickMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        view()->viewport()->repaint();
        const double totalMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        log("switch_end", QStringLiteral("%1 %2 click %3 paint %4")
                              .arg(label)
                              .arg(totalMs, 0, 'f', 2)
                              .arg(clickMs, 0, 'f', 2)
                              .arg(totalMs - clickMs, 0, 'f', 2));
        QTimer::singleShot(700, this, [this, step] { runSwitches(step + 1); });
    }

    // One Page Down every 16 ms for 5 s ("holding Page Down"). A frame = handling the key and
    // painting the list, measured on the UI thread.
    void startPageDown()
    {
        view()->setFocus();
        startFrames("pagedown", [this] {
            QKeyEvent press(QEvent::KeyPress, Qt::Key_PageDown, Qt::NoModifier);
            QCoreApplication::sendEvent(view(), &press);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_PageDown, Qt::NoModifier);
            QCoreApplication::sendEvent(view(), &release);
        }, [this] { QTimer::singleShot(500, this, [this] { startDrag(); }); });
    }

    // The scrollbar handle dragged from top to bottom in 5 s (one move every 16 ms).
    void startDrag()
    {
        QScrollBar *bar = view()->verticalScrollBar();
        bar->setValue(0);
        bar->setSliderDown(true);
        m_dragStart.start();
        startFrames("drag", [this, bar] {
            const double t = std::min(1.0, static_cast<double>(m_dragStart.elapsed()) / 5000.0);
            bar->setSliderPosition(static_cast<int>(t * bar->maximum()));
        }, [this, bar] {
            bar->setSliderDown(false);
            log("accessibility_active", QString::number(QAccessible::isActive()));
            log("done");
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
        });
    }

    void startFrames(const char *label, std::function<void()> step, std::function<void()> next)
    {
        m_label = label;
        m_frames.clear();
        m_phase.start();
        log("scroll_begin", QString::fromLatin1(label));
        m_onTick = [this, step = std::move(step), next = std::move(next)] {
            if (m_phase.elapsed() >= 5000) {
                m_tick.stop();
                logFrames();
                next();
                return;
            }
            QElapsedTimer frame;
            frame.start();
            step();
            view()->viewport()->repaint();
            m_frames.push_back(static_cast<double>(frame.nsecsElapsed()) / 1e6);
        };
        m_tick.start();
    }

    // The row at the bottom left of the list (in icon view the corner can be in the space
    // between tiles: then a few pixels higher).
    int lastVisibleRow() const
    {
        const QRect area = view()->viewport()->rect();
        for (int y = area.bottom(); y > area.bottom() - 200 && y > area.top(); y -= 4) {
            const QModelIndex index = view()->indexAt(QPoint(area.left() + 8, y));
            if (index.isValid())
                return index.row();
        }
        return -1;
    }

    void logFrames()
    {
        const auto over = [this](double limit) {
            return std::count_if(m_frames.begin(), m_frames.end(),
                                 [limit](double f) { return f > limit; });
        };
        QStringList all;
        for (const double frame : m_frames)
            all << QString::number(frame, 'f', 2);
        log("frames", all.join(QLatin1Char(',')));

        std::vector<double> sorted = m_frames;
        std::sort(sorted.begin(), sorted.end());
        const double median = sorted.empty() ? 0.0 : sorted[sorted.size() / 2];
        const double longest = sorted.empty() ? 0.0 : sorted.back();
        log("scroll_end",
            QStringLiteral("%1 frames %2 over16 %3 over33 %4 median %5 longest %6 last_row %7")
                .arg(QString::fromLatin1(m_label))
                .arg(m_frames.size())
                .arg(over(16.0))
                .arg(over(33.0))
                .arg(median, 0, 'f', 2)
                .arg(longest, 0, 'f', 2)
                .arg(lastVisibleRow()));
    }

    core::PaneList &m_list;
    PaneWidget *m_pane;
    QFile m_file;
    QString m_enterName;
    bool m_refreshRun = false;
    bool m_tabsRun = false;
    QString m_tabWait; // the folder whose painted list ends a tab switch
    QString m_tabLabel;
    QElapsedTimer m_tabTimer;
    double m_tabClickMs = 0;
    int m_tabStep = 0;
    bool m_rowsLogQueued = false;
    QElapsedTimer m_refreshClock;
    QTimer m_poll;
    bool m_enterScheduled = false;
    bool m_entered = false;
    bool m_listReady = false;
    QElapsedTimer m_sortTimer;
    double m_aboutToResetMs = -1;
    double m_resetMs = -1;
    bool m_firstRows = false;
    bool m_fullList = false;
    QTimer m_tick;
    QElapsedTimer m_phase;
    QElapsedTimer m_dragStart;
    const char *m_label = "";
    std::vector<double> m_frames;
    std::function<void()> m_onTick = [] {};
};

} // namespace

void installListProbe(MainWindow &window, core::PaneList &leftList)
{
    const QString path = qEnvironmentVariable("DUO_LIST_PROBE");
    if (path.isEmpty())
        return;
    new ListProbe(window, leftList, path);
}

} // namespace duo::app
