#include "tree_probe.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <utility>
#include <vector>

#include "duo/core/targets/target_comparer.h"
#include "address_field.h"
#include "folder_popup.h"
#include "folder_tree_view.h"
#include "main_window.h"
#include "pane_widget.h"
#include "segment_bar.h"

#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>

namespace duo::app {

namespace {

qint64 wallMicros()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(now).count();
}

class TreeProbe : public QObject
{
public:
    TreeProbe(MainWindow &window, const core::WindowLayoutState &state, core::PaneTree &tree,
              QString path, QString expand)
        : QObject(&window)
        , m_state(state)
        , m_tree(tree)
        , m_view(window.pane(core::PaneSide::Left)->treeView())
        , m_file(std::move(path))
        , m_expand(std::move(expand))
        , m_pane(window.pane(core::PaneSide::Left))
        , m_dropDownRun(!qEnvironmentVariableIsEmpty("DUO_TREE_PROBE_DROPDOWN"))
    {
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("tree probe: cannot write %s", qPrintable(m_file.fileName()));
        log("probe_installed");
        m_view->viewport()->installEventFilter(this);
        connect(m_tree.model(), &core::FolderTreeModel::readFinished, this,
                [this](const QString &path) {
                    if (m_expanding && core::TargetComparer::standard().pathsEqual(path, m_expand)) {
                        m_expanding = false;
                        m_childrenRead = true;
                        log("children_read", QString::number(m_tree.model()->rowCount(
                                                 m_tree.model()->indexForPath(m_expand))));
                    }
                });
        connect(m_tree.model(), &QAbstractItemModel::modelReset, this, [this] {
            if (!m_rootsLogged) {
                m_rootsLogged = true;
                log("roots_ready"); // following starts here
            }
        });
        m_tick.setTimerType(Qt::PreciseTimer);
        m_tick.setInterval(16);
        connect(&m_tick, &QTimer::timeout, this, &TreeProbe::pageDown);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::Paint)
            return false;
        if (m_popupViewport && watched == m_popupViewport) {
            dropDownPainted();
            return false;
        }
        // Queued: runs after this paint has been handled.
        if (!m_followed && isFollowed()) {
            m_followed = true;
            QTimer::singleShot(0, this, [this] {
                log("follow_done");
                if (m_dropDownRun)
                    QTimer::singleShot(1000, this, [this] { openDropDown(); });
                else if (m_expand.isEmpty())
                    QTimer::singleShot(500, this, [this] { finish(); });
                else
                    QTimer::singleShot(1000, this, [this] { startExpand(); });
            });
        }
        if (m_childrenRead) {
            m_childrenRead = false;
            QTimer::singleShot(0, this, [this] {
                log("children_shown");
                QTimer::singleShot(1000, this, [this] {
                    log("memory_after");
                    QTimer::singleShot(500, this, [this] { startPageDown(); });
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

    bool isFollowed() const
    {
        const QString start = core::activeFolderPath(m_state.pane(core::PaneSide::Left));
        return m_tree.hasRoots() && m_tree.model()->isIdle()
               && core::TargetComparer::standard().pathsEqual(m_tree.model()->selectedPath(), start);
    }

    // The start folder is selected, not expanded: expand it first (as the user would), then
    // the big folder inside it.
    void startExpand()
    {
        if (!m_tree.model()->indexForPath(m_expand).isValid()) {
            if (++m_waits > 500) {
                log("expand_missing", m_expand);
                finish();
                return;
            }
            if (m_waits == 1)
                m_view->expand(m_tree.model()->selectedIndex());
            QTimer::singleShot(10, this, [this] { startExpand(); });
            return;
        }
        if (m_waits > 0 && !m_settled) {
            m_settled = true;
            // For the picture: a maximized window (a wider tree), the folder at the top of the
            // tree, so its rows are seen when it opens.
            if (!qEnvironmentVariableIsEmpty("DUO_TREE_PROBE_GRAB")) {
                m_view->window()->showMaximized();
                QTimer::singleShot(500, this, [this] {
                    m_view->scrollTo(m_tree.model()->indexForPath(m_expand),
                                     QAbstractItemView::PositionAtTop);
                    m_view->horizontalScrollBar()->setValue(0);
                });
            }
            QTimer::singleShot(1000, this, [this] { startExpand(); });
            return;
        }
        log("memory_before");
        QTimer::singleShot(500, this, [this] {
            const QModelIndex index = m_tree.model()->indexForPath(m_expand);
            if (!index.isValid()) {
                log("expand_missing", m_expand);
                finish();
                return;
            }
            m_expandIndex = index;
            m_expanding = true;
            log("expand_begin");
            m_view->expand(index); // as a click on the arrow
            // DUO_TREE_PROBE_GRAB=<file.png>: a picture of the left pane right now, while the
            // folder is still being read (for the report: the "reading" node).
            const QString grab = qEnvironmentVariable("DUO_TREE_PROBE_GRAB");
            if (!grab.isEmpty()) {
                QWidget *pane = m_view->window()->findChild<PaneWidget *>(QStringLiteral("paneLeft"));
                const bool reading = m_tree.model()->isReading(index);
                if (pane && reading)
                    pane->grab().save(grab);
                log("grab", reading ? QStringLiteral("reading") : QStringLiteral("too-late"));
            }
        });
    }

    // The drop-down of the last address segment (the start folder), opened as a press on its
    // arrow does; then three filter letters typed into its search field.
    void openDropDown()
    {
        SegmentBar *bar = m_pane->addressField()->segmentBar();
        const int last = bar->count() - 1;
        const QRect arrow = bar->arrowRect(last);
        if (last < 0 || arrow.isEmpty()) {
            log("dropdown_missing");
            finish();
            return;
        }
        const QPointF at = QRectF(arrow).center();
        log("dropdown_click");
        QMouseEvent press(QEvent::MouseButtonPress, at, bar->mapToGlobal(at), Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(bar, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, at, bar->mapToGlobal(at), Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(bar, &release);
        FolderPopup *popup = m_pane->folderPopup();
        if (!popup) {
            log("dropdown_missing");
            finish();
            return;
        }
        m_popup = popup;
        m_popupViewport = popup->listView()->viewport();
        m_popupViewport->installEventFilter(this);
        m_waitingFor = 0;
    }

    void dropDownPainted()
    {
        core::FolderDropDown *dropDown = m_popup ? m_popup->dropDown() : nullptr;
        if (!dropDown || m_waitingFor < 0 || dropDown->status() != core::FolderDropDown::Status::Ready)
            return;
        const int step = m_waitingFor;
        m_waitingFor = -1;
        // Queued: runs after this paint has been handled.
        QTimer::singleShot(0, this, [this, step, rows = dropDown->rowCount()] {
            if (step == 0)
                log("dropdown_shown", QStringLiteral("%1 search_field %2")
                                          .arg(rows)
                                          .arg(m_popup->searchField()->isVisible()));
            else
                log(QStringLiteral("filter_shown_%1").arg(step).toLatin1().constData(),
                    QString::number(rows));
            QTimer::singleShot(700, this, [this, step] { typeFilterLetter(step + 1); });
        });
    }

    void typeFilterLetter(int step)
    {
        static const QString kLetters = QStringLiteral("999");
        if (step > kLetters.size() || !m_popup) {
            if (m_popup)
                m_popup->close();
            QTimer::singleShot(300, this, [this] { finish(); });
            return;
        }
        const QString letter = kLetters.mid(step - 1, 1);
        log(QStringLiteral("filter_key_%1").arg(step).toLatin1().constData(), letter);
        m_waitingFor = step;
        QLineEdit *field = m_popup->searchField();
        QKeyEvent press(QEvent::KeyPress, Qt::Key_9, Qt::NoModifier, letter);
        QCoreApplication::sendEvent(field, &press);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_9, Qt::NoModifier, letter);
        QCoreApplication::sendEvent(field, &release);
    }

    void startPageDown()
    {
        m_view->setFocus();
        m_view->setCurrentIndex(m_expandIndex);
        m_frames.clear();
        m_phase.start();
        log("scroll_begin", QStringLiteral("pagedown"));
        m_tick.start();
    }

    void pageDown()
    {
        if (m_phase.elapsed() >= 5000) {
            m_tick.stop();
            logFrames();
            finish();
            return;
        }
        QElapsedTimer frame;
        frame.start();
        QKeyEvent press(QEvent::KeyPress, Qt::Key_PageDown, Qt::NoModifier);
        QCoreApplication::sendEvent(m_view, &press);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_PageDown, Qt::NoModifier);
        QCoreApplication::sendEvent(m_view, &release);
        m_view->viewport()->repaint();
        m_frames.push_back(static_cast<double>(frame.nsecsElapsed()) / 1e6);
    }

    void logFrames()
    {
        const auto over = [this](double limit) {
            return std::count_if(m_frames.begin(), m_frames.end(),
                                 [limit](double f) { return f > limit; });
        };
        std::vector<double> sorted = m_frames;
        std::sort(sorted.begin(), sorted.end());
        const double median = sorted.empty() ? 0.0 : sorted[sorted.size() / 2];
        const double longest = sorted.empty() ? 0.0 : sorted.back();
        log("scroll_end",
            QStringLiteral("pagedown frames %1 over16 %2 over33 %3 median %4 longest %5 current_row %6")
                .arg(m_frames.size())
                .arg(over(16.0))
                .arg(over(33.0))
                .arg(median, 0, 'f', 2)
                .arg(longest, 0, 'f', 2)
                .arg(m_view->currentIndex().row()));
    }

    void finish()
    {
        log("done");
        QTimer::singleShot(200, qApp, &QCoreApplication::quit);
    }

    const core::WindowLayoutState &m_state;
    core::PaneTree &m_tree;
    FolderTreeView *m_view;
    QFile m_file;
    QString m_expand;
    PaneWidget *m_pane;
    bool m_dropDownRun;
    QPointer<FolderPopup> m_popup;
    QPointer<QWidget> m_popupViewport;
    int m_waitingFor = -1; // the step whose paint is awaited (0 = opening); -1 = none
    QPersistentModelIndex m_expandIndex;
    bool m_followed = false;
    bool m_rootsLogged = false;
    bool m_settled = false;
    int m_waits = 0;
    bool m_expanding = false;
    bool m_childrenRead = false;
    QTimer m_tick;
    QElapsedTimer m_phase;
    std::vector<double> m_frames;
};

} // namespace

void installTreeProbe(MainWindow &window, const core::WindowLayoutState &state,
                      core::PaneTree &leftTree)
{
    const QString path = qEnvironmentVariable("DUO_TREE_PROBE");
    if (path.isEmpty())
        return;
    new TreeProbe(window, state, leftTree, path,
                  QDir::cleanPath(qEnvironmentVariable("DUO_TREE_PROBE_EXPAND")));
}

} // namespace duo::app
