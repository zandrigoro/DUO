// Tasks 031 and 032: files dragged in the real window, both views, without a screen (Qt's "offscreen"
// platform, where a drag ends at once: the events of a drag over the window are sent by the test).

#include <QAbstractItemView>
#include <QApplication>
#include <QDir>
#include <QDrag>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QLabel>
#include <QScrollBar>
#include <QToolButton>
#include <QFile>
#include <QPixmap>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <initializer_list>
#include <memory>
#include <optional>

#include "address_field.h"
#include "drop_hint.h"
#include "drop_target.h"
#include "folder_tree_view.h"
#include "segment_bar.h"
#include "tab_bar.h"
#include "navigation_button.h"
#include "refresh_button.h"
#include "status_message.h"
#include "tree_button.h"
#include "view_mode_button.h"
#include "duo/core/actions/file_actions.h"
#include "duo/core/actions/file_clipboard.h"
#include "duo/core/actions/file_drag.h"
#include "duo/core/actions/file_opener.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/history/history_store.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/model/target.h"
#include "duo/core/tree/folder_tree_roots.h"
#include "duo/core/transfers/transfer_queue.h"
#include "duo/core/tree/pane_tree.h"
#include "file_action_texts.h"
#include "file_list_view.h"
#include "icon_list_view.h"
#include "main_window.h"
#include "pane_widget.h"
#include "qt_clipboard.h"
#include "rename_editor.h"
#include "test_support.h"

using namespace duo::core;
using namespace duo::app;

