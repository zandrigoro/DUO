#include "click_probe.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QListView>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScreen>
#include <QTimer>

#include <chrono>
#include <functional>
#include <vector>

#include "address_field.h"
#include "duo/core/tree/folder_tree_model.h"
#include "file_list_view.h"
#include "folder_popup.h"
#include "folder_tree_view.h"
#include "history_popup.h"
#include "icon_list_view.h"
#include "main_window.h"
#include "pane_widget.h"
#include "segment_bar.h"
#include "tab_bar.h"
#include "tab_list_popup.h"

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

// The popup cases (task 016-fix-1, DUO_CLICK_PROBE_POPUPS set): a folder in the drop-down of
// an address segment, a segment in the « menu of the hidden segments, and the first tab in the
// "All tabs" list (any click there only switches to the tab).
enum class PopupKind {
    DropDown, // the drop-down of the work folder's segment; the target is "target"
    Overflow, // the « menu; the target is the last hidden segment
    AllTabs,  // the "All tabs" list; the target is the first tab, the last one is active
    History,  // the history journal (▾ at the address); the targets are "target" and "third"
};

struct PopupCase
{
    const char *name;
    PaneSide side;
    PaneSide active; // the active pane before the popup opens
    PopupKind kind;
};

const std::vector<PopupCase> &popupCases()
{
    static const std::vector<PopupCase> all{
        {"dropdown-active-left", PaneSide::Left, PaneSide::Left, PopupKind::DropDown},
        {"dropdown-inactive-right", PaneSide::Right, PaneSide::Left, PopupKind::DropDown},
        {"overflow-active-left", PaneSide::Left, PaneSide::Left, PopupKind::Overflow},
        {"overflow-inactive-right", PaneSide::Right, PaneSide::Left, PopupKind::Overflow},
        {"alltabs-active-left", PaneSide::Left, PaneSide::Left, PopupKind::AllTabs},
        {"history-active-left", PaneSide::Left, PaneSide::Left, PopupKind::History},
        {"history-inactive-right", PaneSide::Right, PaneSide::Left, PopupKind::History},
    };
    return all;
}

// The deep folder of the « cases (made by the tool): long names, so that the first segments
// are hidden behind «.
QString deepFolderOf(const QString &work)
{
    QString path = work + QStringLiteral("/target/inner");
    for (int i = 1; i <= 4; ++i)
        path += QStringLiteral("/long-name-to-hide-segments-%1").arg(i);
    return path;
}

class ClickProbe : public QObject
{
public:
    ClickProbe(MainWindow &window, core::WindowLayoutState &state, core::PaneList &leftList,
               core::PaneList &rightList, core::PaneTree &leftTree, core::PaneTree &rightTree,
               core::HistoryJournal &journal, const QString &path, const QString &work)
        : QObject(&window)
        , m_window(window)
        , m_state(state)
        , m_journal(journal)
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
        // Every target must be on the screen: Windows may place a new window partly off it.
        if (const QScreen *screen = m_window.screen()) {
            const QRect area = screen->availableGeometry();
            if (!area.contains(m_window.frameGeometry()))
                m_window.move(area.topLeft() + QPoint(20, 20));
        }
        m_popups = qEnvironmentVariableIsSet("DUO_CLICK_PROBE_POPUPS");
        m_closeBy = qEnvironmentVariable("DUO_CLICK_PROBE_POPUPS");
        const bool typing = m_closeBy == QLatin1String("typing");
        if (m_closeBy != QLatin1String("esc") && m_closeBy != QLatin1String("outside"))
            m_closeBy.clear();
        QTimer::singleShot(500, this, [this, typing] {
            if (typing)
                runTyping();
            else
                m_popups ? runPopupCase(0) : runCase(0);
        });
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const QEvent::Type type = event->type();
        if (type == QEvent::KeyPress && watched->isWidgetType()) {
            const auto *key = static_cast<QKeyEvent *>(event);
            log("keypress", QStringLiteral("key %1 modifiers %2 scan %3 vk %4 text %5 (in %6/%7)")
                                .arg(key->key())
                                .arg(static_cast<int>(key->modifiers()))
                                .arg(key->nativeScanCode())
                                .arg(key->nativeVirtualKey())
                                .arg(key->text(),
                                     QLatin1String(watched->metaObject()->className()),
                                     watched->objectName()));
            return false;
        }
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

