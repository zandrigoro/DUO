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
#include <utility>

#include "after_first_paint.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/list/pane_list.h"
#include "main_window.h"
#include "pane_widget.h"
#include "search_row.h"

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
