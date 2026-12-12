#include "search_probe.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPixmap>
#include <QSysInfo>
#include <QTextStream>
#include <QTimer>

#include <algorithm>
#include <functional>
#include <utility>

#include "after_first_paint.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/list/pane_list.h"
#include "main_window.h"
#include "pane_widget.h"
#include "drop_arrow_button.h"
#include "filter_chips.h"
#include "filter_popup.h"
#include "search_row.h"

#include <QCheckBox>
#include <QGuiApplication>
#include <QListView>
#include <QScreen>

namespace duo::app {

namespace {

constexpr int kTop = 100;      // folders in the start folder
constexpr int kInner = 99;     // folders in each of them: 100 + 9,900 = 10,000 folders
constexpr int kFiles = 10;     // files in each folder: 100,000 files
constexpr int kFlat = 100000;  // files of the one large folder
constexpr int kKeyMs = 120;    // between two keys

using State = core::PaneList::SearchState;

class SearchProbe : public QObject
{
public:
    SearchProbe(MainWindow &window, core::PaneList &leftList, const QString &log)
        : QObject(&window)
        , m_window(window)
        , m_list(leftList)
        , m_log(log)
        , m_data(QDir::cleanPath(qEnvironmentVariable("DUO_SEARCH_PROBE_DATA")))
        , m_shots(qEnvironmentVariable("DUO_SEARCH_SHOTS"))
    {
        if (!m_log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("search probe: cannot write %s", qPrintable(log));
        m_tick.setTimerType(Qt::PreciseTimer);
        m_tick.setInterval(5);
        connect(&m_tick, &QTimer::timeout, this, [this] { m_longest = std::max(m_longest, m_gap.restart()); });
        runAfterFirstPaint(window, [this] { QTimer::singleShot(500, this, [this] { run(); }); });
    }

private:
    QString tree() const { return m_data + QStringLiteral("/Projects"); }
    QString flat() const { return m_data + QStringLiteral("/Large folder"); }
    PaneWidget *pane() const { return m_window.pane(core::PaneSide::Left); }
    QLineEdit *field() const { return pane()->searchRow()->field(); }

    static void wait(int ms)
    {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    }

    void log(const QString &line)
    {
        QTextStream(&m_log) << line << '\n';
        m_log.flush();
    }

    void write(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write("DUO") != 3)
            log(QStringLiteral("cannot write %1").arg(path));
    }

    // Once: the next runs use the same tree.
    void makeData()
    {
        int made = 0;
        if (!QFile::exists(tree() + QStringLiteral("/.done"))) {
            for (int top = 0; top < kTop; ++top) {
                const QString topPath = tree() + QStringLiteral("/Project %1").arg(top, 3, 10, QLatin1Char('0'));
                for (int inner = -1; inner < kInner; ++inner) {
                    const QString folder =
                        inner < 0 ? topPath : topPath + QStringLiteral("/Part %1").arg(inner, 2, 10, QLatin1Char('0'));
                    QDir().mkpath(folder);
                    for (int file = 0; file < kFiles; ++file, ++made) {
                        if (made % 200 == 0)
                            QCoreApplication::processEvents(); // the window goes on answering the system
                        // One folder in ten has a report.
                        const QString name = file == 0 && made / kFiles % 10 == 3
                                                 ? QStringLiteral("report %1.txt").arg(made / kFiles, 5, 10, QLatin1Char('0'))
                                                 : QStringLiteral("photo %1.jpg").arg(made, 6, 10, QLatin1Char('0'));
                        write(folder + QLatin1Char('/') + name);
                    }
                }
            }
            write(tree() + QStringLiteral("/.done"));
        }
        if (!QFile::exists(flat() + QStringLiteral("/.done"))) {
            QDir().mkpath(flat());
            for (int i = 0; i < kFlat; ++i) {
                if (i % 200 == 0)
                    QCoreApplication::processEvents();
                write(flat() + QStringLiteral("/file %1.txt").arg(i, 6, 10, QLatin1Char('0')));
            }
            write(flat() + QStringLiteral("/.done"));
        }
    }

    // The folder in the left pane, its list read, the search row closed.
    void show(const QString &folder)
    {
        m_list.setSearchRowShown(false);
        pane()->openFolder(folder);
        for (int i = 0; i < 600 && !(m_list.status() == core::PaneList::Status::Ready && QDir::cleanPath(pane()->shownFolder()) == folder);
             ++i)
            wait(100);
        wait(1500);
    }