namespace {

constexpr int kWaitMs = 20000;
// The keys of the system the test runs on (see wishOf() in pane_drop.cpp).
const Qt::KeyboardModifier kCopyKey = duo::tests::isMacOS() ? Qt::AltModifier : Qt::ControlModifier;
const Qt::KeyboardModifier kMoveKey = duo::tests::isMacOS() ? Qt::ControlModifier : Qt::ShiftModifier;

// The right pane gets a second tab that shows no folder when `noFolderTab`.
Workspace workspaceWith(const QString &left, const QString &right, ViewMode mode, bool noFolderTab = false)
{
    const auto pane = [mode](const QString &path) {
        Tab tab(FolderTarget{path});
        ViewState view = tab.view();
        view.mode = mode;
        tab.setView(view);
        TabSet set;
        set.tabs.push_back(tab);
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane(left);
    workspace.right = pane(right);
    if (noFolderTab)
        workspace.right.tabSets.front().tabs.push_back(Tab(SearchTarget{}));
    return workspace;
}

class NoLauncher : public platform::DefaultAppLauncher
{
public:
    platform::OpenResult openPath(const QString &) override { return {}; }
};

// "usb" in a path is another disk.
class TwoDisks : public platform::LocalTransferFileSystem
{
public:
    QString volumeId(const QString &path) override
    {
        return path.contains(QLatin1String("usb")) ? QStringLiteral("usb") : QStringLiteral("disk");
    }
};

// DUO as main() puts it together: "left" (folders "inner", "usb", files 1 to 4) and "right" (folder
// "photos", file 9.txt). The folder tree has one root: the folder of both (task 032).
struct Duo
{
    explicit Duo(ViewMode mode, bool noFolderTab = false)
        : root(make(dir))
        , state(workspaceWith(root + QStringLiteral("/left"), root + QStringLiteral("/right"), mode, noFolderTab))
        , registry(FolderSourceRegistry::withBuiltInProviders())
        , leftList(state, PaneSide::Left, settings, registry)
        , rightList(state, PaneSide::Right, settings, registry)
        , leftTree(state, PaneSide::Left, settings, registry, roots(root))
        , rightTree(state, PaneSide::Right, settings, registry, roots(root))
        , history(journal, dir.filePath(QStringLiteral("history.json")), false)
        , window(state, settings, leftList, rightList, leftTree, rightTree, history, queue, actions, clipboard,
                 opener, drag)
    {
        actions.addPane(&leftList, &leftTree);
        actions.addPane(&rightList, &rightTree);
        window.resize(1400, 800);
        window.show();
    }
    static QString make(const QTemporaryDir &dir)
    {
        const QString root = QFileInfo(dir.path()).canonicalFilePath();
        for (const char *folder : {"left/inner", "left/usb", "right/photos"})
            QDir(root).mkpath(QLatin1String(folder));
        for (const char *name : {"left/1.txt", "left/2.txt", "left/3.txt", "left/4.txt", "right/9.txt"}) {
            QFile file(QDir(root).filePath(QLatin1String(name)));
            if (!file.open(QIODevice::WriteOnly) || file.write("duo") != 3)
                qWarning("cannot write %s", name);
        }
        return root;
    }

    static PaneTree::RootsFunction roots(const QString &root)
    {
        return [root] { return QList<TreeRoot>{TreeRoot{TreeRootKind::Volume, root, QStringLiteral("T")}}; };
    }
    QString path(const char *name) const { return root + QLatin1Char('/') + QLatin1String(name); }
    // `count` folders in the folder `name` (made with it).
    void makeFolders(const char *name, int count) const
    {
        for (int i = 0; i < count; ++i)
            QDir(path(name)).mkpath(QStringLiteral("f%1").arg(i, 3, 10, QLatin1Char('0')));
    }

    // A drag over any widget of the window, as Qt sends it.
    bool enterOn(QWidget *widget, const QPoint &point)
    {
        QDragEnterEvent event(QPointF(point), kOffered, data.get(), Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(widget, &event);
        return event.isAccepted();
    }
    Qt::DropAction moveOn(QWidget *widget, const QPoint &point, Qt::KeyboardModifiers keys = {})
    {
        QDragMoveEvent event(QPointF(point), kOffered, data.get(), Qt::LeftButton, keys);
        QCoreApplication::sendEvent(widget, &event);
        return event.isAccepted() ? event.dropAction() : Qt::IgnoreAction;
    }
    void leaveOn(QWidget *widget)
    {
        QDragLeaveEvent event;
        QCoreApplication::sendEvent(widget, &event);
    }
    Qt::DropAction dropOn(QWidget *widget, const QPoint &point, Qt::KeyboardModifiers keys = {})
    {
        QDropEvent event(QPointF(point), kOffered, data.get(), Qt::NoButton, keys);
        QCoreApplication::sendEvent(widget, &event);
        return event.isAccepted() ? event.dropAction() : Qt::IgnoreAction;
    }

    // The folder tree of a pane, shown, with the node of `path` in it.
    FolderTreeView *showTree(PaneSide side, const QString &path)
    {
        PaneTree &tree = side == PaneSide::Left ? leftTree : rightTree;
        tree.setVisible(true);
        tree.model()->expandPath(QFileInfo(path).path());
        FolderTreeView *view = window.pane(side)->treeView();
        if (!QTest::qWaitFor([&] { return tree.model()->indexForPath(path).isValid() && view->isVisible(); },
                             kWaitMs))
            return nullptr;
        QCoreApplication::processEvents();
        return view;
    }
    QModelIndex node(PaneSide side, const QString &path)
    {
        return (side == PaneSide::Left ? leftTree : rightTree).model()->indexForPath(path);
    }
    QPoint nodeAt(PaneSide side, const QString &path)
    {
        return window.pane(side)->treeView()->visualRect(node(side, path)).center();
    }

    bool ready()
    {
        return QTest::qWaitFor([this] { return leftList.model()->rowCount() == 6 && rightList.model()->rowCount() == 2; },
                               kWaitMs);
    }
    bool finished() const { return !queue.hasActiveTasks(); }
    bool has(const char *path) const { return QFile::exists(root + QLatin1Char('/') + QLatin1String(path)); }
    PaneList &list(PaneSide side) { return side == PaneSide::Left ? leftList : rightList; }
    QAbstractItemView *view(PaneSide side) const { return window.pane(side)->currentView(); }
    int row(PaneSide side, const char *name)
    {
        for (int row = 0; row < list(side).model()->rowCount(); ++row) {
            if (list(side).model()->itemAt(row).name == QLatin1String(name))
                return row;
        }
        return -1;
    }
    // The middle of an item, or an empty place below them all (nullptr).
    QPoint at(PaneSide side, const char *name)
    {
        const QAbstractItemView *shown = view(side);
        if (!name)
            return {shown->viewport()->width() / 2, shown->viewport()->height() - 5};
        return shown->visualRect(list(side).model()->index(row(side, name), 0)).center();
    }
    int dropRow(PaneSide side) const
    {
        const PaneWidget *pane = window.pane(side);
        return pane->currentView() == pane->iconView() ? pane->iconView()->dropRow() : pane->listView()->dropRow();
    }
    QString hint() const
    {
        const auto *hint = window.findChild<DropHint *>();
        return hint && hint->isVisible() ? hint->text() : QString();
    }

    // A drag over the window, as Qt sends it.
    void take(const QList<const char *> &names)
    {
        QList<QUrl> urls;
        for (const char *name : names)
            urls << QUrl::fromLocalFile(root + QLatin1Char('/') + QLatin1String(name));
        data = std::make_unique<QMimeData>();
        data->setUrls(urls);
    }
    bool enter(PaneSide side)
    {
        QDragEnterEvent event(QPointF(at(side, nullptr)), kOffered, data.get(), Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(view(side)->viewport(), &event);
        return event.isAccepted();
    }
    Qt::DropAction move(PaneSide side, const char *name, Qt::KeyboardModifiers keys = {})
    {
        QDragMoveEvent event(QPointF(at(side, name)), kOffered, data.get(), Qt::LeftButton, keys);
        QCoreApplication::sendEvent(view(side)->viewport(), &event);
        return event.isAccepted() ? event.dropAction() : Qt::IgnoreAction;
    }
    void leave(PaneSide side)
    {
        QDragLeaveEvent event;
        QCoreApplication::sendEvent(view(side)->viewport(), &event);
    }
    Qt::DropAction drop(PaneSide side, const char *name, Qt::KeyboardModifiers keys = {})
    {
        QDropEvent event(at(side, name), kOffered, data.get(), Qt::NoButton, keys);
        QCoreApplication::sendEvent(view(side)->viewport(), &event);
        return event.isAccepted() ? event.dropAction() : Qt::IgnoreAction;
    }
    // The mouse on an item of the left pane.
    void mouse(QEvent::Type type, const QPoint &point, Qt::KeyboardModifiers keys = {})
    {
        const bool down = type != QEvent::MouseButtonRelease;
        QWidget *viewport = view(PaneSide::Left)->viewport();
        QMouseEvent event(type, point, viewport->mapToGlobal(point),
                          type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          down ? Qt::LeftButton : Qt::NoButton, keys);
        event.setTimestamp(time += 1000); // two presses at one time are a double-click (013-fix-1)
        QCoreApplication::sendEvent(viewport, &event);
    }
    QStringList selected() { return window.pane(PaneSide::Left)->selectedNames(); }

    static constexpr Qt::DropActions kOffered = Qt::DropActions(Qt::CopyAction) | Qt::MoveAction;

    QTemporaryDir dir;
    QString root;
    WindowLayoutState state;
    ListSettings settings;
    FolderSourceRegistry registry;
    PaneList leftList;
    PaneList rightList;
    PaneTree leftTree;
    PaneTree rightTree;
    HistoryJournal journal;
    HistoryStore history;
    std::shared_ptr<TwoDisks> fs = std::make_shared<TwoDisks>();
    TransferQueue queue{fs};
    FileActions actions{fs, queue, state};
    QtClipboard systemClipboard;
    FileClipboard clipboard{systemClipboard, queue};
    FileOpener opener{std::make_shared<NoLauncher>()};
    FileDrag drag{fs, queue};
    std::unique_ptr<QMimeData> data;
    quint64 time = 0;
    MainWindow window;
};

constexpr auto L = PaneSide::Left;
constexpr auto R = PaneSide::Right;

} // namespace

#define SHOW(d)                                                                                    \
    QFETCH(ViewMode, mode);                                                                        \
    Duo d(mode);                                                                                   \
    QVERIFY(d.ready());                                                                            \
    QCoreApplication::processEvents()

class TestDragWindow : public QObject
{
    Q_OBJECT

private:
    static void bothViews()
    {
        QTest::addColumn<ViewMode>("mode");
        QTest::newRow("table") << ViewMode::Table;
        QTest::newRow("icons") << ViewMode::Icons;
    }

private slots:
    // --- The start

    void startsAfterTheDistance_data() { bothViews(); }
    void startsAfterTheDistance()
    {
        SHOW(d);
        QStringList dragged;
        int started = 0;
        const auto note = [&](int) {
            ++started;
            dragged = d.selected();
        };
        d.window.pane(L)->listView()->onDrag = note;
        d.window.pane(L)->iconView()->onDrag = note;
        const int far = QApplication::startDragDistance();

        // A click that shakes a little is a click.
        const QPoint one = d.at(L, "1.txt");
        d.mouse(QEvent::MouseButtonPress, one);
        d.mouse(QEvent::MouseMove, one + QPoint(far - 1, 0));
        d.mouse(QEvent::MouseButtonRelease, one + QPoint(far - 1, 0));
        QCOMPARE(started, 0);
        QCOMPARE(d.selected(), QStringList{QStringLiteral("1.txt")});

        // An item that is not selected: it alone, once for a press.
        const QPoint two = d.at(L, "2.txt");
        d.mouse(QEvent::MouseButtonPress, two);
        d.mouse(QEvent::MouseMove, two + QPoint(far, 0));
        d.mouse(QEvent::MouseMove, two + QPoint(far + 20, 0));
        d.mouse(QEvent::MouseButtonRelease, two + QPoint(far + 20, 0));
        QCOMPARE(started, 1);
        QCOMPARE(dragged, QStringList{QStringLiteral("2.txt")});

        // One of several selected: all of them, also with Ctrl held; the selection stays.
        const QStringList both{QStringLiteral("1.txt"), QStringLiteral("3.txt")};
        for (const Qt::KeyboardModifiers keys : {Qt::KeyboardModifiers(), Qt::KeyboardModifiers(Qt::ControlModifier)}) {
            d.leftList.model()->selectNames(both, Qt::CaseSensitive);
            d.mouse(QEvent::MouseButtonPress, one, keys);
            d.mouse(QEvent::MouseMove, one + QPoint(0, far), keys);
            d.mouse(QEvent::MouseButtonRelease, one + QPoint(0, far), keys);
            QCOMPARE(dragged, both);
            QCOMPARE(d.selected(), both);
        }
        QCOMPARE(started, 3);

        // Without a drag the release is the click: only this one; with Ctrl all but this one.
        d.mouse(QEvent::MouseButtonPress, one, Qt::ControlModifier);
        QCOMPARE(d.selected(), both);
        d.mouse(QEvent::MouseButtonRelease, one, Qt::ControlModifier);
        QCOMPARE(d.selected(), QStringList{QStringLiteral("3.txt")});
        d.leftList.model()->selectNames(both, Qt::CaseSensitive);
        d.mouse(QEvent::MouseButtonPress, one);
        d.mouse(QEvent::MouseButtonRelease, one);
        QCOMPARE(d.selected(), QStringList{QStringLiteral("1.txt")});

        // From an empty place: the rubber band.
        const QPoint empty = d.at(L, nullptr);
        d.mouse(QEvent::MouseButtonPress, empty);
        d.mouse(QEvent::MouseMove, d.at(L, "1.txt"));
        QVERIFY(d.leftList.model()->selection().items > 0);
        d.mouse(QEvent::MouseButtonRelease, d.at(L, "1.txt"));
        QCOMPARE(started, 3);
    }

    void doubleClickOpens_data() { bothViews(); }
    void doubleClickOpens()
    {
        SHOW(d);
        const QPoint inner = d.at(L, "inner");
        QTest::mouseClick(d.view(L)->viewport(), Qt::LeftButton, {}, inner);
        QTest::mouseDClick(d.view(L)->viewport(), Qt::LeftButton, {}, inner);
        QTRY_COMPARE_WITH_TIMEOUT(d.leftList.folderPath(), d.root + QStringLiteral("/left/inner"), kWaitMs);
    }

    // What goes to the other program, and no rename after a drag that ends where it began.
    void realStart_data() { bothViews(); }
    void realStart()
    {
        SHOW(d);
        d.leftList.model()->selectNames({QStringLiteral("1.txt"), QStringLiteral("2.txt")}, Qt::CaseSensitive);
        const QPoint one = d.at(L, "1.txt");
        d.mouse(QEvent::MouseButtonPress, one);
        d.mouse(QEvent::MouseMove, one + QPoint(0, QApplication::startDragDistance()));
        const auto *drag = d.window.pane(L)->findChild<QDrag *>();
        QVERIFY(drag);
        QCOMPARE(drag->mimeData()->urls(), (QList<QUrl>{QUrl::fromLocalFile(d.root + QStringLiteral("/left/1.txt")),
                                                        QUrl::fromLocalFile(d.root + QStringLiteral("/left/2.txt"))}));
        // No "Preferred DropEffect": Explorer would copy where the drag moves.
        QVERIFY(!drag->mimeData()->formats().join(QLatin1Char(' ')).contains(QLatin1String("Preferred DropEffect")));
        QVERIFY(!drag->pixmap().isNull());
        QCOMPARE(drag->supportedActions(), Duo::kOffered);
        d.mouse(QEvent::MouseButtonRelease, one);
        QTest::qWait(QApplication::doubleClickInterval() + 100);
        QVERIFY(!d.window.pane(L)->renameEditor());
        QVERIFY(d.queue.tasks().isEmpty());
    }

    // --- The drop

    void ontoFolder_data() { bothViews(); }
    void ontoFolder()
    {
        SHOW(d);
        d.take({"left/1.txt"});
        QVERIFY(d.enter(R));
        QCOMPARE(d.move(R, "photos"), Qt::MoveAction);
        QCOMPARE(d.dropRow(R), d.row(R, "photos"));
        QCOMPARE(d.hint(), FileActionTexts::dropHint(DropEffect::Move, QStringLiteral("photos")));
        // The keys during the drag.
        QCOMPARE(d.move(R, "photos", kCopyKey), Qt::CopyAction);
        QCOMPARE(d.hint(), FileActionTexts::dropHint(DropEffect::Copy, QStringLiteral("photos")));
        QCOMPARE(d.move(R, "photos"), Qt::MoveAction);
        // "TargetMove": the other program must not delete the files.
        QCOMPARE(d.drop(R, "photos"), Qt::TargetMoveAction);
        QCOMPARE(d.dropRow(R), -1);
        QTRY_VERIFY_WITH_TIMEOUT(d.finished(), kWaitMs);
        QVERIFY(d.has("right/photos/1.txt") && !d.has("left/1.txt"));
        QTRY_COMPARE_WITH_TIMEOUT(d.hint(), QString(), kWaitMs);

        // Ctrl+Z.
        QTRY_VERIFY_WITH_TIMEOUT(d.actions.history().next(false), kWaitMs);
        d.window.runHistoryAction(HistoryAction::Undo);
        QTRY_VERIFY_WITH_TIMEOUT(d.has("left/1.txt") && !d.has("right/photos/1.txt"), kWaitMs);
    }

    void ontoThePane_data() { bothViews(); }
    void ontoThePane()
    {
        SHOW(d);
        // An empty place and a file are the folder of the pane: nothing is highlighted.
        d.take({"left/1.txt"});
        QVERIFY(d.enter(R));
        for (const char *place : {static_cast<const char *>(nullptr), "9.txt"}) {
            QCOMPARE(d.move(R, place), Qt::MoveAction);
            QCOMPARE(d.dropRow(R), -1);
            QCOMPARE(d.hint(), FileActionTexts::dropHint(DropEffect::Move, {}));
        }
        QCOMPARE(d.drop(R, nullptr, kCopyKey), Qt::CopyAction);
        QTRY_VERIFY_WITH_TIMEOUT(d.finished(), kWaitMs);
        QVERIFY(d.has("right/1.txt") && d.has("left/1.txt"));
        // Into a folder of the same pane, on another disk: a copy, or a move with Shift.
        d.take({"left/2.txt"});
        QVERIFY(d.enter(L));
        QCOMPARE(d.move(L, "usb"), Qt::CopyAction);
        QCOMPARE(d.move(L, "usb", kMoveKey), Qt::MoveAction);
        QCOMPARE(d.drop(L, "usb"), Qt::CopyAction);
        QTRY_VERIFY_WITH_TIMEOUT(d.finished(), kWaitMs);
        QVERIFY(d.has("left/usb/2.txt") && d.has("left/2.txt"));
    }

    void refused_data() { bothViews(); }
    void refused()
    {
        SHOW(d);
        d.take({"left/inner", "left/1.txt"});
        QVERIFY(d.enter(L));
        QCOMPARE(d.move(L, "usb"), Qt::CopyAction);
        QCOMPARE(d.dropRow(L), d.row(L, "usb"));
        for (const char *place : {static_cast<const char *>(nullptr), "inner", "1.txt", "2.txt"}) {
            QCOMPARE(d.move(L, place), Qt::IgnoreAction);
            QCOMPARE(d.dropRow(L), -1);
            QCOMPARE(d.hint(), QString());
        }
        QCOMPARE(d.move(L, "inner", kCopyKey), Qt::IgnoreAction); // onto itself
        QCOMPARE(d.move(L, "1.txt", kCopyKey), Qt::IgnoreAction);
        QCOMPARE(d.drop(L, "inner"), Qt::IgnoreAction);
        QVERIFY(d.queue.tasks().isEmpty());

        d.data = std::make_unique<QMimeData>();
        d.data->setText(QStringLiteral("text"));
        QVERIFY(!d.enter(R));
    }

    // Esc: the system ends the drag, and Qt sends a leave.
    void escape_data() { bothViews(); }
    void escape()
    {
        SHOW(d);
        d.take({"left/1.txt"});
        QVERIFY(d.enter(R));
        QCOMPARE(d.move(R, "photos"), Qt::MoveAction);
        const QImage marked = d.view(R)->viewport()->grab().toImage();
        d.leave(R);
        QCOMPARE(d.dropRow(R), -1);
        QCOMPARE(d.hint(), QString());
        QVERIFY(d.view(R)->viewport()->grab().toImage() != marked); // the highlight was seen
        QCOMPARE(d.drag.effectAt(d.root + QStringLiteral("/right"), {}), DropEffect::None);
        QVERIFY(d.queue.tasks().isEmpty());
        QVERIFY(d.has("left/1.txt"));
    }

    // --- Task 032: tabs, the folder tree, the address segments, scrolling near the edges

    // Held over a tab, it becomes the active one after about a second, not before; then a drop into
    // a folder of its list. A drop right on a tab puts the files into its folder.
    void tabs()
    {
        Duo d(ViewMode::Table);
        QVERIFY(d.ready());
        QDir(d.path("right/photos")).mkpath(QStringLiteral("sub"));
        PaneWidget *pane = d.window.pane(R);
        QVERIFY(pane->navigator().openFolderInNewTab(d.path("right/photos"), false));
        TabBar *tabs = pane->tabBar();
        QTRY_COMPARE_WITH_TIMEOUT(tabs->count(), 2, kWaitMs);
        QCoreApplication::processEvents();
        QCOMPARE(d.state.activeTabIndex(R), 0);

        d.take({"left/1.txt"});
        const QPoint second = tabs->tabRect(1).center();
        QVERIFY(d.enterOn(tabs, second));
        QElapsedTimer held;
        held.start();
        QCOMPARE(d.moveOn(tabs, second), Qt::MoveAction);
        QCOMPARE(tabs->dropTab(), 1);
        QCOMPARE(d.hint(), FileActionTexts::dropHint(DropEffect::Move, QStringLiteral("photos")));
        QTest::qWait(DropTarget::kSpringMs / 2);
        QCOMPARE(d.moveOn(tabs, second + QPoint(3, 0)), Qt::MoveAction); // a small move: the same tab
        QCOMPARE(d.state.activeTabIndex(R), 0);
        QTRY_COMPARE_WITH_TIMEOUT(d.state.activeTabIndex(R), 1, kWaitMs);
        QVERIFY(held.elapsed() >= DropTarget::kSpringMs - 50);
        d.leaveOn(tabs);
        QCOMPARE(tabs->dropTab(), -1);
        QCOMPARE(d.hint(), QString());

        // Its list shows "photos" now: into "sub".
        QTRY_COMPARE_WITH_TIMEOUT(d.rightList.folderPath(), d.path("right/photos"), kWaitMs);
        QTRY_VERIFY_WITH_TIMEOUT(d.row(R, "sub") >= 0, kWaitMs);
        QVERIFY(d.enter(R));
        QCOMPARE(d.move(R, "sub"), Qt::MoveAction);
        QCOMPARE(d.drop(R, "sub"), Qt::TargetMoveAction);
        QTRY_VERIFY_WITH_TIMEOUT(d.finished() && d.has("right/photos/sub/1.txt"), kWaitMs);
        QVERIFY(!d.has("left/1.txt"));

        // Right on the first tab, without waiting: into its folder; it does not become active.
        d.take({"left/2.txt"});
        const QPoint first = tabs->tabRect(0).center();
        QVERIFY(d.enterOn(tabs, first));
        QCOMPARE(d.moveOn(tabs, first, kCopyKey), Qt::CopyAction);
        QCOMPARE(tabs->dropTab(), 0);
        QCOMPARE(d.dropOn(tabs, first, kCopyKey), Qt::CopyAction);
        QCOMPARE(tabs->dropTab(), -1);
        QTRY_VERIFY_WITH_TIMEOUT(d.finished() && d.has("right/2.txt"), kWaitMs);
        QVERIFY(d.has("left/2.txt"));
        QTest::qWait(DropTarget::kSpringMs + 200);
        QCOMPARE(d.state.activeTabIndex(R), 1);
    }

    // A node is highlighted, a closed one opens after about a second, a drop goes into its folder.
    void ontoTree()
    {
        Duo d(ViewMode::Table);
        QVERIFY(d.ready());
        const QString right = d.path("right");
        FolderTreeView *tree = d.showTree(R, right);
        QVERIFY(tree);
        QVERIFY(!d.rightTree.model()->isExpanded(d.node(R, right)));

        d.take({"left/1.txt"});
        QVERIFY(d.enterOn(tree->viewport(), d.nodeAt(R, right)));
        QCOMPARE(d.moveOn(tree->viewport(), d.nodeAt(R, right)), Qt::MoveAction);
        QCOMPARE(tree->dropPath(), right);
        QCOMPARE(d.hint(), FileActionTexts::dropHint(DropEffect::Move, QStringLiteral("right")));
        // The folder the files are in refuses a move: no highlight, no hint.
        QCOMPARE(d.moveOn(tree->viewport(), d.nodeAt(R, d.path("left"))), Qt::IgnoreAction);
        QCOMPARE(tree->dropPath(), QString());
        QCOMPARE(d.hint(), QString());
        QCOMPARE(d.moveOn(tree->viewport(), d.nodeAt(R, d.path("left")), kCopyKey), Qt::CopyAction);

        // Held over "right": it opens after the time, not before.
        QCOMPARE(d.moveOn(tree->viewport(), d.nodeAt(R, right)), Qt::MoveAction);
        QTest::qWait(DropTarget::kSpringMs / 2);
        QVERIFY(!d.rightTree.model()->isExpanded(d.node(R, right)));
        QTRY_VERIFY_WITH_TIMEOUT(d.rightTree.model()->isExpanded(d.node(R, right)), kWaitMs);
        const QString photos = d.path("right/photos");
        QTRY_VERIFY_WITH_TIMEOUT(d.node(R, photos).isValid(), kWaitMs);
        QCoreApplication::processEvents();

        // Empty space below the nodes: nothing.
        QCOMPARE(d.moveOn(tree->viewport(), QPoint(5, tree->viewport()->height() - 3)), Qt::IgnoreAction);
        QCOMPARE(d.moveOn(tree->viewport(), d.nodeAt(R, photos)), Qt::MoveAction);
        QCOMPARE(tree->dropPath(), photos);
        QCOMPARE(d.dropOn(tree->viewport(), d.nodeAt(R, photos)), Qt::TargetMoveAction);
        QCOMPARE(tree->dropPath(), QString());
        QTRY_VERIFY_WITH_TIMEOUT(d.finished() && d.has("right/photos/1.txt"), kWaitMs);
        QVERIFY(!d.has("left/1.txt"));
        // The shown folder did not change.
        QCOMPARE(d.rightList.folderPath(), right);
    }

    // A folder dragged out of the tree; a click still opens, the arrow still opens and closes.
    void outOfTree()
    {
        Duo d(ViewMode::Table);
        QVERIFY(d.ready());
        const QString inner = d.path("left/inner");
        FolderTreeView *tree = d.showTree(L, inner);
        QVERIFY(tree);
        QWidget *viewport = tree->viewport();
        PaneWidget *pane = d.window.pane(L);
        const int far = QApplication::startDragDistance();
        const auto press = [&](QEvent::Type type, const QPoint &point) {
            const bool down = type != QEvent::MouseButtonRelease;
            QMouseEvent event(type, point, viewport->mapToGlobal(point),
                              type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              down ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            event.setTimestamp(d.time += 1000);
            QCoreApplication::sendEvent(viewport, &event);
        };

        // The root of the tree (a disk) is not dragged.
        const QPoint top = d.nodeAt(L, d.root);
        press(QEvent::MouseButtonPress, top);
        press(QEvent::MouseMove, top + QPoint(0, far + 2));
        press(QEvent::MouseButtonRelease, top + QPoint(0, far + 2));
        QVERIFY(!pane->findChild<QDrag *>());

        // A small shake is a click: the folder opens.
        const QPoint at = d.nodeAt(L, inner);
        press(QEvent::MouseButtonPress, at);
        press(QEvent::MouseMove, at + QPoint(far - 1, 0));
        press(QEvent::MouseButtonRelease, at + QPoint(far - 1, 0));
        QTRY_COMPARE_WITH_TIMEOUT(d.leftList.folderPath(), inner, kWaitMs);
        d.window.pane(L)->navigator().openFolder(d.path("left"));
        QTRY_COMPARE_WITH_TIMEOUT(d.leftList.folderPath(), d.path("left"), kWaitMs);
        QTest::qWait(QApplication::doubleClickInterval() + 100);
        QCoreApplication::processEvents();

        // A drag: the folder in the data; its release opens nothing.
        const QPoint from = d.nodeAt(L, inner);
        press(QEvent::MouseButtonPress, from);
        press(QEvent::MouseMove, from + QPoint(far, 0));
        const auto *drag = pane->findChild<QDrag *>();
        QVERIFY(drag);
        QCOMPARE(drag->mimeData()->urls(), QList<QUrl>{QUrl::fromLocalFile(inner)});
        QVERIFY(!drag->mimeData()->formats().join(QLatin1Char(' ')).contains(QLatin1String("Preferred DropEffect")));
        QCOMPARE(drag->supportedActions(), Duo::kOffered);
        press(QEvent::MouseMove, from + QPoint(far + 30, 0));
        press(QEvent::MouseButtonRelease, from + QPoint(far + 30, 0));
        QTest::qWait(300);
        QCOMPARE(d.leftList.folderPath(), d.path("left"));

        // The arrow of "left" closes and opens the node.
        const QModelIndex left = d.node(L, d.path("left"));
        QVERIFY(d.leftTree.model()->isExpanded(left));
        const QRect name = tree->visualRect(left);
        const QPoint arrow(name.left() - tree->indentation() / 2, name.center().y());
        press(QEvent::MouseButtonPress, arrow);
        press(QEvent::MouseButtonRelease, arrow);
        QTRY_VERIFY_WITH_TIMEOUT(!d.leftTree.model()->isExpanded(d.node(L, d.path("left"))), kWaitMs);
        press(QEvent::MouseButtonPress, arrow);
        press(QEvent::MouseButtonRelease, arrow);
        QTRY_VERIFY_WITH_TIMEOUT(d.leftTree.model()->isExpanded(d.node(L, d.path("left"))), kWaitMs);
        QCOMPARE(d.leftList.folderPath(), d.path("left"));
    }

    // A segment of the address: highlighted, a drop goes into its folder, its drop-down stays closed.
    void ontoSegment()
    {
        Duo d(ViewMode::Table);
        QVERIFY(d.ready());
        PaneWidget *pane = d.window.pane(R);
        SegmentBar *segments = pane->addressField()->segmentBar();
        QVERIFY(segments->isVisible());
        const int parent = segments->count() - 2; // the folder of "left" and "right"
        QVERIFY(parent >= segments->hiddenCount());
        const QPoint name = segments->nameRect(parent).center();
        const QPoint arrow = segments->arrowRect(parent).center();

        d.take({"left/1.txt"});
        QVERIFY(d.enterOn(segments, name));
        QCOMPARE(d.moveOn(segments, name), Qt::MoveAction);
        QCOMPARE(segments->dropSegment(), parent);
        QCOMPARE(d.hint(), FileActionTexts::dropHint(DropEffect::Move, QFileInfo(d.root).fileName()));
        QCOMPARE(d.moveOn(segments, arrow), Qt::MoveAction); // its arrow is a part of it
        // The empty part of the bar (when the path leaves one) and «: nothing.
        QList<QPoint> nothing{QPoint(segments->width() - 3, segments->height() / 2)};
        if (!segments->overflowRect().isEmpty())
            nothing << segments->overflowRect().center();
        for (const QPoint &point : std::as_const(nothing)) {
            if (segments->segmentAt(point) >= 0)
                continue;
            QCOMPARE(d.moveOn(segments, point), Qt::IgnoreAction);
            QCOMPARE(segments->dropSegment(), -1);
        }
        QCOMPARE(d.moveOn(segments, name), Qt::MoveAction);
        QTest::qWait(DropTarget::kSpringMs + 200);
        QVERIFY(!pane->folderPopup());
        QCOMPARE(segments->openArrow(), -1);
        QCOMPARE(d.dropOn(segments, name), Qt::TargetMoveAction);
        QCOMPARE(segments->dropSegment(), -1);
        QTRY_VERIFY_WITH_TIMEOUT(d.finished() && d.has("1.txt"), kWaitMs);
        QVERIFY(!d.has("left/1.txt"));
        QCOMPARE(d.rightList.folderPath(), d.path("right"));
    }

    // Near the upper and lower edges the list and the tree scroll by themselves.
    void scrollSpeed()
    {
        constexpr int kHeight = 400;
        QCOMPARE(DropTarget::scrollStepsAt(kHeight / 2, kHeight), 0);
        QCOMPARE(DropTarget::scrollStepsAt(DropTarget::kScrollEdge, kHeight), 0);
        QCOMPARE(DropTarget::scrollStepsAt(kHeight - DropTarget::kScrollEdge - 1, kHeight), 0);
        QCOMPARE(DropTarget::scrollStepsAt(DropTarget::kScrollEdge - 1, kHeight), -1);
        QCOMPARE(DropTarget::scrollStepsAt(0, kHeight), -4);
        QCOMPARE(DropTarget::scrollStepsAt(kHeight - DropTarget::kScrollEdge, kHeight), 1);
        QCOMPARE(DropTarget::scrollStepsAt(kHeight - 1, kHeight), 4);
        QCOMPARE(DropTarget::scrollStepsAt(kHeight + 20, kHeight), 4);
        int before = 0;
        for (int y = kHeight - DropTarget::kScrollEdge; y < kHeight; ++y) {
            QVERIFY(DropTarget::scrollStepsAt(y, kHeight) >= before);
            before = DropTarget::scrollStepsAt(y, kHeight);
        }
        // A low view keeps a middle that does not scroll.
        QCOMPARE(DropTarget::scrollStepsAt(20, 40), 0);
    }

    void autoScroll_data() { bothViews(); }
    void autoScroll()
    {
        SHOW(d);
        d.makeFolders("right/many", 200);
        d.window.pane(R)->openFolder(d.path("right/many"));
        QTRY_COMPARE_WITH_TIMEOUT(d.rightList.model()->rowCount(), 200, kWaitMs);
        QCoreApplication::processEvents();
        QWidget *viewport = d.view(R)->viewport();
        QScrollBar *bar = d.view(R)->verticalScrollBar();
        QCOMPARE(bar->value(), 0);
        QVERIFY(bar->maximum() > 0);

        d.take({"left/1.txt"});
        const QPoint bottom(viewport->width() / 2, viewport->height() - 2);
        QVERIFY(d.enterOn(viewport, bottom));
        QCOMPARE(d.moveOn(viewport, bottom), Qt::MoveAction);
        QTRY_VERIFY_WITH_TIMEOUT(bar->value() > 0, kWaitMs);
        // To the end; the folder highlighted is the one under the mouse there (or none, between tiles).
        QTRY_COMPARE_WITH_TIMEOUT(bar->value(), bar->maximum(), kWaitMs);
        QCOMPARE(d.dropRow(R), d.view(R)->indexAt(bottom).row());
        QVERIFY(d.dropRow(R) < 0 || d.dropRow(R) > 100);
        // In the middle it stops.
        const QPoint middle(viewport->width() / 2, viewport->height() / 2);
        d.moveOn(viewport, middle);
        const int stopped = bar->value();
        QTest::qWait(DropTarget::kScrollMs * 5);
        QCOMPARE(bar->value(), stopped);
        // Up at the upper edge.
        d.moveOn(viewport, QPoint(viewport->width() / 2, 1));
        QTRY_VERIFY_WITH_TIMEOUT(bar->value() < stopped, kWaitMs);
        d.leaveOn(viewport);
        const int left = bar->value();
        QTest::qWait(DropTarget::kScrollMs * 5);
        QCOMPARE(bar->value(), left);
        QVERIFY(d.queue.tasks().isEmpty());

        // The tree.
        d.makeFolders("left/many", 200);
        FolderTreeView *tree = d.showTree(L, d.path("left/many/f000"));
        QVERIFY(tree);
        QTRY_VERIFY_WITH_TIMEOUT(tree->verticalScrollBar()->maximum() > 0, kWaitMs);
        QScrollBar *treeBar = tree->verticalScrollBar();
        treeBar->setValue(0);
        QWidget *treeViewport = tree->viewport();
        const QPoint treeBottom(5, treeViewport->height() - 2);
        QVERIFY(d.enterOn(treeViewport, treeBottom));
        d.moveOn(treeViewport, treeBottom);
        QTRY_VERIFY_WITH_TIMEOUT(treeBar->value() > 0, kWaitMs);
        d.leaveOn(treeViewport);
    }

    // Where nothing can be dropped: the "no" cursor, nothing happens.
    void refusedPlaces()
    {
        Duo d(ViewMode::Table, true);
        QVERIFY(d.ready());
        PaneWidget *pane = d.window.pane(R);
        TabBar *tabs = pane->tabBar();
        QCOMPARE(tabs->count(), 2);
        d.take({"left/1.txt"});

        // The tab that shows no folder: refused, and it does not open.
        const QPoint noFolder = tabs->tabRect(1).center();
        QVERIFY(d.enterOn(tabs, noFolder));
        QCOMPARE(d.moveOn(tabs, noFolder), Qt::IgnoreAction);
        QCOMPARE(tabs->dropTab(), -1);
        QCOMPARE(d.hint(), QString());
        // The empty part of the row.
        QCOMPARE(d.moveOn(tabs, QPoint(tabs->width() - 3, tabs->height() / 2)), Qt::IgnoreAction);
        QCOMPARE(d.moveOn(tabs, noFolder), Qt::IgnoreAction);
        QTest::qWait(DropTarget::kSpringMs + 200);
        QCOMPARE(d.state.activeTabIndex(R), 0);
        QCOMPARE(d.dropOn(tabs, noFolder), Qt::IgnoreAction);

        // The window's tool bar and status bar, the buttons and the status bar of the pane: Qt passes
        // the drag up to the window, which takes none of files, so the "no" cursor shows.
        QLabel *actionBar = nullptr; // the tool bar of the window, for now its placeholder text
        for (QLabel *label : d.window.findChildren<QLabel *>()) {
            if (label->text().startsWith(QLatin1String("Action bar")))
                actionBar = label;
        }
        for (QWidget *place : std::initializer_list<QWidget *>{
                 actionBar, d.window.statusMessage(), pane->statusLabel(), pane->viewModeButton(),
                 pane->refreshButton(), pane->allTabsButton(), pane->historyButton(), pane->backButton(),
                 pane->upButton(), pane->treeButton()}) {
            QVERIFY(place);
            const QPoint middle = place->rect().center();
            QVERIFY2(!d.enterOn(place, middle), place->metaObject()->className());
            QCOMPARE(d.moveOn(place, middle), Qt::IgnoreAction);
            QCOMPARE(d.dropOn(place, middle), Qt::IgnoreAction);
        }
        QVERIFY(d.queue.tasks().isEmpty());
        QVERIFY(d.has("left/1.txt"));
    }
};

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // On Windows this platform looks for fonts in Qt's own folder, which has none.
    if (duo::tests::isWindows())
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR") + "/Fonts");
    QApplication app(argc, argv);
    TestDragWindow test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_drag_window.moc"