    // --- The popup cases -----------------------------------------------------------------

    void runPopupCase(int i)
    {
        if (QWidget *open = QApplication::activePopupWidget())
            open->close();
        if (i >= static_cast<int>(popupCases().size())) {
            log("done");
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            return;
        }
        const PopupCase &c = popupCases()[static_cast<std::size_t>(i)];
        m_caseSide = c.side;
        m_state.navigateActiveTab(c.side, core::FolderTarget{c.kind == PopupKind::Overflow
                                                                 ? deepFolderOf(m_work)
                                                                 : m_work + QStringLiteral("/another")});
        if (c.kind == PopupKind::AllTabs) {
            if (m_state.tabs(c.side).size() < 2)
                m_state.newTab(c.side);
            m_state.setActiveTabIndex(c.side, static_cast<int>(m_state.tabs(c.side).size()) - 1);
        }
        m_state.setActiveTabViewMode(c.side, core::ViewMode::Table);
        m_state.setActivePane(c.active);
        waitPopupReady(i, 0);
    }

    void waitPopupReady(int i, int tries)
    {
        const PopupCase &c = popupCases()[static_cast<std::size_t>(i)];
        if (m_lists[index(c.side)]->status() != core::PaneList::Status::Ready && tries < 100) {
            QTimer::singleShot(50, this, [this, i, tries] { waitPopupReady(i, tries + 1); });
            return;
        }
        QTimer::singleShot(400, this, [this, i] { openPopup(i); });
    }

    // A point to click in a popup (global, device pixels) and the folder it opens.
    struct PopupTarget
    {
        QPoint point;
        QString path;
    };

    static QPoint devicePoint(QWidget *in, const QPoint &global)
    {
        const qreal ratio = in->devicePixelRatioF();
        return {qRound(global.x() * ratio), qRound(global.y() * ratio)};
    }

    static QPoint rowPoint(QListView *list, const QModelIndex &index)
    {
        const QRect rect = list->visualRect(index);
        const QPoint local(rect.left() + std::min(rect.width() / 2, 40), rect.center().y());
        return devicePoint(list, list->viewport()->mapToGlobal(local));
    }

    void skipCase(int i, const char *why)
    {
        log("result", QStringLiteral("%1 no_target (%2)")
                          .arg(QLatin1String(popupCases()[static_cast<std::size_t>(i)].name),
                               QLatin1String(why)));
        runPopupCase(i + 1);
    }

    void openPopup(int i)
    {
        const PopupCase &c = popupCases()[static_cast<std::size_t>(i)];
        PaneWidget *pane = m_window.pane(c.side);
        SegmentBar *bar = pane->addressField()->segmentBar();
        const QList<core::AddressSegment> segments = pane->navigator().segments();
        if (c.kind == PopupKind::AllTabs) {
            pane->showAllTabs(); // as a press on ▾
            QTimer::singleShot(300, this, [this, i, pane] {
                TabListPopup *popup = pane->tabListPopup();
                auto *list = popup ? popup->findChild<QListView *>() : nullptr;
                if (!list || list->model()->rowCount() < 2)
                    return skipCase(i, "no list");
                publishPopupTarget(i, {rowPoint(list, list->model()->index(0, 0)), {}}, {});
            });
            return;
        }
        if (c.kind == PopupKind::History) {
            // Visited places (both panes share the journal): the two targets on top.
            m_journal.record(core::FolderTarget{m_work + QStringLiteral("/third")});
            m_journal.record(core::FolderTarget{m_work + QStringLiteral("/target")});
            pane->showHistory(); // as a press on ▾
            QTimer::singleShot(300, this, [this, i, pane] {
                HistoryPopup *popup = pane->historyPopup();
                QListView *list = popup ? popup->listView() : nullptr;
                QModelIndex first;
                QModelIndex second;
                for (int row = 0; list && row < list->model()->rowCount(); ++row) {
                    const QModelIndex at = list->model()->index(row, 0);
                    if (at.data().toString() == QLatin1String("target"))
                        first = at;
                    else if (at.data().toString() == QLatin1String("third"))
                        second = at;
                }
                if (!first.isValid() || !second.isValid())
                    return skipCase(i, "no history rows");
                publishPopupTarget(i, {rowPoint(list, first), m_work + QStringLiteral("/target")},
                                   {rowPoint(list, second), m_work + QStringLiteral("/third")});
            });
            return;
        }
        if (c.kind == PopupKind::Overflow) {
            const int hidden = std::min<int>(bar->hiddenCount(), static_cast<int>(segments.size()));
            if (hidden < 2)
                return skipCase(i, "fewer than 2 hidden");
            emit bar->overflowPressed(); // as a press on «
            QTimer::singleShot(300, this, [this, i, hidden, segments] {
                auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                if (!menu || menu->actions().size() < hidden)
                    return skipCase(i, "no menu");
                const auto at = [&](int item) {
                    const QRect rect = menu->actionGeometry(menu->actions()[item]);
                    return PopupTarget{devicePoint(menu, menu->mapToGlobal(rect.center())),
                                       segments[item].path};
                };
                // The last hidden segment, then the one before it.
                publishPopupTarget(i, at(hidden - 1), at(hidden - 2));
            });
            return;
        }
        int segment = -1;
        for (int s = 0; s < segments.size(); ++s) {
            if (QDir::cleanPath(segments[s].path) == m_work)
                segment = s;
        }
        if (segment < 0)
            return skipCase(i, "no segment");
        emit bar->arrowPressed(segment); // as a press on the arrow after the work folder
        waitDropDown(i, 0);
    }