    void key(Qt::Key key, const QString &text = {})
    {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, text);
        QCoreApplication::sendEvent(field(), &press);
        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, text);
        QCoreApplication::sendEvent(field(), &release);
    }

    void startGaps()
    {
        m_tick.start();
        wait(100);
        m_gap.start();
        m_longest = 0;
    }

    // Types `text` key by key; the longest time away per key.
    QList<qint64> type(const QString &text)
    {
        QList<qint64> gaps;
        for (const QChar c : text) {
            m_longest = 0;
            m_gap.restart();
            key(Qt::Key_unknown, QString(c));
            wait(kKeyMs);
            gaps << std::exchange(m_longest, 0);
        }
        return gaps;
    }

    static QString join(const QList<qint64> &gaps)
    {
        QStringList parts;
        for (const qint64 gap : gaps)
            parts << QString::number(gap);
        return parts.join(QLatin1Char(' '));
    }

    void grab(const QString &name)
    {
        if (m_shots.isEmpty())
            return;
        QDir().mkpath(m_shots);
        m_window.grab().save(QDir(m_shots).filePath(name + QStringLiteral(".png")));
    }

    void run()
    {
        const QString system = QSysInfo::prettyProductName();
        log(QStringLiteral("system %1").arg(system));
        QElapsedTimer making;
        making.start();
        makeData();
        log(QStringLiteral("data ready in %1 s").arg(making.elapsed() / 1000));
        if (qEnvironmentVariableIsSet("DUO_FILTER_PROBE")) {
            runFilters();
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            return;
        }

        // 1. The filter of a folder of 100,000 files.
        show(flat());
        pane()->showSearch();
        startGaps();
        const QList<qint64> filterGaps = type(QStringLiteral("file 0123"));
        wait(300);
        log(QStringLiteral("filter of %1 files: rows %2, longest away per key ms: %3")
                .arg(kFlat).arg(m_list.model()->rowCount()).arg(join(filterGaps)));
        m_tick.stop();

        // 2. In subfolders: 10,000 folders, 100,000 files.
        show(tree());
        pane()->showSearch();
        key(Qt::Key_Insert); // the tick
        if (!pane()->searchRow()->subfoldersBox()->isChecked())
            log(QStringLiteral("FAIL: Ins did not tick \"in subfolders\""));
        startGaps();
        const QList<qint64> keyGaps = type(QStringLiteral("report"));
        QElapsedTimer clock;
        clock.start();
        m_longest = 0;
        qint64 firstMs = -1;
        while (clock.elapsed() < 60000 && m_list.searchState() != State::Done) {
            if (firstMs < 0 && m_list.model()->rowCount() > 0)
                firstMs = clock.elapsed();
            wait(2);
        }
        const qint64 doneMs = clock.elapsed();
        const qint64 whileComing = std::exchange(m_longest, 0);
        wait(500);
        m_tick.stop();
        log(QStringLiteral("in subfolders: longest away per key ms: %1").arg(join(keyGaps)));
        log(QStringLiteral("in subfolders: from the last key: first results %1 ms (the search starts %2 ms after the "
                           "last key), done %3 ms; %4 found in %5 folders (%6 not read); longest away while results "
                           "came %7 ms")
                .arg(firstMs).arg(core::PaneList::kSearchPauseMs).arg(doneMs).arg(m_list.foundCount())
                .arg(m_list.searchedFolders()).arg(m_list.unreadableFolders()).arg(whileComing));

        // 3. Stop.
        m_list.refresh(); // searches again at once
        wait(400);
        const bool running = m_list.searchState() == State::Running;
        const qint64 foldersAtStop = m_list.searchedFolders();
        clock.restart();
        pane()->currentView()->setFocus(Qt::OtherFocusReason);
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(pane()->currentView(), &escape);
        const qint64 stateMs = clock.elapsed();
        const bool ended = m_list.subfolderSearch().waitForWorker(5000);
        log(QStringLiteral("stop: running when pressed %1 (%2 folders read), state %3 after %4 ms, worker ended %5 "
                           "after %6 ms")
                .arg(running ? 1 : 0).arg(foldersAtStop)
                .arg(m_list.searchState() == State::Stopped ? QStringLiteral("Stopped") : QStringLiteral("not Stopped"))
                .arg(stateMs).arg(ended ? 1 : 0).arg(clock.elapsed()));

        if (!m_shots.isEmpty())
            shots();
        QTimer::singleShot(200, qApp, &QCoreApplication::quit);
    }

