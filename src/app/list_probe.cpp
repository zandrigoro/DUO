#include "list_probe.h"

#include <QAccessible>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QHeaderView>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>
#include <vector>

#include "file_list_view.h"
#include "main_window.h"
#include "pane_widget.h"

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
        , m_view(window.pane(core::PaneSide::Left)->listView())
        , m_file(std::move(path))
    {
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("list probe: cannot write %s", qPrintable(m_file.fileName()));
        log("probe_installed"); // the reads have started just before (PaneList constructors)
        connect(&m_list, &core::PaneList::statusChanged, this, [this] {
            if (!m_listReady && m_list.status() == core::PaneList::Status::Ready) {
                m_listReady = true;
                log("list_ready"); // the prepared rows arrived on the UI thread
            }
        });
        m_view->viewport()->installEventFilter(this);
        // Connected after the view: runs when the view has handled the signal.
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
        if (event->type() != QEvent::Paint)
            return false;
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
                    QTimer::singleShot(1000, this, [this] { runSorts(0); });
                });
            });
        }
        return false;
    }

private:
    void log(const char *event, const QString &value = {})
    {
        QByteArray line = QByteArray(event) + ' ' + QByteArray::number(wallMicros());
        if (!value.isEmpty())
            line += ' ' + value.toUtf8();
        m_file.write(line + '\n');
        m_file.flush();
    }

    // Header clicks: Name (ascending at start) -> descending -> ascending; Size ascending ->
    // descending; Modified ascending -> descending.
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
            m_view->scrollToTop();
            QTimer::singleShot(500, this, [this] { startPageDown(); });
            return;
        }
        const auto &[column, label] = kClicks[step];
        log("sort_begin", QString::fromLatin1(label));
        QElapsedTimer &timer = m_sortTimer;
        timer.start();
        m_aboutToResetMs = m_resetMs = -1;
        // What a mouse click on the header section does.
        m_view->sortByHeaderSection(static_cast<int>(column));
        const double clickMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        m_view->viewport()->repaint();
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

    // One Page Down every 16 ms for 5 s ("holding Page Down"). A frame = handling the key and
    // painting the list, measured on the UI thread.
    void startPageDown()
    {
        m_view->setFocus();
        startFrames("pagedown", [this] {
            QKeyEvent press(QEvent::KeyPress, Qt::Key_PageDown, Qt::NoModifier);
            QCoreApplication::sendEvent(m_view, &press);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_PageDown, Qt::NoModifier);
            QCoreApplication::sendEvent(m_view, &release);
        }, [this] { QTimer::singleShot(500, this, [this] { startDrag(); }); });
    }

    // The scrollbar handle dragged from top to bottom in 5 s (one move every 16 ms).
    void startDrag()
    {
        QScrollBar *bar = m_view->verticalScrollBar();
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
            m_view->viewport()->repaint();
            m_frames.push_back(static_cast<double>(frame.nsecsElapsed()) / 1e6);
        };
        m_tick.start();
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
                .arg(m_view->indexAt(m_view->viewport()->rect().bottomLeft()).row()));
    }

    core::PaneList &m_list;
    FileListView *m_view;
    QFile m_file;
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
