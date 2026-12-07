#include "click_probe.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMouseEvent>
#include <QTimer>

#include <chrono>
#include <functional>
#include <vector>

#include "duo/core/tree/folder_tree_model.h"
#include "file_list_view.h"
#include "folder_tree_view.h"
#include "icon_list_view.h"
#include "main_window.h"
#include "pane_widget.h"

namespace duo::app {

namespace {

using core::PaneSide;

qint64 wallMicros()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(now).count();
}

const char *sideName(PaneSide side)
{
    return side == PaneSide::Left ? "left" : "right";
}

enum class Where {
    Table,
    Icons,
    Tree,
};

struct Case
{
    const char *name;
    PaneSide side;
    PaneSide active; // the active pane before the clicks
    Where where;
};

const std::vector<Case> &cases()
{
    static const std::vector<Case> all{
        {"table-active-left", PaneSide::Left, PaneSide::Left, Where::Table},
        {"table-inactive-right", PaneSide::Right, PaneSide::Left, Where::Table},
        {"table-inactive-left", PaneSide::Left, PaneSide::Right, Where::Table},
        {"icons-active-left", PaneSide::Left, PaneSide::Left, Where::Icons},
        {"icons-inactive-right", PaneSide::Right, PaneSide::Left, Where::Icons},
        {"tree-active-left", PaneSide::Left, PaneSide::Left, Where::Tree},
        {"tree-inactive-right", PaneSide::Right, PaneSide::Left, Where::Tree},
    };
    return all;
}

class ClickProbe : public QObject
{
public:
    ClickProbe(MainWindow &window, core::WindowLayoutState &state, core::PaneList &leftList,
               core::PaneList &rightList, core::PaneTree &leftTree, core::PaneTree &rightTree,
               const QString &path, const QString &work)
        : QObject(&window)
        , m_window(window)
        , m_state(state)
        , m_lists{&leftList, &rightList}
        , m_trees{&leftTree, &rightTree}
        , m_file(path)
        , m_work(work)
    {
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("click probe: cannot write %s", qPrintable(path));
        qApp->installEventFilter(this);
        for (const PaneSide side : {PaneSide::Left, PaneSide::Right}) {
            PaneWidget *pane = m_window.pane(side);
            for (QAbstractItemView *view : {static_cast<QAbstractItemView *>(pane->listView()),
                                            static_cast<QAbstractItemView *>(pane->iconView()),
                                            static_cast<QAbstractItemView *>(pane->treeView())}) {
                connect(view, &QAbstractItemView::doubleClicked, this,
                        [this, side, view](const QModelIndex &index) {
                            log("signal", QStringLiteral("doubleClicked %1 %2 %3")
                                              .arg(QLatin1String(sideName(side)),
                                                   QLatin1String(view->metaObject()->className()),
                                                   index.data().toString()));
                        });
                connect(view, &QAbstractItemView::clicked, this,
                        [this, side, view](const QModelIndex &index) {
                            log("signal", QStringLiteral("clicked %1 %2 %3")
                                              .arg(QLatin1String(sideName(side)),
                                                   QLatin1String(view->metaObject()->className()),
                                                   index.data().toString()));
                        });
            }
        }
        connect(&m_state, &core::WindowLayoutState::changed, this, [this] {
            const QString path = core::activeFolderPath(m_state.pane(m_caseSide));
            if (path != m_lastPath) {
                m_lastPath = path;
                ++m_navigations;
                log("navigated", QStringLiteral("%1 %2").arg(QLatin1String(sideName(m_caseSide)), path));
            }
        });
        QTimer::singleShot(500, this, [this] { runCase(0); });
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const QEvent::Type type = event->type();
        if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease
            && type != QEvent::MouseButtonDblClick)
            return false;
        if (!watched->isWidgetType())
            return false; // the window (QWidgetWindow) gets it first; the widgets are enough
        const auto *mouse = static_cast<QMouseEvent *>(event);
        const char *name = type == QEvent::MouseButtonPress     ? "press"
                           : type == QEvent::MouseButtonRelease ? "release"
                                                                : "dblclick";
        const auto *widget = static_cast<QWidget *>(watched);
        const QWidget *owner = widget->parentWidget() ? widget->parentWidget() : widget;
        log("mouse", QStringLiteral("%1 button %2 buttons %3 ts %4 at %5,%6 %7/%8 (in %9) accepted-before %10")
                         .arg(QLatin1String(name))
                         .arg(static_cast<int>(mouse->button()))
                         .arg(static_cast<int>(mouse->buttons()))
                         .arg(mouse->timestamp())
                         .arg(mouse->position().x())
                         .arg(mouse->position().y())
                         .arg(QLatin1String(widget->metaObject()->className()), widget->objectName(),
                              QLatin1String(owner->metaObject()->className()))
                         .arg(mouse->isAccepted()));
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

