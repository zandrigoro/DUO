#include "history_probe.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QRegion>
#include <QScreen>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>

#include <algorithm>
#include <functional>
#include <vector>

#include "address_field.h"
#include "duo/core/history/history_journal.h"
#include "duo/core/layout/window_layout_state.h"
#include "history_popup.h"
#include "tab_list_popup.h"
#include "main_window.h"
#include "name_path_delegate.h"
#include "pane_widget.h"
#include "segment_bar.h"

namespace duo::app {

namespace {

constexpr int kOpenRuns = 20;

// Runs `next` once, queued after the next paint of `widget` has been handled.
class AfterPaint : public QObject
{
public:
    AfterPaint(QWidget *widget, std::function<void()> next)
        : QObject(widget)
        , m_next(std::move(next))
    {
        widget->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Paint && !m_done) {
            m_done = true;
            watched->removeEventFilter(this);
            QTimer::singleShot(0, this, [this] {
                m_next();
                deleteLater();
            });
        }
        return false;
    }

private:
    std::function<void()> m_next;
    bool m_done = false;
};

class HistoryProbe : public QObject
{
public:
    HistoryProbe(MainWindow &window, core::HistoryJournal &journal,
                 core::WindowLayoutState &state, const QString &path)
        : QObject(&window)
        , m_window(window)
        , m_journal(journal)
        , m_state(state)
        , m_file(path)
    {
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("history probe: cannot write %s", qPrintable(path));
        QTimer::singleShot(800, this, [this] { fill(); });
    }

private:
    void write(const QString &line)
    {
        m_file.write(line.toUtf8() + '\n');
        m_file.flush();
    }

    static double ms(const QElapsedTimer &timer)
    {
        return static_cast<double>(timer.nsecsElapsed()) / 1e6;
    }

    void summary(const char *what, std::vector<double> times)
    {
        if (times.empty())
            return;
        std::sort(times.begin(), times.end());
        write(QStringLiteral("summary %1 median_ms %2 longest_ms %3")
                  .arg(QLatin1String(what))
                  .arg(times[times.size() / 2], 0, 'f', 2)
                  .arg(times.back(), 0, 'f', 2));
    }

    PaneWidget *pane() const { return m_window.pane(core::PaneSide::Left); }

    // 1,000 places with paths of a usual length, oldest first.
    void fill()
    {
        const QString home = QDir::homePath();
        for (int i = 0; i < core::HistoryJournal::kLimit; ++i) {
            m_journal.record(core::FolderTarget{
                QStringLiteral("%1/Projects/project-%2/source/module-%3/part %4")
                    .arg(home)
                    .arg(i % 97)
                    .arg(i)
                    .arg(i % 13)});
        }
        write(QStringLiteral("entries %1").arg(m_journal.count()));
        open(0);
    }

    void open(int run)
    {
        if (run >= kOpenRuns) {
            summary("open", m_open);
            QTimer::singleShot(400, this, [this] { typeInPopup(); });
            return;
        }
        m_timer.start();
        pane()->showHistory(); // as a press on ▾
        HistoryPopup *popup = pane()->historyPopup();
        if (!popup) {
            write(QStringLiteral("open %1 no_popup").arg(run));
            return finish();
        }
        new AfterPaint(popup->listView()->viewport(), [this, run, popup] {
            const double took = ms(m_timer);
            if (run == 0) {
                const qreal ratio = popup->devicePixelRatioF();
                const int row = popup->listView()->sizeHintForRow(0);
                const QFont font = popup->listView()->font();
                write(QStringLiteral("row_height px %1 device_px %2 scale %3 popup_height %4 "
                                     "name_line %5 path_line %6")
                          .arg(row)
                          .arg(qRound(row * ratio))
                          .arg(qRound(ratio * 100))
                          .arg(popup->height())
                          .arg(QFontMetrics(font).height())
                          .arg(QFontMetrics(NamePathDelegate::pathFont(font)).height()));
            }
            m_open.push_back(took);
            write(QStringLiteral("open %1 ms %2").arg(run).arg(took, 0, 'f', 2));
            if (HistoryPopup *shown = pane()->historyPopup())
                shown->close();
            QTimer::singleShot(400, this, [this, run] { open(run + 1); }); // past the replay window
        });
    }