    // The pictures: the filter, a running search, a finished one.
    void shots()
    {
        show(tree() + QStringLiteral("/Project 003"));
        pane()->showSearch();
        if (pane()->searchRow()->subfoldersBox()->isChecked())
            key(Qt::Key_Insert); // the tick stays for the tab: off for the filter
        for (const QChar c : QStringLiteral("part 1"))
            key(Qt::Key_unknown, QString(c));
        wait(800);
        grab(QStringLiteral("1-filter-dark"));

        show(tree());
        pane()->showSearch();
        if (!pane()->searchRow()->subfoldersBox()->isChecked())
            key(Qt::Key_Insert);
        for (const QChar c : QStringLiteral("report"))
            key(Qt::Key_unknown, QString(c));
        for (int i = 0; i < 5000 && m_list.model()->rowCount() < 15 && m_list.searchState() != State::Done; ++i)
            wait(1);
        if (m_list.searchState() == State::Running)
            grab(QStringLiteral("2-search-running-dark"));
        else
            log(QStringLiteral("the search ended before its picture"));
        for (int i = 0; i < 600 && m_list.searchState() != State::Done; ++i)
            wait(100);
        wait(800);
        grab(QStringLiteral("3-search-done-dark"));
    }

    // --- Filters by column (task 036).

    QString demo() const { return m_data + QStringLiteral("/Filters demo"); }

    // A small folder with many kinds of files for the pictures: sizes, extensions and dates differ.
    void makeDemo()
    {
        if (QFile::exists(demo() + QStringLiteral("/.done")))
            return;
        QDir().mkpath(demo() + QStringLiteral("/Archive"));
        QDir().mkpath(demo() + QStringLiteral("/Reports 2025"));
        struct Made { const char *name; qint64 size; int daysAgo; };
        static const Made kDemoFiles[] = {
            {"Annual report.pdf", 2400000, 40},      {"Annual report copy.pdf", 2400000, 39}, {"Budget 2026.xlsx", 380000, 3},
            {"Budget draft.xlsx", 120000, 75},       {"Contract.docx", 64000, 1},             {"Contract signed.pdf", 910000, 0},
            {"Holiday photo 01.jpg", 4100000, 200},  {"Holiday photo 02.jpg", 3900000, 200},  {"Invoice 0042.pdf", 88000, 12},
            {"Invoice 0043.pdf", 91000, 5},          {"Meeting notes.txt", 2100, 0},          {"Notes copy.txt", 1900, 2},
            {"Presentation.pptx", 18000000, 20},     {"Project plan.docx", 230000, 9},        {"Scan 001.png", 1500000, 400},
            {"Setup backup.zip", 1300000000, 500},   {"Video call.mp4", 240000000, 60},       {"empty.log", 0, 30},
        };
        for (const Made &made : kDemoFiles) {
            const QString path = demo() + QLatin1Char('/') + QLatin1String(made.name);
            QFile file(path);
            if (file.open(QIODevice::WriteOnly)) {
                file.resize(made.size); // sparse where the file system can
                file.setFileTime(QDateTime::currentDateTime().addDays(-made.daysAgo).addSecs(-3600),
                                 QFileDevice::FileModificationTime);
            }
        }
        write(demo() + QStringLiteral("/.done"));
    }

    // Runs `change` and returns the longest time the window's thread was away until the list settled.
    qint64 timed(const std::function<void()> &change, qint64 *callMs = nullptr)
    {
        wait(150);
        m_longest = 0;
        m_gap.restart();
        QElapsedTimer call;
        call.start();
        change();
        if (callMs)
            *callMs = call.elapsed();
        wait(250);
        return std::exchange(m_longest, 0);
    }

    FilterPopup *openFilters(core::FileListColumn column)
    {
        pane()->showFilters(column);
        wait(300);
        return pane()->filterPopup();
    }

    // A click on the row of `key` in the open list options, as the mouse makes it.
    static void clickRow(FilterPopup *popup, const QString &key)
    {
        const int row = popup && popup->listModel() ? popup->listModel()->rowOfKey(key) : -1;
        if (row >= 0)
            emit popup->listView()->clicked(popup->listModel()->index(row));
    }

