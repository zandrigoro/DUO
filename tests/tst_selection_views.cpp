// Tasks 023 and 026: the mouse and the keys of the selection, and the look of cut items, in the two
// real views, the table and the icons, without a screen (Qt's "offscreen" platform).

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QStyleOptionViewItem>
#include <QTableView>
#include <QStringListModel>
#include <QRubberBand>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cstdlib>
#include <memory>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/transfers/transfer_queue.h"
#include "cell_pixmap_cache.h"
#include "file_list_view.h"
#include "icon_list_view.h"
#include "qt_clipboard.h"
#include "test_support.h"

using namespace duo::core;
using namespace duo::app;

namespace {

constexpr int kWaitMs = 20000;
constexpr int kFiles = 60;
constexpr auto kCtrl = Qt::ControlModifier;
constexpr auto kShift = Qt::ShiftModifier;

Workspace workspaceWith(const QString &path, ViewMode mode)
{
    const auto pane = [&] {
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
    workspace.left = pane();
    workspace.right = pane();
    return workspace;
}

// One pane's list with the view of `mode`, shown.
struct Shown
{
    Shown(const QString &folder, ViewMode mode)
        : state(workspaceWith(folder, mode))
        , registry(FolderSourceRegistry::withBuiltInProviders())
        , list(state, PaneSide::Left, settings, registry)
        , table(list)
        , icons(list)
    {
        for (QAbstractItemView *each : {static_cast<QAbstractItemView *>(&table),
                                        static_cast<QAbstractItemView *>(&icons)})
            each->resize(900, 500);
        view()->show();
    }

    QAbstractItemView *view()
    {
        if (list.viewMode() == ViewMode::Icons)
            return &icons;
        return &table;
    }
    bool ready() const { return list.status() == PaneList::Status::Ready; }
    QPoint centre(int row)
    {
        // Inside the name: in the table the middle of the first column.
        return view()->visualRect(list.model()->index(row, 0)).center();
    }
    void click(int row, Qt::KeyboardModifiers modifiers = {}, Qt::MouseButton button = Qt::LeftButton)
    {
        QTest::mouseClick(view()->viewport(), button, modifiers, centre(row));
    }
    void key(int key, Qt::KeyboardModifiers modifiers = {}) { QTest::keyClick(view(), Qt::Key(key), modifiers); }
    void move(const QPoint &to, Qt::MouseButtons buttons = Qt::LeftButton, Qt::KeyboardModifiers modifiers = {})
    {
        QMouseEvent event(QEvent::MouseMove, to, view()->viewport()->mapToGlobal(to), Qt::NoButton, buttons,
                          modifiers);
        QCoreApplication::sendEvent(view()->viewport(), &event);
    }

    // The selected rows, as Core has them: "1 2 5".
    QString rows() const
    {
        QStringList rows;
        for (int row = 0; row < list.model()->rowCount(); ++row) {
            if (list.model()->isRowSelected(row))
                rows << QString::number(row);
        }
        return rows.join(QLatin1Char(' '));
    }
    // What Qt's own selection of the view says: the copy for screen readers.
    QString copiedRows()
    {
        QStringList rows;
        for (int row = 0; row < list.model()->rowCount(); ++row) {
            if (view()->selectionModel()->isSelected(list.model()->index(row, 0)))
                rows << QString::number(row);
        }
        return rows.join(QLatin1Char(' '));
    }
    int current() { return view()->currentIndex().row(); }

    WindowLayoutState state;
    ListSettings settings;
    FolderSourceRegistry registry;
    PaneList list;
    FileListView table;
    IconListView icons;
};

QString range(int first, int last)
{
    QStringList rows;
    for (int row = first; row <= last; ++row)
        rows << QString::number(row);
    return rows.join(QLatin1Char(' '));
}

} // namespace

#define SHOW(shown)                                                                                \
    QFETCH(ViewMode, mode);                                                                        \
    Shown shown(m_dir.path(), mode);                                                               \
    QTRY_VERIFY_WITH_TIMEOUT(shown.ready(), kWaitMs);                                              \
    QCoreApplication::processEvents();                                                             \
    QCOMPARE(shown.list.model()->rowCount(), kFiles)

class TestSelectionViews : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    static void bothViews()
    {
        QTest::addColumn<ViewMode>("mode");
        QTest::newRow("table") << ViewMode::Table;
        QTest::newRow("icons") << ViewMode::Icons;
    }

private slots:
    void cachedCellHasNoTrailingLineAtFractionalScale()
    {
        QTableView view;
        QStringListModel model({QStringLiteral("file")});
        CellPixmapCache cache(view);
        QStyleOptionViewItem option;
        option.rect = QRect(0, 0, 17, 16); // 21.25 physical pixels wide at 125%
        const QColor background(35, 37, 39);
        QPalette palette = view.viewport()->palette();
        palette.setColor(view.viewport()->backgroundRole(), background);
        view.viewport()->setPalette(palette);
        QImage image(26, 20, QImage::Format_RGB32);
        image.setDevicePixelRatio(1.25);
        for (int pass = 0; pass < 2; ++pass) {
            image.fill(background);
            QPainter painter(&image);
            cache.paint(&painter, option, model.index(0), [](QPainter *) {});
            painter.end();
            for (int y = 0; y < image.height(); ++y)
                QCOMPARE(image.pixelColor(21, y), background);
        }
    }