    static void sendChar(QWidget *to, QChar c)
    {
        QKeyEvent press(QEvent::KeyPress, Qt::Key_unknown, Qt::NoModifier, QString(c));
        QApplication::sendEvent(to, &press);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_unknown, Qt::NoModifier, QString(c));
        QApplication::sendEvent(to, &release);
    }

    void typeInPopup()
    {
        pane()->showHistory();
        QTimer::singleShot(300, this, [this] { popupKey(0); });
    }

    void popupKey(int n)
    {
        static const QString text = QStringLiteral("module-12");
        HistoryPopup *popup = pane()->historyPopup();
        if (!popup || n >= text.size()) {
            summary("popup_key", m_popupKeys);
            if (popup)
                popup->close();
            QTimer::singleShot(300, this, [this] { typeInAddress(); });
            return;
        }
        QElapsedTimer timer;
        timer.start();
        sendChar(popup->searchField(), text[n]);
        popup->repaint(); // the list as it is now, painted
        const double took = ms(timer);
        m_popupKeys.push_back(took);
        write(QStringLiteral("popup_key %1 '%2' rows %3 ms %4")
                  .arg(n)
                  .arg(text[n])
                  .arg(popup->model()->rowCount())
                  .arg(took, 0, 'f', 2));
        QTimer::singleShot(60, this, [this, n] { popupKey(n + 1); });
    }

    void typeInAddress()
    {
        pane()->addressField()->startEditing();
        QTimer::singleShot(200, this, [this] { addressKey(0); });
    }

    void addressKey(int n)
    {
        static const QString text = QStringLiteral("module-12");
        AddressField *address = pane()->addressField();
        if (n >= text.size()) {
            summary("address_key", m_addressKeys);
            return addressToolTip();
        }
        QElapsedTimer timer;
        timer.start();
        sendChar(address, text[n]);
        address->repaint();
        HistoryPopup *list = pane()->typingList();
        if (list && list->isVisible())
            list->repaint();
        const double took = ms(timer);
        m_addressKeys.push_back(took);
        write(QStringLiteral("address_key %1 '%2' rows %3 shown %4 ms %5")
                  .arg(n)
                  .arg(text[n])
                  .arg(list ? list->model()->rowCount() : 0)
                  .arg(list && list->isVisible() ? 1 : 0)
                  .arg(took, 0, 'f', 2));
        QTimer::singleShot(60, this, [this, n] { addressKey(n + 1); });
    }

    // Task 019: the address field's tooltip is the full path only while segments are hidden
    // behind «; none while all are shown and none in edit mode.
    bool checkToolTip(const char *what, bool wantPath)
    {
        AddressField *address = pane()->addressField();
        const QString want = wantPath ? QDir::toNativeSeparators(address->path()) : QString();
        const bool ok = address->toolTip() == want && address->segmentBar()->toolTip() == want
                        && (!wantPath || !want.isEmpty());
        write(QStringLiteral("address_tooltip %1 segments %2 hidden %3 tooltip '%4' %5")
                  .arg(QLatin1String(what))
                  .arg(address->isShowingSegments() ? 1 : 0)
                  .arg(address->segmentBar()->hiddenCount())
                  .arg(address->toolTip(), ok ? QStringLiteral("ok") : QStringLiteral("FAIL")));
        return ok;
    }