    QString folderOf(const Case &c) const
    {
        return c.where == Where::Tree ? m_work + QStringLiteral("/target/inner") : m_work;
    }

    QString expectedOf(const Case &) const { return m_work + QStringLiteral("/target"); }

    void runCase(int i)
    {
        if (i >= static_cast<int>(cases().size())) {
            log("done");
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            return;
        }
        const Case &c = cases()[static_cast<std::size_t>(i)];
        m_caseSide = c.side;
        m_state.navigateActiveTab(c.side, core::FolderTarget{folderOf(c)});
        m_state.setActiveTabViewMode(c.side, c.where == Where::Icons ? core::ViewMode::Icons
                                                                     : core::ViewMode::Table);
        if (c.where == Where::Tree)
            m_trees[index(c.side)]->setVisible(true);
        m_state.setActivePane(c.active);
        m_lastPath = core::activeFolderPath(m_state.pane(c.side));
        waitReady(i, 0);
    }

    static std::size_t index(PaneSide side) { return side == PaneSide::Left ? 0 : 1; }

    bool ready(const Case &c) const
    {
        if (m_lists[index(c.side)]->status() != core::PaneList::Status::Ready)
            return false;
        if (c.where != Where::Tree)
            return true;
        const core::PaneTree *tree = m_trees[index(c.side)];
        return tree->hasRoots() && tree->model()->isIdle()
               && tree->model()->indexForPath(expectedOf(c)).isValid();
    }

    void waitReady(int i, int tries)
    {
        const Case &c = cases()[static_cast<std::size_t>(i)];
        if (!ready(c) && tries < 100) {
            QTimer::singleShot(50, this, [this, i, tries] { waitReady(i, tries + 1); });
            return;
        }
        QTimer::singleShot(400, this, [this, i] { publishTarget(i); });
    }

    void publishTarget(int i)
    {
        const Case &c = cases()[static_cast<std::size_t>(i)];
        PaneWidget *pane = m_window.pane(c.side);
        QAbstractItemView *view = nullptr;
        QModelIndex target;
        if (c.where == Where::Tree) {
            view = pane->treeView();
            target = m_trees[index(c.side)]->model()->indexForPath(expectedOf(c));
        } else {
            view = c.where == Where::Icons ? static_cast<QAbstractItemView *>(pane->iconView())
                                           : static_cast<QAbstractItemView *>(pane->listView());
            const core::FileListModel *model = m_lists[index(c.side)]->model();
            for (int row = 0; row < model->rowCount(); ++row) {
                if (model->itemAt(row).name == QLatin1String("target")) {
                    target = view->model()->index(row, view == pane->iconView()
                                                           ? static_cast<int>(core::FileListColumn::Name)
                                                           : 0);
                    break;
                }
            }
        }
        if (!target.isValid()) {
            log("result", QStringLiteral("%1 no_target").arg(QLatin1String(c.name)));
            runCase(i + 1);
            return;
        }
        view->scrollTo(target);
        const QRect rect = view->visualRect(target);
        // A point on the name: a little right of the icon, in the middle of the row.
        const QPoint local(rect.left() + std::min(rect.width() / 2, 40), rect.center().y());
        const QPoint global = view->viewport()->mapToGlobal(local);
        const qreal ratio = view->devicePixelRatioF();
        m_navigations = 0;
        log("target", QStringLiteral("%1 %2 %3").arg(QLatin1String(c.name))
                          .arg(qRound(global.x() * ratio))
                          .arg(qRound(global.y() * ratio)));
        QTimer::singleShot(1500, this, [this, i] {
            const Case &now = cases()[static_cast<std::size_t>(i)];
            const QString path = core::activeFolderPath(m_state.pane(now.side));
            const bool opened = path == expectedOf(now);
            log("result", QStringLiteral("%1 %2 navigations %3 folder %4")
                              .arg(QLatin1String(now.name),
                                   QLatin1String(opened ? "opened" : "not_opened"))
                              .arg(m_navigations)
                              .arg(path));
            runCase(i + 1);
        });
    }

    MainWindow &m_window;
    core::WindowLayoutState &m_state;
    core::PaneList *m_lists[2];
    core::PaneTree *m_trees[2];
    QFile m_file;
    QString m_work;
    PaneSide m_caseSide = PaneSide::Left;
    QString m_lastPath;
    int m_navigations = 0;
};

} // namespace

void installClickProbe(MainWindow &window, core::WindowLayoutState &state,
                       core::PaneList &leftList, core::PaneList &rightList,
                       core::PaneTree &leftTree, core::PaneTree &rightTree)
{
    const QString path = qEnvironmentVariable("DUO_CLICK_PROBE");
    if (path.isEmpty())
        return;
    new ClickProbe(window, state, leftList, rightList, leftTree, rightTree, path,
                   QDir::cleanPath(qEnvironmentVariable("DUO_CLICK_PROBE_FOLDER")));
}

} // namespace duo::app
