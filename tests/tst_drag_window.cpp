// Task 031: files dragged in the real window, both views, without a screen (Qt's "offscreen" platform,
// where a drag ends at once: the events of a drag over the lists are sent by the test).

#include <QAbstractItemView>
#include <QApplication>
#include <QDir>
#include <QDrag>
#include <QDropEvent>
#include <QFile>
#include <QPixmap>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <memory>
#include <optional>

#include "drop_hint.h"
#include "duo/core/actions/file_actions.h"
#include "duo/core/actions/file_clipboard.h"
#include "duo/core/actions/file_drag.h"
#include "duo/core/actions/file_opener.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/history/history_store.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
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

Workspace workspaceWith(const QString &left, const QString &right, ViewMode mode)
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
// "photos", file 9.txt).
struct Duo
{
    explicit Duo(ViewMode mode)
        : root(make(dir))
        , state(workspaceWith(root + QStringLiteral("/left"), root + QStringLiteral("/right"), mode))
        , registry(FolderSourceRegistry::withBuiltInProviders())
        , leftList(state, PaneSide::Left, settings, registry)
        , rightList(state, PaneSide::Right, settings, registry)
        , leftTree(state, PaneSide::Left, settings, registry)
        , rightTree(state, PaneSide::Right, settings, registry)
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