    void addressToolTip()
    {
        // Still in edit mode after the typing above: no tooltip.
        bool ok = checkToolTip("edit", false);
        AddressField *address = pane()->addressField();
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(address, &escape); // the list
        QApplication::sendEvent(address, &escape); // edit mode
        pane()->currentView()->setFocus(Qt::OtherFocusReason);
        // A real deep folder (this program's), in a wide and then a narrow window.
        m_state.navigateActiveTab(core::PaneSide::Left,
                                  core::FolderTarget{QCoreApplication::applicationDirPath()});
        const QRect area = m_window.screen()->availableGeometry();
        m_window.resize(area.width(), m_window.height());
        QTimer::singleShot(600, this, [this, ok]() mutable {
            ok = checkToolTip("wide", pane()->addressField()->segmentBar()->hiddenCount() > 0)
                 && ok;
            const bool allShown = pane()->addressField()->segmentBar()->hiddenCount() == 0;
            m_window.resize(m_window.minimumWidth(), m_window.height());
            QTimer::singleShot(600, this, [this, ok, allShown]() mutable {
                const bool hidden = pane()->addressField()->segmentBar()->hiddenCount() > 0;
                ok = checkToolTip("narrow", hidden) && ok;
                write(QStringLiteral("summary address_tooltip %1 (all shown when wide %2, "
                                     "hidden when narrow %3)")
                          .arg(ok ? QStringLiteral("ok") : QStringLiteral("FAIL"))
                          .arg(allShown ? 1 : 0)
                          .arg(hidden ? 1 : 0));
                finish();
            });
        });
    }

    void finish()
    {
        write(QStringLiteral("done"));
        QTimer::singleShot(100, qApp, &QCoreApplication::quit);
    }

    MainWindow &m_window;
    core::HistoryJournal &m_journal;
    core::WindowLayoutState &m_state;
    QFile m_file;
    QElapsedTimer m_timer;
    std::vector<double> m_open;
    std::vector<double> m_popupKeys;
    std::vector<double> m_addressKeys;
};

// The pictures of the task 018-fix-2 report (DUO_HISTORY_SHOTS): DUO puts itself in each
// state and grabs the screen area of its window (popups included, as the screen shows them).
// The file names end in the scale, e.g. "-150" at 150 % (QT_SCALE_FACTOR=1.5).
// DUO_HISTORY_SHOTS_THEME=light|dark picks the theme for this run (task 019); the file names
// then end in it too, e.g. "-100-dark".
class HistoryShots : public QObject
{
public:
    HistoryShots(MainWindow &window, core::HistoryJournal &journal,
                 core::WindowLayoutState &state, const QString &folder)
        : QObject(&window)
        , m_window(window)
        , m_journal(journal)
        , m_state(state)
        , m_folder(folder)
    {
        QDir().mkpath(folder);
        const QString theme = qEnvironmentVariable("DUO_HISTORY_SHOTS_THEME");
        if (theme == QLatin1String("dark") || theme == QLatin1String("light")) {
            m_theme = theme;
            m_state.setTheme(theme == QLatin1String("dark") ? core::ThemeChoice::Dark
                                                            : core::ThemeChoice::Light);
        }
        QTimer::singleShot(1200, this, [this] { waitActive(0); });
    }

private:
    PaneWidget *pane() const { return m_window.pane(core::PaneSide::Left); }

    // The window, and `extra` (a popup that reaches out of it), in global coordinates.
    void grab(const QString &name, const QRect &extra = {})
    {
        m_window.raise();
        QScreen *screen = m_window.screen();
        const QRect frame = m_window.frameGeometry().united(extra);
        const QRect area = screen->geometry();
        QPixmap shot = screen->grabWindow(0, frame.x() - area.x(), frame.y() - area.y(),
                                          frame.width(), frame.height());
        if (!extra.isEmpty()) {
            // The corners of the united rectangle belong to other programs: paint them over.
            QRegion outside(QRect(QPoint(0, 0), frame.size()));
            outside -= QRegion(m_window.frameGeometry().translated(-frame.topLeft()));
            outside -= QRegion(extra.translated(-frame.topLeft()));
            QPainter painter(&shot);
            painter.setClipRegion(outside);
            painter.fillRect(shot.rect(), Qt::white);
        }
        save(shot, name);
    }