    void runFilters()
    {
        makeDemo();
        // 1. The folder of 100,000 files.
        show(flat());
        pane()->showSearch();
        startGaps();
        FilterPopup *popup = openFilters(core::FileListColumn::Ext);
        qint64 call = 0;
        const qint64 ext = timed([&] { clickRow(popup, QStringLiteral("txt")); }, &call);
        log(QStringLiteral("filters, %1 files: Ext tick \"txt\": longest away %2 ms (the change itself %3 ms), rows %4")
                .arg(kFlat).arg(ext).arg(call).arg(m_list.model()->rowCount()));
        popup->openOptions(popup->menu()->rowOf(core::FileListColumn::Size), true);
        const qint64 size = timed([&] { popup->groupBox(0)->click(); }, &call); // empty (0 B): none of them
        log(QStringLiteral("filters, %1 files: Size \"empty\": longest away %2 ms (%3 ms), rows %4")
                .arg(kFlat).arg(size).arg(call).arg(m_list.model()->rowCount()));
        const qint64 sizeOff = timed([&] { popup->groupBox(0)->click(); }, &call);
        log(QStringLiteral("filters, %1 files: Size \"empty\" off: longest away %2 ms (%3 ms), rows %4")
                .arg(kFlat).arg(sizeOff).arg(call).arg(m_list.model()->rowCount()));
        popup->openOptions(popup->menu()->rowOf(core::FileListColumn::Modified), true);
        const qint64 date = timed([&] { popup->groupBox(0)->click(); }, &call); // today
        log(QStringLiteral("filters, %1 files: Modified \"today\": longest away %2 ms (%3 ms), rows %4")
                .arg(kFlat).arg(date).arg(call).arg(m_list.model()->rowCount()));
        popup->openOptions(popup->menu()->rowOf(core::FileListColumn::Name), true);
        QList<qint64> nameGaps;
        for (const QChar c : QStringLiteral("0012")) {
            nameGaps << timed([&] {
                QKeyEvent press(QEvent::KeyPress, Qt::Key_unknown, Qt::NoModifier, QString(c));
                QCoreApplication::sendEvent(popup->withoutField(), &press);
            });
        }
        log(QStringLiteral("filters, %1 files: Name \"does not contain\" 0012, longest away per key ms: %2, rows %3")
                .arg(kFlat).arg(join(nameGaps)).arg(m_list.model()->rowCount()));
        const qint64 clear = timed([&] { m_list.clearColumnFilters(); }, &call);
        log(QStringLiteral("filters, %1 files: Clear all: longest away %2 ms (%3 ms), rows %4")
                .arg(kFlat).arg(clear).arg(call).arg(m_list.model()->rowCount()));
        popup->close();
        m_tick.stop();

        // 2. Search results of the tree: "photo" finds about 90,000 files in 10,000 folders.
        show(tree());
        pane()->showSearch();
        if (!pane()->searchRow()->subfoldersBox()->isChecked())
            key(Qt::Key_Insert);
        for (const QChar c : QStringLiteral("photo"))
            key(Qt::Key_unknown, QString(c));
        for (int i = 0; i < 1200 && m_list.searchState() != State::Done; ++i)
            wait(100);
        wait(1500);
        startGaps();
        qint64 openMs = 0;
        const qint64 open = timed([&] { popup = openFilters(core::FileListColumn::Folder); }, &openMs);
        const int folders = popup && popup->listModel() ? popup->listModel()->rowCount() : -1;
        log(QStringLiteral("filters, %1 results: Folder options with %2 entries: longest away %3 ms (opening %4 ms)")
                .arg(m_list.model()->totalCount()).arg(folders).arg(open).arg(openMs));
        const QString first = popup && popup->listModel() && popup->listModel()->rowCount() > 1
                                  ? popup->listModel()->index(1).data(CheckListModel::KeyRole).toString()
                                  : QString();
        const qint64 folderTick = timed([&] { clickRow(popup, first); }, &call);
        log(QStringLiteral("filters, results: Folder tick: longest away %1 ms (%2 ms), rows %3")
                .arg(folderTick).arg(call).arg(m_list.model()->rowCount()));
        if (popup) {
            popup->openOptions(popup->menu()->rowOf(core::FileListColumn::Ext), true);
            const qint64 extTick = timed([&] { clickRow(popup, QStringLiteral("jpg")); }, &call);
            log(QStringLiteral("filters, results: Ext tick \"jpg\" too: longest away %1 ms (%2 ms), rows %3")
                    .arg(extTick).arg(call).arg(m_list.model()->rowCount()));
            const qint64 clearResults = timed([&] { m_list.clearColumnFilters(); }, &call);
            log(QStringLiteral("filters, results: Clear all: longest away %1 ms (%2 ms), rows %3")
                    .arg(clearResults).arg(call).arg(m_list.model()->rowCount()));
            popup->close();
        }
        m_tick.stop();
        if (!m_shots.isEmpty())
            filterShots();
    }