    void initTestCase()
    {
        // Row 0 is a folder.
        QVERIFY(QDir(m_dir.path()).mkdir(QStringLiteral("folder")));
        for (int i = 1; i < kFiles; ++i) {
            QFile file(QDir(m_dir.path()).filePath(QStringLiteral("f%1.txt").arg(i)));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("12345") == 5);
        }
    }

    void clicks_data() { bothViews(); }
    void clicks()
    {
        SHOW(s);
        QCOMPARE(s.rows(), QString());
        QCOMPARE(s.current(), 0);
        s.click(2);
        QCOMPARE(s.rows(), QStringLiteral("2"));
        s.click(5);
        QCOMPARE(s.rows(), QStringLiteral("5"));
        QCOMPARE(s.current(), 5);
        s.click(0, kCtrl); // a folder too
        s.click(3, kCtrl);
        QCOMPARE(s.rows(), QStringLiteral("0 3 5"));
        QCOMPARE(s.copiedRows(), s.rows());
        s.click(5, kCtrl);
        QCOMPARE(s.rows(), QStringLiteral("0 3"));
        s.click(7, kShift);
        QCOMPARE(s.rows(), QStringLiteral("5 6 7"));
        s.click(4, kShift);
        QCOMPARE(s.rows(), QStringLiteral("4 5"));
        s.click(1, kCtrl);
        s.click(2, kCtrl | kShift);
        QCOMPARE(s.rows(), QStringLiteral("1 2 4 5"));
        QCOMPARE(s.copiedRows(), s.rows());
        QCOMPARE(s.current(), 2);
        // The right button: an item of the selection keeps it, another one is selected first.
        s.click(4, {}, Qt::RightButton);
        QCOMPARE(s.rows(), QStringLiteral("1 2 4 5"));
        s.click(7, {}, Qt::RightButton);
        QCOMPARE(s.rows(), QStringLiteral("7"));
    }

    // Only a plain double-click opens; with Ctrl it is two clicks.
    void doubleClicks_data() { bothViews(); }
    void doubleClicks()
    {
        SHOW(s);
        QSignalSpy opened(s.view(), &QAbstractItemView::doubleClicked);
        s.click(0); // QTest sends only the second press of a double-click
        QTest::mouseDClick(s.view()->viewport(), Qt::LeftButton, {}, s.centre(0));
        QCOMPARE(opened.count(), 1);
        QCOMPARE(s.rows(), QStringLiteral("0"));
        s.click(3);
        s.click(1, kCtrl);
        QCOMPARE(s.rows(), QStringLiteral("1 3"));
        QTest::mouseDClick(s.view()->viewport(), Qt::LeftButton, kCtrl, s.centre(1));
        // QTest leaves the button down; a selected item is taken off when it goes up (task 031).
        QTest::mouseRelease(s.view()->viewport(), Qt::LeftButton, kCtrl, s.centre(1));
        QCOMPARE(opened.count(), 1);
        QCOMPARE(s.rows(), QStringLiteral("3"));
    }

    void keys_data() { bothViews(); }
    void keys()
    {
        SHOW(s);
        // One step down is a row of the table, a line of tiles in the icons.
        int step = 1;
        if (mode == ViewMode::Icons) {
            while (s.centre(step).y() == s.centre(0).y())
                ++step;
            QVERIFY(step > 2 && 3 * step < kFiles);
        }
        s.key(Qt::Key_Down);
        QCOMPARE(s.rows(), QString::number(step));
        s.key(Qt::Key_Down, kShift);
        QCOMPARE(s.rows(), range(step, 2 * step));
        s.key(Qt::Key_Up, kShift);
        s.key(Qt::Key_Up, kShift);
        QCOMPARE(s.rows(), range(0, step));
        QCOMPARE(s.copiedRows(), s.rows());
        s.key(Qt::Key_Down, kCtrl);
        s.key(Qt::Key_Down, kCtrl);
        QCOMPARE(s.rows(), range(0, step));
        QCOMPARE(s.current(), 2 * step);
        QCOMPARE(s.list.model()->focusedRow(), 2 * step);
        s.key(Qt::Key_Up, kCtrl);
        QCOMPARE(s.current(), step);

        s.key(Qt::Key_End, kShift);
        QCOMPARE(s.rows(), range(step, kFiles - 1));
        s.key(Qt::Key_Home, kShift);
        QCOMPARE(s.rows(), range(0, step));
        s.key(Qt::Key_End);
        QCOMPARE(s.rows(), QString::number(kFiles - 1));
        s.key(Qt::Key_Home);
        QCOMPARE(s.rows(), QStringLiteral("0"));
        s.key(Qt::Key_PageDown, kShift);
        const int page = s.current();
        QVERIFY(page > step);
        QCOMPARE(s.rows(), range(0, page));
        s.key(Qt::Key_PageUp, kShift);
        QCOMPARE(s.rows(), range(0, s.current()));
        QVERIFY(s.current() < page);
        if (mode == ViewMode::Icons) {
            s.key(Qt::Key_Home);
            s.key(Qt::Key_Right, kShift);
            QCOMPARE(s.rows(), QStringLiteral("0 1"));
            s.key(Qt::Key_Left);
            QCOMPARE(s.rows(), QStringLiteral("0"));
        }
    }

    // PgDn goes page by page to the end, PgUp back, and Shift takes all the way.
    void pages_data() { bothViews(); }
    void pages()
    {
        SHOW(s);
        int presses = 0;
        for (int before = -1; s.current() != before; ++presses) {
            before = s.current();
            s.key(Qt::Key_PageDown, kShift);
            QVERIFY(s.view()->viewport()->rect().intersects(s.view()->visualRect(s.view()->currentIndex())));
        }
        // In the icons Qt stops at the first tile of the last line; End goes to the last tile.
        QCOMPARE(s.centre(s.current()).y(), s.centre(kFiles - 1).y());
        QCOMPARE(s.rows(), range(0, s.current()));
        QVERIFY2(presses > 2 && presses < 12, qPrintable(QString::number(presses)));
        for (int before = -1; s.current() != before;) {
            before = s.current();
            s.key(Qt::Key_PageUp);
        }
        QCOMPARE(s.current(), 0);
        QCOMPARE(s.rows(), QStringLiteral("0"));
    }

    void commands_data() { bothViews(); }
    void commands()
    {
        SHOW(s);
        for (int i = 0; i < 5; ++i)
            s.key(Qt::Key_Space);
        QCOMPARE(s.rows(), QStringLiteral("0 1 2 3 4"));
        QCOMPARE(s.current(), 5);
        s.key(Qt::Key_A, kCtrl | kShift);
        QCOMPARE(s.rows(), range(5, kFiles - 1));
        s.key(Qt::Key_A, kCtrl);
        QCOMPARE(s.rows(), range(0, kFiles - 1));
        QCOMPARE(s.copiedRows(), s.rows());
        s.key(Qt::Key_Escape);
        QCOMPARE(s.rows(), QString());
        QCOMPARE(s.copiedRows(), QString());
        QCOMPARE(s.current(), 5);
        // With nothing selected Esc is left to others.
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(s.view(), &escape);
        QVERIFY(!escape.isAccepted());
        // Typing a name goes to it and selects it.
        s.key(Qt::Key_Home);
        QTest::keyClicks(s.view(), QStringLiteral("f7"));
        QCOMPARE(s.list.model()->namesToActOn(), QStringList{QStringLiteral("f7.txt")});
        QCOMPARE(s.list.model()->selection().items, 1);
    }

    // 023-fix-1: a plain click or an arrow puts the cursor on an item; it does not mark it.
    void spaceAfterClick_data() { bothViews(); }
    void spaceAfterClick()
    {
        SHOW(s);
        s.click(2);
        for (int i = 0; i < 5; ++i)
            s.key(Qt::Key_Space);
        QCOMPARE(s.rows(), range(2, 6));
        QCOMPARE(s.current(), 7);

        const int arrow = mode == ViewMode::Icons ? Qt::Key_Right : Qt::Key_Down;
        s.click(2);
        s.key(arrow);
        QCOMPARE(s.current(), 3);
        s.key(Qt::Key_Space);
        QCOMPARE(s.rows(), QStringLiteral("3"));
        QCOMPARE(s.current(), 4);

        // Marked by Space: Ctrl+arrow goes back to it, Space takes it off.
        s.key(mode == ViewMode::Icons ? Qt::Key_Left : Qt::Key_Up, kCtrl);
        QCOMPARE(s.current(), 3);
        s.key(Qt::Key_Space);
        QCOMPARE(s.rows(), QString());
        // By Ctrl+click.
        s.click(1);
        s.click(3, kCtrl);
        s.key(Qt::Key_Space);
        QCOMPARE(s.rows(), QStringLiteral("1"));
        // By Shift+click.
        s.click(1);
        s.click(3, kShift);
        s.key(Qt::Key_Space);
        QCOMPARE(s.rows(), QStringLiteral("1 2"));
        // By Ctrl+A and by inverting, also the clicked one.
        s.click(0);
        s.key(Qt::Key_A, kCtrl);
        s.key(Qt::Key_Space);
        QCOMPARE(s.rows(), range(1, kFiles - 1));
        s.key(Qt::Key_Escape);
        s.key(Qt::Key_A, kCtrl | kShift);
        s.key(Qt::Key_Space);
        QCOMPARE(s.rows(), QStringLiteral("0 ") + range(2, kFiles - 1));
        // By the band: the cursor is on the first item it took.
        QWidget *viewport = s.view()->viewport();
        const QPoint start(viewport->width() - 2, s.centre(0).y());
        QTest::mousePress(viewport, Qt::LeftButton, {}, start);
        s.move(s.centre(0));
        QTest::mouseRelease(viewport, Qt::LeftButton, {}, s.centre(0));
        const int first = s.current();
        QVERIFY(s.list.model()->isRowSelected(first));
        s.key(Qt::Key_Space);
        QVERIFY(!s.list.model()->isRowSelected(first));
    }

    // The band starts on an empty place: in the table right of the columns, in the icons right of
    // the tiles.
    void rubberBand_data() { bothViews(); }
    void rubberBand()
    {
        SHOW(s);
        QWidget *viewport = s.view()->viewport();
        const QPoint start(viewport->width() - 2, s.centre(0).y());
        QVERIFY(!s.view()->indexAt(start).isValid());
        int last = 0; // of the first line
        while (mode == ViewMode::Icons && s.centre(last + 1).y() == s.centre(0).y())
            ++last;
        const int below = mode == ViewMode::Icons ? 2 * last + 1 : 3; // ends on this one

        s.click(below + 1);
        s.click(below + 2, kCtrl);
        QTest::mouseClick(viewport, Qt::LeftButton, kCtrl, start);
        QVERIFY(s.rows() != QString()); // Ctrl keeps it
        QTest::mouseClick(viewport, Qt::LeftButton, {}, start);
        QCOMPARE(s.rows(), QString()); // a click on an empty place clears it

        s.click(below + 2);
        QTest::mousePress(viewport, Qt::LeftButton, {}, start);
        s.move(s.centre(below));
        QVERIFY(viewport->findChild<QRubberBand *>());
        const QString expected = mode == ViewMode::Icons ? QStringLiteral("%1 %2").arg(last).arg(below)
                                                         : range(0, 3);
        QCOMPARE(s.rows(), expected);
        s.move(start + QPoint(0, 1)); // back: nothing is touched
        QCOMPARE(s.rows(), QString());
        s.move(s.centre(below));
        QTest::mouseRelease(viewport, Qt::LeftButton, {}, s.centre(below));
        QCOMPARE(s.rows(), expected);
        QVERIFY(!viewport->findChild<QRubberBand *>());
        s.move(s.centre(0), Qt::NoButton); // the button is up: no band
        QCOMPARE(s.rows(), expected);

        // With Ctrl what was selected stays.
        s.click(below + 2);
        QTest::mousePress(viewport, Qt::LeftButton, kCtrl, start);
        s.move(s.centre(below), Qt::LeftButton, kCtrl);
        QTest::mouseRelease(viewport, Qt::LeftButton, kCtrl, s.centre(below));
        QCOMPARE(s.rows(), expected + QStringLiteral(" %1").arg(below + 2));

        // From an item there is no band.
        QTest::mousePress(viewport, Qt::LeftButton, {}, s.centre(1));
        s.move(s.centre(3));
        QTest::mouseRelease(viewport, Qt::LeftButton, {}, s.centre(3));
        QCOMPARE(s.rows(), QStringLiteral("1"));
    }

    // The band counts the rows; Qt knows where it draws them. Both must agree, scrolled too.
    void bandTouchesWhatIsDrawn_data() { bothViews(); }
    void bandTouchesWhatIsDrawn()
    {
        SHOW(s);
        QScrollBar *bar = s.view()->verticalScrollBar();
        QVERIFY(bar->maximum() > 0);
        for (const int scrolled : {0, bar->maximum() / 2, bar->maximum()}) {
            bar->setValue(scrolled);
            QWidget *viewport = s.view()->viewport();
            const QPoint start(viewport->width() - 2, 3);
            for (const QPoint &end : {QPoint(5, 120), QPoint(333, 200), QPoint(201, 77), QPoint(150, 480)}) {
                QTest::mousePress(viewport, Qt::LeftButton, {}, start);
                s.move(end);
                const QRect band(QPoint(std::min(start.x(), end.x()), 3), QPoint(start.x(), end.y()));
                QStringList drawn;
                for (int row = 0; row < kFiles; ++row) {
                    QRect item = s.view()->visualRect(s.list.model()->index(row, 0));
                    if (mode == ViewMode::Table)
                        item.setRight(item.left() + s.table.header()->length() - 1);
                    if (item.intersects(band))
                        drawn << QString::number(row);
                }
                QCOMPARE(s.rows(), drawn.join(QLatin1Char(' ')));
                QTest::mouseRelease(viewport, Qt::LeftButton, {}, end);
            }
        }
    }

    // Held below the list, the band scrolls it and takes the rows that come.
    void bandScrolls_data() { bothViews(); }
    void bandScrolls()
    {
        SHOW(s);
        QWidget *viewport = s.view()->viewport();
        const QPoint start(viewport->width() - 2, 3);
        QTest::mousePress(viewport, Qt::LeftButton, {}, start);
        s.move(QPoint(5, viewport->height() + 200));
        QTRY_COMPARE_WITH_TIMEOUT(s.rows(), range(0, kFiles - 1), kWaitMs);
        QVERIFY(s.view()->verticalScrollBar()->value() > 0);
        // Letting go does not move the list back to the first row.
        const int scrolled = s.view()->verticalScrollBar()->value();
        QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(5, viewport->height() + 200));
        QCOMPARE(s.view()->verticalScrollBar()->value(), scrolled);
    }

    // A selected item, and the focused one without being selected, look different from the others.
    void canBeSeen_data() { bothViews(); }
    void canBeSeen()
    {
        SHOW(s);
        s.view()->activateWindow();
        s.view()->setFocus();
        QTRY_VERIFY_WITH_TIMEOUT(s.view()->hasFocus(), kWaitMs);
        const auto picture = [&s](int row) {
            const QRect item = s.view()->visualRect(s.list.model()->index(row, 0));
            return s.view()->viewport()->grab(item).toImage();
        };
        s.view()->setCurrentIndex(s.list.model()->index(5, 0));
        const QImage plain = picture(2);
        s.view()->setCurrentIndex(s.list.model()->index(2, 0));
        QCOMPARE(s.rows(), QString());
        QVERIFY(picture(2) != plain);
        // Over 1,000 selected items Qt's selection stays empty: the cells must ask Core.
        s.key(Qt::Key_Space);
        s.view()->setCurrentIndex(s.list.model()->index(5, 0));
        s.view()->selectionModel()->clearSelection();
        QCOMPARE(s.rows(), QStringLiteral("2"));
        QVERIFY(picture(2) != plain);
        s.key(Qt::Key_Escape);
        QCOMPARE(picture(2), plain);
    }

    // Cut items are half faded, until they are pasted, Esc, or another content of the clipboard
    // (here the one of the "offscreen" platform, with Qt's real signal).
    void cutLook_data() { bothViews(); }
    void cutLook()
    {
        SHOW(s);
        QtClipboard system;
        TransferQueue queue;
        FileClipboard clipboard(system, queue);
        clipboard.addPane(&s.list);
        connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, &clipboard, &FileClipboard::followClipboard);
        s.view()->setCurrentIndex(s.list.model()->index(5, 0));
        const auto picture = [&s](int row) {
            QCoreApplication::processEvents();
            return s.view()->viewport()->grab(s.view()->visualRect(s.list.model()->index(row, 0))).toImage();
        };
        const QImage plain = picture(2);
        const QImage other = picture(3);
        const QStringList names{s.list.model()->itemAt(2).name};
        const auto cut = [&] { return clipboard.putFiles(m_dir.path(), names, true); };

        QVERIFY(cut());
        const QImage faded = picture(2);
        QCOMPARE(picture(3), other);
        // Every pixel is half way to the background.
        const QColor ground = s.view()->viewport()->palette().color(s.view()->viewport()->backgroundRole());
        int changed = 0;
        for (int y = 0; y < plain.height(); ++y) {
            for (int x = 0; x < plain.width(); ++x) {
                const QColor before = plain.pixelColor(x, y);
                const QColor now = faded.pixelColor(x, y);
                QVERIFY(std::abs(now.red() - (before.red() + ground.red()) / 2) <= 3);
                QVERIFY(std::abs(now.blue() - (before.blue() + ground.blue()) / 2) <= 3);
                changed += now != before;
            }
        }
        QVERIFY(changed > 20);

        clipboard.cancelCut(m_dir.path()); // what Esc does
        QCOMPARE(picture(2), plain);
        QVERIFY(cut());
        QCOMPARE(picture(2), faded);
        QGuiApplication::clipboard()->setText(QStringLiteral("text"));
        QCOMPARE(picture(2), plain);
        // Selected and with the keyboard on it: drawn without the cache, faded too.
        s.click(2);
        const QImage selected = picture(2);
        QVERIFY(cut());
        QVERIFY(picture(2) != selected);

        QTemporaryDir target;
        QCOMPARE(clipboard.paste(target.path()).state, PasteResult::State::Started);
        QVERIFY(!s.list.model()->isRowCut(2));
        QTRY_VERIFY_WITH_TIMEOUT(!queue.hasActiveTasks(), kWaitMs);
        const QString moved = QDir(target.path()).filePath(names.first());
        QVERIFY(QFile::exists(moved));
        QVERIFY(QFile::rename(moved, QDir(m_dir.path()).filePath(names.first()))); // for the next test
    }

    // A sort, a refresh and the other view keep the selection, and the view shows it.
    void followsCore_data() { bothViews(); }
    void followsCore()
    {
        SHOW(s);
        s.click(1);
        s.click(3, kCtrl);
        const QStringList names = s.list.model()->namesToActOn();
        s.list.sortBy(FileListColumn::Name); // descending
        QCOMPARE(s.rows(), QStringLiteral("%1 %2").arg(kFiles - 3).arg(kFiles - 1));
        QCOMPARE(s.copiedRows(), s.rows());

        const QString extra = QDir(m_dir.path()).filePath(QStringLiteral("z.txt"));
        QFile file(extra);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        s.list.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(s.list.model()->rowCount(), kFiles + 1, kWaitMs);
        QCOMPARE(s.copiedRows(), s.rows());
        QCOMPARE(s.list.model()->selection().items, 2);

        s.view()->hide();
        s.list.toggleViewMode();
        s.table.restoreFocus(); // as the pane does when it shows the other view
        s.icons.restoreFocus();
        s.view()->show();
        QCOMPARE(s.copiedRows(), s.rows());
        QCOMPARE(s.list.model()->namesToActOn().size(), names.size());
        QVERIFY(file.remove());
    }
};

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // On Windows this platform looks for fonts in Qt's own folder, which has none.
    if (duo::tests::isWindows())
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR") + "/Fonts");
    QApplication app(argc, argv);
    TestSelectionViews test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_selection_views.moc"