    void waitDropDown(int i, int tries)
    {
        const PopupCase &c = popupCases()[static_cast<std::size_t>(i)];
        FolderPopup *popup = m_window.pane(c.side)->folderPopup();
        auto *list = popup ? popup->findChild<QListView *>() : nullptr;
        QModelIndex first;
        QModelIndex second;
        if (list && list->isVisible()) {
            for (int row = 0; row < list->model()->rowCount(); ++row) {
                const QModelIndex at = list->model()->index(row, 0);
                if (at.data().toString() == QLatin1String("target"))
                    first = at;
                else if (at.data().toString() == QLatin1String("third"))
                    second = at;
            }
        }
        if (!first.isValid() || !second.isValid()) {
            if (tries < 100)
                QTimer::singleShot(50, this, [this, i, tries] { waitDropDown(i, tries + 1); });
            else
                skipCase(i, "no drop-down rows");
            return;
        }
        QTimer::singleShot(300, this, [this, i, list, first, second] {
            publishPopupTarget(i, {rowPoint(list, first), m_work + QStringLiteral("/target")},
                               {rowPoint(list, second), m_work + QStringLiteral("/third")});
        });
    }

    // Step 1: the tool clicks `first` with its mode. When the mode keeps the popup open (a tab
    // behind: DUO_CLICK_PROBE_POPUPS is "esc" or "outside"), step 2: it clicks `second` in the
    // same open popup, and step 3 closes the popup with Esc or with a plain click outside it,
    // on the tab after the active one in the tab row (if that click went through too, that
    // tab would become active).
    void publishPopupTarget(int i, const PopupTarget &first, const PopupTarget &second)
    {
        const PopupCase &c = popupCases()[static_cast<std::size_t>(i)];
        m_tabsBefore = static_cast<int>(m_state.tabs(c.side).size());
        m_activeBefore = m_state.activeTabIndex(c.side);
        m_folderBefore = core::activeFolderPath(m_state.pane(c.side));
        m_allTabsCase = c.kind == PopupKind::AllTabs;
        m_openedBehind.clear();
        m_expected = first.path;
        const QString name = QLatin1String(c.name);
        log("target", QStringLiteral("%1 %2 %3").arg(name).arg(first.point.x()).arg(first.point.y()));
        QTimer::singleShot(1500, this, [this, i, second, name] {
            const QString where = logPopupResult(name);
            const bool stepTwo = !m_closeBy.isEmpty() && !m_allTabsCase
                                 && where == QLatin1String("behind1")
                                 && QApplication::activePopupWidget();
            if (!stepTwo)
                return runPopupCase(i + 1);
            m_openedBehind.append(m_expected);
            m_expected = second.path;
            log("target", QStringLiteral("%1-second %2 %3").arg(name).arg(second.point.x())
                              .arg(second.point.y()));
            QTimer::singleShot(1500, this, [this, i, name] {
                logPopupResult(name + QStringLiteral("-second"));
                m_openedBehind.append(m_expected);
                m_expected.clear();
                if (m_closeBy == QLatin1String("esc")) {
                    log("key", name + QStringLiteral("-close"));
                } else {
                    const PopupCase &now = popupCases()[static_cast<std::size_t>(i)];
                    TabBar *tabs = m_window.pane(now.side)->tabBar();
                    const QRect tab = tabs->tabRect(m_state.activeTabIndex(now.side) + 1);
                    const QPoint at = devicePoint(tabs, tabs->mapToGlobal(tab.center()));
                    log("plain", QStringLiteral("%1-close %2 %3").arg(name).arg(at.x()).arg(at.y()));
                }
                QTimer::singleShot(1000, this, [this, i, name] {
                    logPopupResult(name + QStringLiteral("-close"));
                    runPopupCase(i + 1);
                });
            });
        });
    }