    // The window and its popups as the screen shows them.
    void grabScreen(const QString &name, QWidget *popup = nullptr)
    {
        QDir().mkpath(m_shots);
        QRect area = m_window.frameGeometry();
        if (popup && popup->isVisible())
            area = area.united(popup->frameGeometry());
        QScreen *screen = m_window.screen();
        screen->grabWindow(0, area.x() - screen->geometry().x(), area.y() - screen->geometry().y(), area.width(),
                           area.height())
            .save(QDir(m_shots).filePath(name + QStringLiteral(".png")));
    }

    void filterShots()
    {
        m_window.raise();
        m_window.activateWindow();
        show(demo());
        pane()->showSearch();
        if (pane()->searchRow()->subfoldersBox()->isChecked())
            key(Qt::Key_Insert);
        // 1. The menu with the Size options open: two groups ticked.
        core::ColumnFilter size;
        size.groups = (1u << 2) | (1u << 3); // 100 KB – 1 MB, 1 – 100 MB
        m_list.setColumnFilter(core::FileListColumn::Size, size);
        core::ColumnFilter ext;
        ext.ticked = {QStringLiteral("pdf"), QStringLiteral("docx")};
        m_list.setColumnFilter(core::FileListColumn::Ext, ext);
        wait(500);
        FilterPopup *popup = openFilters(core::FileListColumn::Size);
        wait(500);
        grabScreen(QStringLiteral("1-menu-size-dark"), popup);
        if (popup)
            popup->close();
        wait(300);
        // 2. The chips: a name filter, extensions, sizes, a date group.
        core::ColumnFilter name;
        name.without = QStringLiteral("copy");
        m_list.setColumnFilter(core::FileListColumn::Name, name);
        core::ColumnFilter modified;
        modified.groups = 1u << 4; // 1–12 months ago
        m_list.setColumnFilter(core::FileListColumn::Modified, modified);
        size.groups = (1u << 2) | (1u << 3) | (1u << 4) | (1u << 5);
        m_list.setColumnFilter(core::FileListColumn::Size, size);
        ext.ticked = {QStringLiteral("pdf"), QStringLiteral("docx"), QStringLiteral("xlsx"), QStringLiteral("pptx")};
        m_list.setColumnFilter(core::FileListColumn::Ext, ext);
        wait(600);
        grabScreen(QStringLiteral("2-chips-dark"));
        // 3. Five filters at a window width of 780: the "All filters" list.
        core::ColumnFilter attributes;
        attributes.attributes = core::ReadOnlyAttribute;
        m_list.setColumnFilter(core::FileListColumn::Attributes, attributes);
        const QRect normal = m_window.geometry();
        m_window.resize(780, normal.height());
        wait(800);
        FilterChips *chips = pane()->searchRow()->chips();
        log(QStringLiteral("780 px: %1 of %2 chips shown, All filters button %3, search row height %4 (field %5)")
                .arg(chips->shownCount()).arg(chips->chipList().size())
                .arg(chips->allButton()->isVisible() ? QStringLiteral("shown") : QStringLiteral("not shown"))
                .arg(pane()->searchRow()->height()).arg(pane()->searchRow()->field()->height()));
        if (chips->allButton()->isVisible()) {
            chips->allButton()->click();
            wait(500);
            grabScreen(QStringLiteral("3-all-filters-780-dark"), chips->allPopup());
            if (chips->allPopup())
                chips->allPopup()->close();
        }
        m_window.setGeometry(normal);
        m_list.clearColumnFilters();
    }

    MainWindow &m_window;
    core::PaneList &m_list;
    QFile m_log;
    const QString m_data;
    const QString m_shots;
    QTimer m_tick;
    QElapsedTimer m_gap;
    qint64 m_longest = 0;
};

} // namespace

void installSearchProbe(MainWindow &window, core::PaneList &leftList)
{
    const QString log = qEnvironmentVariable("DUO_SEARCH_PROBE");
    if (!log.isEmpty() && !qEnvironmentVariable("DUO_SEARCH_PROBE_DATA").isEmpty())
        new SearchProbe(window, leftList, log); // owned by the window
}

} // namespace duo::app