    void save(const QPixmap &shot, const QString &name) const
    {
        const int scale = qRound(m_window.devicePixelRatioF() * 100);
        const QString suffix = m_theme.isEmpty() ? QString() : QLatin1Char('-') + m_theme;
        shot.save(QDir(m_folder).filePath(
            QStringLiteral("%1-%2%3.png").arg(name).arg(scale).arg(suffix)));
    }

    // Steps `ms` apart; each step may open something that blocks (a menu, a question): the
    // next step then runs inside it.
    void after(int ms, std::function<void()> step) { QTimer::singleShot(ms, this, std::move(step)); }

    static void sendText(QWidget *to, const QString &text)
    {
        for (const QChar c : text) {
            QKeyEvent press(QEvent::KeyPress, Qt::Key_unknown, Qt::NoModifier, QString(c));
            QApplication::sendEvent(to, &press);
        }
    }

    static void sendKey(QWidget *to, int key)
    {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QApplication::sendEvent(to, &press);
    }

    // Only DUO may be in the pictures: they are taken when its window is the active one, in
    // front (Windows may keep a new window behind until it is clicked). At most a minute.
    void waitActive(int tries)
    {
        if (!m_window.isActiveWindow() && tries < 600) {
            m_window.activateWindow();
            after(100, [this, tries] { waitActive(tries + 1); });
            return;
        }
        if (!m_window.isActiveWindow())
            return finish(); // no pictures
        after(500, [this] { start(); });
    }

    void start()
    {
        // Real folders of this PC, as if visited in both panes (oldest first).
        const QString home = QDir::homePath();
        QStringList places;
        for (const QString &name : {QStringLiteral("Documents"), QStringLiteral("Downloads"),
                                    QStringLiteral("Pictures"), QStringLiteral("Music"),
                                    QStringLiteral("Desktop")})
            places << QDir(home).filePath(name);
        QDir source(QCoreApplication::applicationDirPath());
        for (int up = 0; up < 6 && !source.exists(QStringLiteral("src/app/main.cpp")); ++up)
            source.cdUp();
        if (!source.exists(QStringLiteral("src/app/main.cpp")))
            source = QDir::current(); // a build outside the source folder, started in it
        if (source.exists(QStringLiteral("src/app/main.cpp"))) {
            for (const QString &sub : {QStringLiteral("docs"), QStringLiteral("src"),
                                       QStringLiteral("src/core"), QStringLiteral("src/app"),
                                       QStringLiteral("src/core/history"), QStringLiteral("tests"),
                                       QStringLiteral("translations")})
                places << source.filePath(sub);
        }
        // Last (on top): a deep folder, to show a path shortened to the root and the last
        // folders. The folder of this DUO program is a real one.
        places << QCoreApplication::applicationDirPath();
        for (const QString &place : places)
            m_journal.record(core::FolderTarget{QDir::cleanPath(place)});
        m_places = places;

        buttons();
        pane()->showHistory();
        after(600, [this] {
            grab(QStringLiteral("2-history-popup"));
            if (HistoryPopup *popup = pane()->historyPopup())
                sendText(popup->searchField(), QStringLiteral("src"));
            after(400, [this] {
                grab(QStringLiteral("3-history-filtered"));
                if (HistoryPopup *popup = pane()->historyPopup())
                    popup->close();
                after(500, [this] { typing(); });
            });
        });
    }

    void typing()
    {
        AddressField *address = pane()->addressField();
        address->startEditing();
        sendText(address, QStringLiteral("doc"));
        after(500, [this, address] {
            grab(QStringLiteral("4-address-typing-list"));
            sendKey(address, Qt::Key_Escape); // the list
            sendKey(address, Qt::Key_Escape); // edit mode
            after(400, [this] { allTabs(); });
        });
    }