    QString logPopupResult(const QString &name)
    {
        const QString where = whereOpened(m_caseSide);
        log("result", QStringLiteral("%1 %2 popup %3 expected %4")
                          .arg(name, where,
                               QLatin1String(QApplication::activePopupWidget() ? "open" : "closed"),
                               m_expected.isEmpty() ? QStringLiteral("-") : m_expected));
        return where;
    }

    // Where the folders were opened, from the tabs of `side` before the case and now:
    // "current" (m_expected in the same tab), "behind<k>" (the k folders of m_openedBehind and
    // m_expected in new inactive tabs after the active one, the newest first), "front"
    // (m_expected in a new active tab), "switched" (the first tab became active: the All tabs
    // cases), "nothing" or "other".
    QString whereOpened(PaneSide side) const
    {
        const std::vector<core::Tab> &tabs = m_state.tabs(side);
        const int count = static_cast<int>(tabs.size());
        const int active = m_state.activeTabIndex(side);
        const QString folder = core::activeFolderPath(m_state.pane(side));
        const auto folderOfTab = [&](int at) {
            if (at < 0 || at >= count)
                return QString();
            const auto *target = tabs[static_cast<std::size_t>(at)].target().as<core::FolderTarget>();
            return target ? target->path : QString();
        };
        if (m_allTabsCase && count == m_tabsBefore && active == 0 && m_activeBefore != 0)
            return QStringLiteral("switched");
        QStringList opened = m_openedBehind;
        if (!m_expected.isEmpty())
            opened.append(m_expected);
        if (count == m_tabsBefore && active == m_activeBefore) {
            if (!m_expected.isEmpty() && folder == m_expected)
                return QStringLiteral("current");
            if (folder == m_folderBefore)
                return QStringLiteral("nothing");
        }
        const int added = count - m_tabsBefore;
        if (added >= 1 && added == opened.size() && active == m_activeBefore
            && folder == m_folderBefore) {
            bool all = true;
            for (int k = 1; k <= added; ++k)
                all = all && folderOfTab(active + k) == opened[added - k];
            if (all)
                return QStringLiteral("behind%1").arg(added);
        }
        if (added == 1 && active == m_activeBefore + 1 && folder == m_expected)
            return QStringLiteral("front");
        return QStringLiteral("other(tabs %1->%2 active %3->%4 folder %5)")
            .arg(m_tabsBefore).arg(count).arg(m_activeBefore).arg(active).arg(folder);
    }

    // --- The address typing script (task 018) --------------------------------------------
    // Each step asks the tool for real key input ("keys <step> <what>"), waits, and writes
    // "result <step> <outcome> ...". The left pane shows "another"; "target" and "third" are in
    // the journal.

    void runTyping()
    {
        m_caseSide = PaneSide::Left;
        m_state.navigateActiveTab(PaneSide::Left, core::FolderTarget{m_work + QStringLiteral("/another")});
        m_state.setActivePane(PaneSide::Left);
        m_journal.record(core::FolderTarget{m_work + QStringLiteral("/third")});
        m_journal.record(core::FolderTarget{m_work + QStringLiteral("/target")});
        QTimer::singleShot(800, this, [this] {
            // A real click in the (empty) list first: the window comes to the front and the
            // keyboard focus is in the list.
            QAbstractItemView *view = m_window.pane(PaneSide::Left)->currentView();
            const QPoint at = devicePoint(view, view->viewport()->mapToGlobal(
                                                    view->viewport()->rect().center()));
            log("plain", QStringLiteral("typing-focus %1 %2").arg(at.x()).arg(at.y()));
            // Step 1: Ctrl+L and a part of a recorded path: the list shows it.
            log("keys", QStringLiteral("typing-list ctrl-l"));
            log("keys", QStringLiteral("typing-list text targ"));
            QTimer::singleShot(1500, this, [this] {
                PaneWidget *pane = m_window.pane(PaneSide::Left);
                HistoryPopup *list = pane->typingList();
                const bool shown = list && list->isVisible();
                const QString first = shown && list->model()->rowCount() > 0
                                          ? list->model()->index(0).data().toString()
                                          : QString();
                const bool focusInField = QApplication::focusWidget() == pane->addressField();
                log("result", QStringLiteral("typing-list %1 first %2 focus %3")
                                  .arg(QLatin1String(shown ? "listed" : "not_listed"),
                                       first.isEmpty() ? QStringLiteral("-") : first,
                                       QLatin1String(focusInField ? "field" : "elsewhere")));
                // Step 2: ↓ and Enter go to the first row ("target") in the current tab.
                m_tabsBefore = static_cast<int>(m_state.tabs(PaneSide::Left).size());
                log("keys", QStringLiteral("typing-down-enter down"));
                log("keys", QStringLiteral("typing-down-enter enter"));
                QTimer::singleShot(1500, this, [this] {
                    const QString folder = core::activeFolderPath(m_state.pane(PaneSide::Left));
                    const bool same = static_cast<int>(m_state.tabs(PaneSide::Left).size()) == m_tabsBefore;
                    log("result", QStringLiteral("typing-down-enter %1 folder %2")
                                      .arg(QLatin1String(folder == m_work + QStringLiteral("/target") && same
                                                             ? "went"
                                                             : "not_went"),
                                           folder));
                    // Step 3: a typed existing path and Enter with no selected row (013).
                    const QString typed = QDir::toNativeSeparators(m_work + QStringLiteral("/third"));
                    log("keys", QStringLiteral("typing-typed-path ctrl-l"));
                    log("keys", QStringLiteral("typing-typed-path text ") + typed);
                    log("keys", QStringLiteral("typing-typed-path enter"));
                    // About 30 ms per typed character: the path takes a few seconds.
                    QTimer::singleShot(5000, this, [this] {
                        const QString folder = core::activeFolderPath(m_state.pane(PaneSide::Left));
                        PaneWidget *pane = m_window.pane(PaneSide::Left);
                        log("result", QStringLiteral("typing-typed-path %1 folder %2 list %3")
                                          .arg(QLatin1String(folder == m_work + QStringLiteral("/third")
                                                                 ? "went"
                                                                 : "not_went"),
                                               folder,
                                               QLatin1String(pane->typingList() ? "open" : "closed")));
                        log("done");
                        QTimer::singleShot(200, qApp, &QCoreApplication::quit);
                    });
                });
            });
        });
    }

    MainWindow &m_window;
    core::WindowLayoutState &m_state;
    core::HistoryJournal &m_journal;
    core::PaneList *m_lists[2];
    core::PaneTree *m_trees[2];
    QFile m_file;
    QString m_work;
    PaneSide m_caseSide = PaneSide::Left;
    QString m_lastPath;
    int m_navigations = 0;
    bool m_popups = false;
    QString m_closeBy; // "esc" or "outside": the mode keeps the popup open (DUO_CLICK_PROBE_POPUPS)
    bool m_allTabsCase = false;
    QStringList m_openedBehind; // folders opened behind in this case so far, oldest first
    QString m_expected;
    QString m_folderBefore;
    int m_tabsBefore = 0;
    int m_activeBefore = -1;
};

} // namespace

void installClickProbe(MainWindow &window, core::WindowLayoutState &state,
                       core::PaneList &leftList, core::PaneList &rightList,
                       core::PaneTree &leftTree, core::PaneTree &rightTree,
                       core::HistoryJournal &journal)
{
    const QString path = qEnvironmentVariable("DUO_CLICK_PROBE");
    if (path.isEmpty())
        return;
    new ClickProbe(window, state, leftList, rightList, leftTree, rightTree, journal, path,
                   QDir::cleanPath(qEnvironmentVariable("DUO_CLICK_PROBE_FOLDER")));
}

} // namespace duo::app