    // The tab row and the address row of the left pane: the double chevron and the clock.
    void buttons()
    {
        PaneWidget *left = pane();
        const QPoint top = left->allTabsButton()->mapTo(left, QPoint(0, 0));
        const QPoint bottom = left->addressField()->mapTo(
            left, QPoint(0, left->addressField()->height()));
        const QRect local(0, top.y() - 2, left->width(), bottom.y() - top.y() + 4);
        const QRect global(left->mapToGlobal(local.topLeft()), local.size());
        QScreen *screen = m_window.screen();
        const QRect area = screen->geometry();
        save(screen->grabWindow(0, global.x() - area.x(), global.y() - area.y(), global.width(),
                                global.height()),
             QStringLiteral("1-buttons"));
    }

    // "All tabs" with more than 10 tabs.
    void allTabs()
    {
        for (const QString &place : m_places)
            m_state.openInNewTab(core::PaneSide::Left, core::FolderTarget{QDir::cleanPath(place)},
                                 false);
        after(800, [this] {
            pane()->showAllTabs();
            after(600, [this] {
                const TabListPopup *popup = pane()->tabListPopup();
                grab(QStringLiteral("5-all-tabs"), popup ? popup->geometry() : QRect());
                if (TabListPopup *shown = pane()->tabListPopup())
                    shown->close();
                after(400, [this] { addressToolTip(); });
            });
        });
    }

    // Task 019: a deep folder in a narrower window, so « shows; the tooltip as a hover asks
    // for it (a help event on the segments).
    void addressToolTip()
    {
        m_state.navigateActiveTab(core::PaneSide::Left,
                                  core::FolderTarget{QCoreApplication::applicationDirPath()});
        m_window.resize(std::max(m_window.minimumWidth(), 900), m_window.height());
        after(800, [this] {
            SegmentBar *bar = pane()->addressField()->segmentBar();
            const QPoint local(bar->width() / 2, bar->height() / 2);
            QHelpEvent help(QEvent::ToolTip, local, bar->mapToGlobal(local));
            QApplication::sendEvent(bar, &help);
            after(700, [this] {
                grab(QStringLiteral("6-address-tooltip"));
                QToolTip::hideText();
                after(300, [this] { settingsMenu(); });
            });
        });
    }

    // Task 019: the Settings menu with its ticks.
    void settingsMenu()
    {
        QToolButton *settings = nullptr;
        for (QToolButton *button : m_window.findChildren<QToolButton *>()) {
            if (button->menu() && button->text() == MainWindow::tr("Settings"))
                settings = button;
        }
        if (!settings)
            return finish();
        // showMenu() blocks until the menu closes: the picture is taken inside it.
        after(600, [this] {
            QWidget *menu = QApplication::activePopupWidget();
            grab(QStringLiteral("7-settings-menu"), menu ? menu->geometry() : QRect());
            if (menu)
                menu->close();
        });
        after(1200, [this] { finish(); });
        settings->showMenu();
    }

    void finish() { QTimer::singleShot(100, qApp, &QCoreApplication::quit); }

    MainWindow &m_window;
    core::HistoryJournal &m_journal;
    core::WindowLayoutState &m_state;
    QString m_folder;
    QString m_theme;
    QStringList m_places;
};

} // namespace

void installHistoryProbe(MainWindow &window, core::HistoryJournal &journal,
                         core::WindowLayoutState &state)
{
    const QString shots = qEnvironmentVariable("DUO_HISTORY_SHOTS");
    if (!shots.isEmpty()) {
        new HistoryShots(window, journal, state, shots);
        return;
    }
    const QString path = qEnvironmentVariable("DUO_HISTORY_PROBE");
    if (path.isEmpty())
        return;
    new HistoryProbe(window, journal, state, path);
}

} // namespace duo::app
