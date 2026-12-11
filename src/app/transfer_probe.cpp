#include "transfer_probe.h"

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QTableView>
#include <QTextStream>
#include <QThread>
#include <QTimeZone>
#include <QTimer>
#include <QTreeView>

#include <algorithm>
#include <atomic>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

#include "after_first_paint.h"
#include "copy_name_box.h"
#include "delete_question.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/transfers/transfer_names.h"
#include "duo/core/window_metrics.h"
#include "file_action_texts.h"
#include "file_list_view.h"
#include "icon_list_view.h"
#include "main_window.h"
#include "pane_widget.h"
#include "rename_editor.h"
#include "selection_texts.h"
#include "status_message.h"
#include "tab_bar.h"
#include "transfer_line.h"
#include "transfer_looks.h"
#include "transfer_texts.h"
#include "transfer_windows.h"
#include "transfers_panel.h"
#include "view_mode_button.h"

namespace duo::app {

namespace {

// Slow blocks, fake read failures ("unreadable" in the name) and a removable disk without a
// Trash ("no-trash" in the target path) or without room ("no-space"), so the scenes look the same on every run.
class ShotsFileSystem : public core::platform::LocalTransferFileSystem
{
public:
    ShotsFileSystem()
        : LocalTransferFileSystem(256 * 1024, false)
        , m_trash(qEnvironmentVariable("DUO_TRANSFER_SHOTS_DATA") + QStringLiteral("/_trash"))
    {
    }

    // A fake Trash in the scene folder, so the scenes never fill the real one; a target path
    // with "no-trash" in it has none (020-fix-12, 3.7).
    bool hasTrash(const QString &folder) override
    {
        return !folder.contains(QLatin1String("no-trash"));
    }
    std::optional<qint64> trashLimit(const QString &folder) override
    {
        return folder.contains(QLatin1String("small-trash")) ? std::optional<qint64>(5000) : std::nullopt;
    }
    bool moveToTrash(const QString &path, QString *detail, QString *where) override
    {
        const QString name = QFileInfo(path).fileName();
        if (name == QStringLiteral("звіт.pdf")) { // "open in another program"
            *detail = QString::fromLatin1(kInUse);
            return false;
        }
        if (name.startsWith(QStringLiteral("повільно"))) // the row is seen at work
            QThread::msleep(60);
        QDir().mkpath(m_trash);
        static std::atomic<int> count{0};
        const QString to =
            QDir(m_trash).filePath(QStringLiteral("%1-%2").arg(count++).arg(QFileInfo(path).fileName()));
        if (!rename(path, to, detail))
            return false;
        if (where)
            *where = to;
        return true;
    }

    bool isCloudOnly(const QString &path) override { return path.contains(QLatin1String("/OneDrive/")); }
    QString cloudName(const QString &) override { return QStringLiteral("OneDrive"); }
    bool isRemovable(const QString &folder) override { return !hasTrash(folder); }
    std::optional<qint64> freeBytes(const QString &folder) override
    {
        if (folder.contains(QLatin1String("no-space")))
            return 100;
        return LocalTransferFileSystem::freeBytes(folder);
    }
    core::platform::SystemErrorCause errorCause(const QString &detail) override
    {
        if (detail == QLatin1String(kInUse))
            return core::platform::SystemErrorCause::InUse;
        return detail == QLatin1String(kNoAccess) ? core::platform::SystemErrorCause::NoAccess
                                                  : LocalTransferFileSystem::errorCause(detail);
    }
    core::platform::CopyResult copyFile(const QString &source, const QString &target,
                                        const core::platform::CopyBlockCallback &onBlock) override
    {
        if (QFileInfo(source).fileName().contains(QLatin1String("unreadable"))) {
            core::platform::CopyResult result;
            result.status = core::platform::CopyStatus::ReadFailed;
            result.detail = QString::fromLatin1(kNoAccess);
            return result;
        }
        // Long enough for all the pictures of a scene.
        const int ms = source.contains(QStringLiteral("довгий")) ? 150 : 40;
        return LocalTransferFileSystem::copyFile(source, target, [&onBlock, ms](qint64 bytes) {
            QThread::msleep(ms);
            return onBlock(bytes);
        });
    }

private:
    static constexpr char kNoAccess[] = "Access is denied.";
    static constexpr char kInUse[] = "Open in another program.";
    QString m_trash;
};

// Starts nothing: remembers what it was asked to open, and has no program for ".xyz".
class ShotsLauncher : public core::platform::DefaultAppLauncher
{
public:
    core::platform::OpenResult openPath(const QString &path) override
    {
        const std::lock_guard lock(m_mutex);
        m_names << QFileInfo(path).fileName();
        if (path.endsWith(QLatin1String(".xyz")))
            return {core::platform::OpenStatus::NoProgram};
        return {};
    }
    QStringList take()
    {
        const std::lock_guard lock(m_mutex);
        return std::exchange(m_names, {});
    }

private:
    std::mutex m_mutex;
    QStringList m_names;
};

std::shared_ptr<ShotsLauncher> shotsLauncher()
{
    static const auto launcher = std::make_shared<ShotsLauncher>();
    return launcher;
}

// ---------------------------------------------------------------- measurement

class TransferProbe : public QObject
{
public:
    TransferProbe(MainWindow &window, core::TransferQueue &queue, const QString &logPath)
        : QObject(&window)
        , m_queue(queue)
        , m_log(logPath)
        , m_keep(qEnvironmentVariableIsSet("DUO_TRANSFER_PROBE_KEEP"))
    {
        if (!m_log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("transfer probe: cannot write %s", qPrintable(logPath));
        runAfterFirstPaint(window, [this] { QTimer::singleShot(500, this, [this] { start(); }); });
    }

private:
    void start()
    {
        const QString source = qEnvironmentVariable("DUO_TRANSFER_PROBE_SOURCE");
        const QString target = qEnvironmentVariable("DUO_TRANSFER_PROBE_TARGET");
        connect(&m_queue, &core::TransferQueue::taskFinished, this, [this](quint64 id) {
            if (id == m_id)
                finish();
        });
        // When the counting pass ended (to the queue's notification, about 0.1 s).
        connect(&m_queue, &core::TransferQueue::changed, this, [this] {
            const auto task = m_queue.task(m_id);
            if (m_countedMs < 0 && task && !task->counting) {
                m_countedMs = m_clock.elapsed();
                log(QStringLiteral("counted ms %1 files %2").arg(m_countedMs).arg(task->totalFiles));
            }
        });
        m_tick.setTimerType(Qt::PreciseTimer);
        m_tick.setInterval(10);
        connect(&m_tick, &QTimer::timeout, this, [this] {
            const qint64 gap = m_gapClock.restart();
            m_longestGap = std::max(m_longestGap, gap);
            if (gap > 50)
                ++m_gapsOver50;
            if (gap > 16)
                ++m_gapsOver16;
            ++m_ticks;
        });
        m_clock.start();
        m_gapClock.start();
        m_tick.start();
        m_id = m_queue.add(core::TransferKind::Copy, {source}, target);
        log(QStringLiteral("started %1 -> %2").arg(source, target));
    }

    void finish()
    {
        m_tick.stop();
        const qint64 ms = m_clock.elapsed();
        const auto task = m_queue.task(m_id);
        const qint64 bytes = task ? task->doneBytes : 0;
        log(QStringLiteral("done ms %1 files %2 copied %3 bytes %4 MBps %5 failures %6")
                .arg(ms)
                .arg(task ? task->totalFiles : 0)
                .arg(task ? task->copiedFiles : 0)
                .arg(bytes)
                .arg(ms > 0 ? static_cast<double>(bytes) / 1048576.0 / (static_cast<double>(ms) / 1000.0) : 0.0, 0, 'f', 1)
                .arg(task ? task->failures.size() : -1));
        log(QStringLiteral("ui ticks %1 longest_gap_ms %2 gaps_over16 %3 gaps_over50 %4 notifications %5")
                .arg(m_ticks)
                .arg(m_longestGap)
                .arg(m_gapsOver16)
                .arg(m_gapsOver50)
                .arg(m_queue.notificationCount()));
        m_log.flush();
        if (!m_keep)
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
    }

    qint64 m_countedMs = -1;

    void log(const QString &line)
    {
        QTextStream(&m_log) << line << '\n';
        m_log.flush();
    }

    core::TransferQueue &m_queue;
    QFile m_log;
    bool m_keep = false;
    quint64 m_id = 0;
    QTimer m_tick;
    QElapsedTimer m_clock;
    QElapsedTimer m_gapClock;
    qint64 m_longestGap = 0;
    int m_gapsOver16 = 0;
    int m_gapsOver50 = 0;
    int m_ticks = 0;
};

// ---------------------------------------------------------------- screenshots

// The scenes of task 021, one after the other, each step waiting in its own event loop.
class TransferShots : public QObject
{
public:
    TransferShots(MainWindow &window, core::TransferQueue &queue, core::WindowLayoutState &state,
                  const QString &folder)
        : QObject(&window)
        , m_window(window)
        , m_queue(queue)
        , m_state(state)
        , m_folder(folder)
        , m_data(qEnvironmentVariable("DUO_TRANSFER_SHOTS_DATA"))
    {
        QDir().mkpath(m_folder);
        m_theme = qEnvironmentVariable("DUO_TRANSFER_SHOTS_THEME", QStringLiteral("dark"));
        state.setTheme(m_theme == QLatin1String("light") ? core::ThemeChoice::Light : core::ThemeChoice::Dark);
        runAfterFirstPaint(window, [this] { QTimer::singleShot(1000, this, [this] { run(); }); });
    }

private:
    using Outcome = core::ConflictOutcome;
    using State = TransferTexts::State;

    void run()
    {
        // Nothing was clicked yet (task 027).
        check(QStringLiteral("at the start the keyboard is in the list of the active pane"),
              m_window.focusWidget() == m_window.pane(m_state.activePane())->currentView());
        m_window.showNormal();
        m_window.resize(core::minimumWindowSize());
        QDir().mkpath(path("Фото"));
        QDir().mkpath(path("Резерв"));
        m_window.pane(core::PaneSide::Left)->openFolder(m_data); // only the scenes' own names
        m_window.pane(core::PaneSide::Right)->openFolder(path("Резерв"));
        wait(800);
        m_barHeight = message()->height();
        if (qEnvironmentVariable("DUO_TRANSFER_SHOTS_SCENES") == QLatin1String("actions")) {
            renameScenes();
            newFolderScenes();
            deleteScenes();
            m_queue.cancelAllAndWait();
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            return;
        }
        if (qEnvironmentVariable("DUO_TRANSFER_SHOTS_SCENES") == QLatin1String("selection")) {
            selectionScenes();
            m_queue.cancelAllAndWait();
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            return;
        }
        if (qEnvironmentVariable("DUO_TRANSFER_SHOTS_SCENES") == QLatin1String("status")) {
            mockupScenes();
            m_queue.cancelAllAndWait();
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            return;
        }
        if (qEnvironmentVariable("DUO_TRANSFER_SHOTS_SCENES") == QLatin1String("undo")) {
            undoScenes();
            m_queue.cancelAllAndWait();
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            return;
        }
        if (qEnvironmentVariable("DUO_TRANSFER_SHOTS_SCENES") == QLatin1String("clipboard")) {
            clipboardScenes();
            m_queue.cancelAllAndWait();
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            return;
        }
        if (qEnvironmentVariable("DUO_TRANSFER_SHOTS_SCENES") == QLatin1String("open")) {
            newFileScenes();
            openScenes();
            m_queue.cancelAllAndWait();
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            return;
        }
        statusShot(QStringLiteral("ready"), State::Idle);
        photographer();
        backup();
        noTrash();
        oneFile();
        severalFolders();
        severalRows();
        results();
        sameKeyManyTimes();
        check(QStringLiteral("status bar: every state seen"), m_states.size() == 5);
        m_queue.cancelAllAndWait(); // no "transfers are running" question on exit
        QTimer::singleShot(200, qApp, &QCoreApplication::quit);
    }

    // ---- The scenes

    // 3.1: "Маки/9.12.2026" into "Мальви", where "9.12.2026" has other photos.
    void photographer()
    {
        const quint64 id = addPhotos(QStringLiteral("a"), QStringLiteral("Мальви"));
        QuestionCard *card = waitForCard(id);
        if (!card)
            return;
        check(QStringLiteral("3.1: the buttons"),
              buttons(card) == QList{Outcome::Existing, Outcome::Incoming, Outcome::Both, Outcome::Separate});
        check(QStringLiteral("3.1: nothing goes in before the answer"), files(path("a/Мальви/9.12.2026")) == 20);
        shoot(QStringLiteral("01-card-folder"));
        card->setFocus();
        sendKey(card, Qt::Key_Return);
        wait(300);
        check(QStringLiteral("Enter does nothing"), m_queue.task(id) && m_queue.task(id)->question);

        // The toggle hides it; the status bar still says why, and the toggle brings it back.
        sendClick(message()->toggle());
        check(QStringLiteral("the toggle hides the panel, the question stays"),
              !panel()->isVisible() && message()->status().state == State::Waiting);
        statusShot(QStringLiteral("waiting"), State::Waiting);
        wait(400);
        check(QStringLiteral("a hidden question does not open the panel again"), !panel()->isVisible());
        sendClick(message()->toggle());
        wait(200);
        check(QStringLiteral("the toggle brings the panel back"), panel()->isVisible() && inView(panel()->row(id)));

        // The lists open in windows: the panel keeps its height.
        const int height = panel()->height();
        panel()->openNewNames(id);
        wait(300);
        NewNamesWindow *names = panel()->newNames(id);
        check(QStringLiteral("new names: a window with 30 names, the panel as high as before"),
              names && names->list()->model()->rowCount() == 30 && panel()->height() == height);
        shootWindow(QStringLiteral("02-new-names"), names);
        names->close();
        wait(100);
        check(QStringLiteral("new names closed: the same height"), panel()->height() == height);

        panel()->openConflictList(id);
        wait(300);
        ConflictListWindow *list = panel()->conflictList(id);
        check(QStringLiteral("conflict list: 20 rows, not modal, “Готово” on, the panel as high as before"),
              list && !list->isModal() && list->model()->rowCount() == 20 && list->doneButton()->isEnabled()
                  && panel()->height() == height);
        if (!list)
            return;
        clickCell(list, 0, core::ConflictListModel::ReplaceColumn);
        clickCell(list, 0, core::ConflictListModel::SkipColumn);
        check(QStringLiteral("conflict list: one mark per row"),
              list->model()->counts().marked() == 1 && list->model()->counts().skip == 1);
        clickCell(list, 0, core::ConflictListModel::SkipColumn);
        check(QStringLiteral("conflict list: a second click clears"), list->model()->counts().marked() == 0);
        clickHeader(list, core::ConflictListModel::BothColumn);
        check(QStringLiteral("conflict list: a header marks every row"), list->model()->counts().both == 20);
        clickHeader(list, core::ConflictListModel::BothColumn);
        check(QStringLiteral("conflict list: again clears them"), list->model()->counts().marked() == 0);
        for (const int row : {0, 2, 3})
            clickCell(list, row, core::ConflictListModel::ReplaceColumn);
        for (const int row : {1, 5})
            clickCell(list, row, core::ConflictListModel::SkipColumn);
        wait(100);
        shootWindow(QStringLiteral("03-conflict-list"), list);
        list->filter()->setText(QStringLiteral("1.png"));
        check(QStringLiteral("conflict list: the filter keeps the marks"),
              list->model()->rowCount() == 2 && list->model()->counts().marked() == 5,
              QString::number(list->model()->rowCount()));
        sendKey(list->filter(), Qt::Key_Return);
        check(QStringLiteral("conflict list: Enter in the filter does nothing"), list->isVisible());
        list->filter()->clear();
        list->resize(930, 500);
        list->doneButton()->click();
        wait(300);
        check(QStringLiteral("conflict list: “Готово” closes it, its size is kept"),
              !panel()->conflictList(id) && m_state.windowSize(QStringLiteral("conflictList")) == QSize(930, 500),
              QStringLiteral("%1x%2").arg(m_state.windowSize(QStringLiteral("conflictList")).width())
                  .arg(m_state.windowSize(QStringLiteral("conflictList")).height()));
        check(QStringLiteral("the card has the marks"), core::countMarks(card->marks()).marked() == 5);
        shoot(QStringLiteral("04-card-marked"));

        // Cancel in the list drops what was changed there.
        panel()->openConflictList(id);
        wait(200);
        list = panel()->conflictList(id);
        if (list) {
            clickHeader(list, core::ConflictListModel::SkipColumn);
            list->close();
        }
        wait(200);
        check(QStringLiteral("closing the list keeps the old marks"), core::countMarks(card->marks()).marked() == 5);

        // Every row marked: one button.
        QList<core::KeepVersions> all = card->marks();
        for (core::KeepVersions &row : all) {
            if (!row.marked())
                row = core::versionsFor(core::ConflictMark::Both);
        }
        const QList<core::KeepVersions> five = card->marks();
        card->setMarks(all);
        wait(200);
        check(QStringLiteral("all marked: one button"), buttons(card) == QList{Outcome::PerFile});
        shoot(QStringLiteral("05-card-all-marked"));
        card->setMarks(five);
        wait(200);

        panel()->openConflictList(id);
        wait(100);
        card->button(Outcome::Existing)->click();
        check(QStringLiteral("the card closes at once"), !card->isVisible());
        wait(50);
        check(QStringLiteral("its list window closes too"), !panel()->conflictList(id));
        waitFor([this, id] { return finished(id); });
        wait(300);
        const auto done = m_queue.task(id);
        check(QStringLiteral("marked rows as marked, the rest skipped"),
              done && done->doneObjects() == 33 && done->group(core::ResultGroup::ReplacedToTrash).objects() == 3
                  && done->group(core::ResultGroup::KeptExisting).objects() == 17,
              done ? TransferTexts::result(*done) : QString());
        check(QStringLiteral("the panel the program opened closes by itself"), !panel()->isVisible());
        statusShot(QStringLiteral("finished-details"), State::Done);
        check(QStringLiteral("three groups: “Подробиці” in the status bar, no toggle for one task"),
              message()->detailsLink()->isVisible() && !message()->toggle()->isVisible());
        shoot(QStringLiteral("06-finished"));
        message()->detailsLink()->click();
        wait(300);
        DetailsWindow *details = panel()->details(id);
        check(QStringLiteral("details: a window, the panel stays closed"), details && !panel()->isVisible());
        if (details) {
            details->tree()->expand(details->tree()->model()->index(1, 0));
            wait(200);
            shootWindow(QStringLiteral("07-details"), details);
            check(QStringLiteral("details: three groups"), details->tree()->model()->rowCount() == 3);
        }
        reset();
    }

    // 3.2: a backup with the same, changed and new files.
    void backup()
    {
        for (int i = 0; i < 500; ++i) {
            const QString name = QStringLiteral("Фото/%1/IMG_%2.jpg").arg(i % 11).arg(5000 + i);
            writeTimed(path("Знімки/") + name, 900, older());
            writeTimed(path("Знімки/Резерв/") + name, 900, older());
        }
        for (int i = 0; i < 12; ++i) {
            const QString name = QStringLiteral("Фото/0/IMG_%1.jpg").arg(2040 + i);
            writeTimed(path("Знімки/") + name, 2500 + 100 * (i % 3), i < 3 ? older() : newer());
            writeTimed(path("Знімки/Резерв/") + name, 2600, i < 3 ? newer() : older());
        }
        for (int i = 0; i < 40; ++i)
            writeTimed(path("Знімки/Фото/1/IMG_%1.jpg").arg(3001 + i), 1800, newer());
        const quint64 id = m_queue.add(core::TransferKind::Copy, {path("Знімки/Фото")}, path("Знімки/Резерв"));
        QuestionCard *card = waitForCard(id);
        if (!card)
            return;
        check(QStringLiteral("3.2: the buttons"),
              buttons(card) == QList{Outcome::Existing, Outcome::Incoming, Outcome::Both, Outcome::Newer});
        shoot(QStringLiteral("08-card-backup"));
        card->button(Outcome::Newer)->click();
        waitFor([this, id] { return finished(id); });
        const auto done = m_queue.task(id);
        check(QStringLiteral("3.2: 40 new, 9 older replaced"),
              done && done->doneObjects() == 49
                  && done->group(core::ResultGroup::ReplacedOlderToTrash).objects() == 9
                  && done->group(core::ResultGroup::ExistingNewer).objects() == 3,
              done ? TransferTexts::result(*done) : QString());
        reset();
    }

    // 3.7: the same as 3.1 on a removable disk without a Trash.
    void noTrash()
    {
        const quint64 id = addPhotos(QStringLiteral("no-trash"), QStringLiteral("Мальви"));
        QuestionCard *card = waitForCard(id);
        if (!card)
            return;
        bool said = false;
        for (const QLabel *label : card->findChildren<QLabel *>())
            said = said || label->text().contains(QLatin1String("<b style=\"color:"));
        check(QStringLiteral("3.7: “for good” in bold"), said);
        shoot(QStringLiteral("09-card-no-trash"));
        card->setFocus();
        sendKey(card, Qt::Key_Escape);
        waitFor([this, id] { return finished(id); });
        check(QStringLiteral("Escape on the card cancels the task, nothing changes"),
              files(path("no-trash/Мальви/9.12.2026")) == 20 && !panel()->isVisible(), message()->shownText());
        reset();
    }

    void oneFile()
    {
        writeTimed(path("c/Завантаження/звіт.pdf"), 1200 * 1024, newer());
        writeTimed(path("c/Documents/звіт.pdf"), 1100 * 1024, older());
        const quint64 id =
            m_queue.add(core::TransferKind::Copy, {path("c/Завантаження/звіт.pdf")}, path("c/Documents"));
        QuestionCard *card = waitForCard(id);
        if (!card)
            return;
        check(QStringLiteral("one file: the buttons"),
              buttons(card) == QList{Outcome::Existing, Outcome::Incoming, Outcome::Both});
        shoot(QStringLiteral("10-card-one-file"));
        card->button(Outcome::Both)->click();
        waitFor([this, id] { return finished(id); });
        check(QStringLiteral("one file: both are there"),
              QFileInfo(path("c/Documents/звіт.pdf")).size() == 1100 * 1024
                  && QFileInfo(path("c/Documents/звіт (2).pdf")).size() == 1200 * 1024);
        reset();
    }

    // Several folders: one card, the list grouped by folder.
    void severalFolders()
    {
        QStringList sources;
        for (const QString &folder : {QStringLiteral("Травень"), QStringLiteral("Червень")}) {
            for (int i = 1; i <= 4; ++i) {
                writeTimed(path("d/Звіти/%1/звіт %2.pdf").arg(folder).arg(i), 3000, newer());
                writeTimed(path("d/Архів/%1/звіт %2.pdf").arg(folder).arg(i), 3100, older());
            }
            sources << path("d/Звіти/") + folder;
        }
        const quint64 id = m_queue.add(core::TransferKind::Move, sources, path("d/Архів"));
        if (!waitForCard(id))
            return;
        shoot(QStringLiteral("11-card-folders"));
        panel()->openConflictList(id);
        wait(300);
        ConflictListWindow *list = panel()->conflictList(id);
        check(QStringLiteral("several folders: a heading for each"), list && list->model()->rowCount() == 10);
        shootWindow(QStringLiteral("12-conflict-list-folders"), list);
        m_queue.cancel(id);
        waitFor([this, id] { return finished(id); });
        wait(300);
        check(QStringLiteral("a cancelled task closes its windows and its panel"),
              !panel()->conflictList(id) && !panel()->isVisible());
        reset();
    }

    // Running, queued behind it, and of the three finished ones the two that failed: four rows.
    void severalRows()
    {
        QStringList shots;
        for (int i = 0; i < 25; ++i) {
            const QString name = QStringLiteral("знімок %1.jpg").arg(i);
            writeTimed(path("e/Нові знімки/") + name, 120 * 1024, newer());
            if (i < 11)
                writeTimed(path("e/Тюльпани/") + name, 120 * 1024, newer());
            shots << path("e/Нові знімки/") + name;
        }
        for (int i = 0; i < 9; ++i)
            writeTimed(path("e/Робота/Договори/%1%2.docx")
                           .arg(i < 2 ? QStringLiteral("unreadable-договір ") : QStringLiteral("лист "))
                           .arg(i),
                       50 * 1024, newer());
        QDir().mkpath(path("e/Флешка"));
        QDir().mkpath(path("e/Флешка-копія/Флешка-копія"));
        QDir().mkpath(path("e/Архів"));
        for (int i = 0; i < 4; ++i)
            writeTimed(path("e/Відео/Літо/фільм %1.mp4").arg(i), 30 * 1024 * 1024, newer());
        for (int i = 0; i < 5; ++i)
            writeTimed(path("e/Telegram Desktop/Архіви/файл %1.zip").arg(i), 40 * 1024, newer());

        const quint64 done = m_queue.add(core::TransferKind::Copy, shots, path("e/Тюльпани"));
        waitFor([this, done] { return finished(done); });
        const quint64 failed = m_queue.add(core::TransferKind::Copy, {path("e/Робота/Договори")}, path("e/Флешка"));
        waitFor([this, failed] { return finished(failed); });
        const auto failedTask = m_queue.task(failed);
        check(QStringLiteral("a failure: the reason in words"),
              failedTask && failedTask->failures.size() == 2 && !TransferTexts::failureReasons(*failedTask, false).isEmpty()
                  && failedTask->canRetry(),
              failedTask ? TransferTexts::result(*failedTask) : QString());
        statusShot(QStringLiteral("failed-objects"), State::Failed);
        check(QStringLiteral("no access: “Повторити”"), message()->retryLink()->isVisible());
        TextLink *retry = message()->retryLink();
        const bool under = retry->testAttribute(Qt::WA_UnderMouse);
        retry->setAttribute(Qt::WA_UnderMouse, false);
        const QColor still = retry->color();
        retry->setAttribute(Qt::WA_UnderMouse, true);
        const QColor hot = retry->color();
        retry->setAttribute(Qt::WA_UnderMouse, under);
        check(QStringLiteral("no access: the link has the colour of the text, blue under the mouse"),
              still == message()->palette().color(QPalette::WindowText)
                  && hot == message()->palette().color(QPalette::Active, QPalette::Accent),
              still.name() + QLatin1Char(' ') + hot.name());
        const quint64 notStarted =
            m_queue.add(core::TransferKind::Copy, {path("e/Флешка-копія")}, path("e/Флешка-копія/Флешка-копія"));
        waitFor([this, notStarted] { return finished(notStarted); });
        wait(300);
        statusShot(QStringLiteral("not-started"), State::Failed);
        check(QStringLiteral("a failure does not open the panel"), !panel()->isVisible());
        check(QStringLiteral("both failed tasks have a row and nothing else, so the toggle is there"),
              panel()->rows().size() == 2 && panel()->row(failed) && panel()->row(notStarted)
                  && message()->toggle()->isVisible());
        check(QStringLiteral("into itself: no “Повторити”, no progress line"),
              !message()->retryLink()->isVisible() && panel()->row(notStarted)
                  && panel()->row(notStarted)->bar()->isHidden());

        const quint64 running = m_queue.add(core::TransferKind::Copy, {path("e/Відео/Літо")}, path("e/Архів"));
        const quint64 queued = m_queue.add(core::TransferKind::Move, {path("e/Telegram Desktop/Архіви")}, path("e/Архів"));
        waitFor([this, running] {
            const auto task = m_queue.task(running);
            return task && TransferTexts::percent(*task) >= 25;
        });
        const auto waiting = m_queue.task(queued);
        check(QStringLiteral("queued behind the same folders"), waiting && waiting->waitsForFolders);
        check(QStringLiteral("progress does not open the panel, the toggle is there"),
              !panel()->isVisible() && message()->toggle()->isVisible());
        sendClick(message()->toggle());
        wait(200);
        QSet<int> lengths;
        for (const TransferRow *row : panel()->rows()) {
            if (!row->bar()->isHidden())
                lengths << row->bar()->width();
        }
        check(QStringLiteral("four rows, bars of one length"), panel()->rows().size() == 4 && lengths.size() == 1,
              QStringLiteral("%1 rows").arg(panel()->rows().size()));
        shoot(QStringLiteral("13-rows"));
        sendClick(message()->toggle());
        wait(300);
        check(QStringLiteral("the toggle: the panel closes, the work goes on"),
              !panel()->isVisible() && m_queue.activeTaskCount() == 2);
        statusShot(QStringLiteral("running"), State::Running);
        m_queue.cancelAllAndWait();
        wait(300);
        reset();
    }

    // The result of a task that ended well waits for the next click or key.
    void results()
    {
        writeTimed(path("f/Листи/лист.txt"), 2000, newer());
        QDir().mkpath(path("f/Копія"));
        m_window.activateWindow();
        const quint64 id = m_queue.add(core::TransferKind::Copy, {path("f/Листи")}, path("f/Копія"));
        waitFor([this, id] { return finished(id); });
        wait(200);
        statusShot(QStringLiteral("finished"), State::Done);
        check(QStringLiteral("nothing to look at: no links, no toggle"),
              !message()->detailsLink()->isVisible() && !message()->retryLink()->isVisible()
                  && !message()->toggle()->isVisible());
        QWidget *list = m_window.pane(core::PaneSide::Left)->listView();
        if (m_window.isActiveWindow()) {
            sendKey(list, Qt::Key_Down);
            check(QStringLiteral("a key before 1.5 s: the result stays"), message()->showsResult());
            wait(StatusMessage::kResultMinMs + 200);
            sendKey(list, Qt::Key_Down);
            wait(200);
            check(QStringLiteral("the next key: the bar is empty"),
                  message()->status().state == State::Idle && message()->shownText().isEmpty());
        } else {
            log(QStringLiteral("SKIP the result and the next key: another program is in front"));
        }
        reset();
    }

    // F5 eight times on the same selection: one task, and the status bar says so.
    void sameKeyManyTimes()
    {
        for (int i = 0; i < 20; ++i)
            writeTimed(path("g/F5/Пачка/лист %1.txt").arg(i), 300 * 1024, newer());
        QDir().mkpath(path("g/F5 ціль"));
        PaneWidget *left = m_window.pane(core::PaneSide::Left);
        left->openFolder(path("g/F5"));
        left->selectNamesWhenShown({QStringLiteral("Пачка")});
        m_window.pane(core::PaneSide::Right)->openFolder(path("g/F5 ціль"));
        left->listView()->setFocus();
        wait(1500);
        for (int i = 0; i < 8; ++i)
            sendKey(left->listView(), Qt::Key_F5);
        check(QStringLiteral("F5 eight times: one task"), m_queue.tasks().size() == 1,
              QString::number(m_queue.tasks().size()));
        check(QStringLiteral("status bar: already in the queue"),
              message()->shownText() == MainWindow::tr("This copy is already in the queue"), message()->shownText());
        checkBarHeight(QStringLiteral("notice"));
        m_queue.cancelAllAndWait();
        wait(300);
        reset();
    }

    // ---- Task 022

    PaneWidget *left() const { return m_window.pane(core::PaneSide::Left); }
    QString currentName() const
    {
        return left()->currentView()->currentIndex().data(core::FileListModel::FullNameRole).toString();
    }
    void showIn(const QString &folder, const QString &name)
    {
        m_state.setActivePane(core::PaneSide::Left); // also while another program is in front
        left()->openFolder(folder);
        left()->selectNamesWhenShown({name});
        left()->currentView()->setFocus();
        waitFor([this, name] { return currentName() == name; });
    }
    void shootNotice(const QString &name, const QString &text)
    {
        check(QStringLiteral("status bar: ") + name, message()->shownText() == text, message()->shownText());
        checkBarHeight(name);
        save(QStringLiteral("status-") + name, message());
    }
    bool errorInView(const RenameEditor *editor) const
    {
        return !editor->error().isEmpty()
               && editor->parentWidget()->rect().contains(editor->errorLine()->geometry())
               && editor->parentWidget()->rect().contains(editor->geometry());
    }

    void renameScenes()
    {
        const QString folder = path("Документи");
        for (const char *name : {"Договір.docx", "Кошторис.xlsx", "Лист.txt", "Нотатки.txt", "План.pdf"})
            writeTimed(QDir(folder).filePath(QString::fromUtf8(name)), 2000, newer());
        QDir().mkpath(QDir(folder).filePath(QStringLiteral("Архів.2025")));
        showIn(folder, QStringLiteral("Лист.txt"));
        sendKey(left()->currentView(), Qt::Key_F2);
        wait(100);
        RenameEditor *editor = left()->renameEditor();
        check(QStringLiteral("F2: the editor, the name without its extension selected"),
              editor && editor->selectedText() == QStringLiteral("Лист"));
        if (!editor)
            return;
        shoot(QStringLiteral("01-rename"));
        editor->setText(QStringLiteral("Нотатки.txt"));
        wait(100);
        check(QStringLiteral("a taken name: the red line, wholly in view"), errorInView(editor), editor->error());
        shoot(QStringLiteral("02-rename-taken"));
        sendKey(editor, Qt::Key_Return);
        check(QStringLiteral("a wrong name: Enter does nothing"),
              left()->renameEditor() == editor && QFile::exists(folder + QStringLiteral("/Лист.txt")));
        editor->setText(QString());
        check(QStringLiteral("an empty name: the red line"), !editor->error().isEmpty(), editor->error());
        sendKey(editor, Qt::Key_Escape);
        wait(200);
        check(QStringLiteral("Escape: nothing changed, the keyboard is in the list"),
              !left()->renameEditor() && QFile::exists(folder + QStringLiteral("/Лист.txt"))
                  && m_window.focusWidget() == left()->currentView());

        sendKey(left()->currentView(), Qt::Key_F2);
        left()->renameEditor()->setText(QStringLiteral("Я лист.txt"));
        sendKey(left()->renameEditor(), Qt::Key_Return);
        waitFor([this] { return currentName() == QStringLiteral("Я лист.txt"); });
        check(QStringLiteral("Enter: renamed, still the selected item"),
              currentName() == QStringLiteral("Я лист.txt") && QFile::exists(folder + QStringLiteral("/Я лист.txt")));
        shootNotice(QStringLiteral("renamed"),
                    FileActionTexts::renamed(QStringLiteral("Лист.txt"), QStringLiteral("Я лист.txt")));

        // A click elsewhere finishes it too; only the case changes.
        sendKey(left()->currentView(), Qt::Key_F2);
        left()->renameEditor()->setText(QStringLiteral("я Лист.txt"));
        sendClick(m_window.pane(core::PaneSide::Right)->listView()->viewport(), {20, 100});
        wait(500);
        check(QStringLiteral("a click elsewhere renames; only the case"),
              !left()->renameEditor() && QDir(folder).entryList(QDir::Files).contains(QStringLiteral("я Лист.txt")));

        // A folder: its whole name. Then the slow second click.
        showIn(folder, QStringLiteral("Архів.2025"));
        sendKey(left()->currentView(), Qt::Key_F2);
        check(QStringLiteral("a folder: the whole name selected"),
              left()->renameEditor() && left()->renameEditor()->selectedText() == QStringLiteral("Архів.2025"));
        if (left()->renameEditor())
            left()->renameEditor()->finish();
        showIn(folder, QStringLiteral("План.pdf"));
        if (m_window.isActiveWindow()) {
            wait(QApplication::doubleClickInterval() + 100);
            const QPoint at = left()->listView()->nameTextRect(left()->listView()->currentIndex()).center();
            sendClick(left()->listView()->viewport(), at);
            check(QStringLiteral("slow click: not before the double-click time"), !left()->renameEditor());
            wait(QApplication::doubleClickInterval() + 200);
            check(QStringLiteral("slow click on the name: the editor"), left()->renameEditor());
            left()->finishRename();
            showIn(folder, QStringLiteral("Договір.docx"));
            wait(QApplication::doubleClickInterval() + 100);
            const QModelIndex other = left()->listView()->indexBelow(left()->listView()->currentIndex());
            sendClick(left()->listView()->viewport(), left()->listView()->nameTextRect(other).center());
            wait(QApplication::doubleClickInterval() + 200);
            check(QStringLiteral("the first click on another name only selects it"), !left()->renameEditor());
        } else {
            log(QStringLiteral("SKIP the slow click: another program is in front"));
        }

        // The icons.
        m_state.setActiveTabViewMode(core::PaneSide::Left, core::ViewMode::Icons);
        wait(500);
        showIn(folder, QStringLiteral("План.pdf"));
        sendKey(left()->currentView(), Qt::Key_F2);
        wait(100);
        editor = left()->renameEditor();
        check(QStringLiteral("icons: F2 opens the editor"), editor);
        if (editor) {
            editor->setText(QStringLiteral("Нотатки.txt"));
            wait(100);
            check(QStringLiteral("icons: the red line wholly in view"), errorInView(editor), editor->error());
            shoot(QStringLiteral("03-rename-icons"));
            editor->finish();
        }
        m_state.setActiveTabViewMode(core::PaneSide::Left, core::ViewMode::Table);
        wait(300);
    }

    void newFolderScenes()
    {
        const QString folder = path("Документи");
        showIn(folder, QStringLiteral("План.pdf"));
        const QString name = FileActionTexts::newItemName(FileAction::NewFolder);
        sendKey(left()->currentView(), Qt::Key_F7);
        waitFor([this] { return left()->renameEditor() != nullptr; });
        check(QStringLiteral("F7: created, selected, the editor open"),
              left()->renameEditor() && currentName() == name && QFileInfo(QDir(folder).filePath(name)).isDir()
                  && left()->renameEditor()->selectedText() == name);
        shoot(QStringLiteral("04-new-folder"));
        shootNotice(QStringLiteral("folder-created"), FileActionTexts::created(name, true));
        if (left()->renameEditor())
            sendKey(left()->renameEditor(), Qt::Key_Escape);
        check(QStringLiteral("Escape keeps the folder"), QFileInfo(QDir(folder).filePath(name)).isDir());
        wait(300);
        sendKey(left()->currentView(), Qt::Key_F7);
        waitFor([this] { return left()->renameEditor() != nullptr; });
        check(QStringLiteral("F7 again: the next number"), currentName() == name + QStringLiteral(" (2)"), currentName());
        if (left()->renameEditor()) {
            left()->renameEditor()->setText(QStringLiteral("Рахунки"));
            sendKey(left()->renameEditor(), Qt::Key_Return);
        }
        waitFor([this] { return currentName() == QStringLiteral("Рахунки"); });
        check(QStringLiteral("Enter: the typed name"), QFileInfo(QDir(folder).filePath(QStringLiteral("Рахунки"))).isDir());
    }

    void deleteScenes()
    {
        const QString folder = path("Документи");
        showIn(folder, QStringLiteral("План.pdf"));
        sendKey(left()->currentView(), Qt::Key_Delete);
        waitFor([folder] { return !QFile::exists(folder + QStringLiteral("/План.pdf")); });
        wait(400);
        check(QStringLiteral("Delete: no question, no panel"), !m_window.deleteQuestion() && !panel()->isVisible());
        shootNotice(QStringLiteral("deleted"),
                    TransferTexts::tr("Moved “%1” to the Trash from “%2”")
                        .arg(QStringLiteral("План.pdf"), QStringLiteral("Документи")));
        reset();

        // The row: one folder and 120 files.
        QStringList paths{path("Маки/повільно")};
        writeTimed(path("Маки/повільно/a.txt"), 100, newer());
        for (int i = 1; i <= 120; ++i) {
            paths << path("Маки/повільно %1.jpg").arg(i);
            writeTimed(paths.last(), 1000, newer());
        }
        left()->openFolder(path("Маки"));
        wait(500);
        const quint64 id = m_queue.addDelete(paths, false);
        wait(2600); // the list follows within 2 seconds
        shoot(QStringLiteral("05-delete-row"));
        check(QStringLiteral("the delete is still at work in the picture"), !finished(id));
        statusShot(QStringLiteral("deleting"), State::Running);
        waitFor([this, id] { return finished(id); });
        wait(300);
        statusShot(QStringLiteral("deleted-many"), State::Done);
        reset();

        // Open in another program.
        writeTimed(path("Звіти/звіт.pdf"), 1000, newer());
        showIn(path("Звіти"), QStringLiteral("звіт.pdf"));
        sendKey(left()->currentView(), Qt::Key_Delete);
        waitFor([this] { return message()->retryLink()->isVisible(); });
        check(QStringLiteral("in use: the reason and “Повторити”"), QFile::exists(path("Звіти/звіт.pdf")), message()->shownText());
        checkBarHeight(QStringLiteral("not deleted"));
        shoot(QStringLiteral("06-not-deleted"));
        reset();

        // A disk without a Trash.
        for (const char *name : {"no-trash/a.txt", "no-trash/Фото/b.txt", "no-trash/c.txt"})
            writeTimed(path(name), 1000, newer());
        showIn(path("no-trash"), QStringLiteral("a.txt"));
        sendKey(left()->currentView(), Qt::Key_Delete);
        wait(400);
        DeleteQuestion *question = m_window.deleteQuestion();
        check(QStringLiteral("no Trash: the question, no default button"),
              question && !question->deleteButton()->isDefault() && !question->cancelButton()->isDefault()
                  && !question->deleteButton()->autoDefault() && !question->cancelButton()->autoDefault());
        if (!question)
            return;
        shootWindow(QStringLiteral("07-question-no-trash"), question);
        question->checkBox()->click();
        shootWindow(QStringLiteral("07-question-checked"), question);
        for (QWidget *target : {static_cast<QWidget *>(question), static_cast<QWidget *>(question->deleteButton())})
            sendKey(target, Qt::Key_Return);
        check(QStringLiteral("Enter does nothing"), question->isVisible() && QFile::exists(path("no-trash/a.txt")));
        sendKey(question, Qt::Key_Escape);
        wait(300);
        check(QStringLiteral("Escape: nothing deleted"), !m_window.deleteQuestion() && QFile::exists(path("no-trash/a.txt")));
        sendKey(left()->currentView(), Qt::Key_Delete);
        wait(300);
        check(QStringLiteral("a tick with Escape does not count: it asks again"), m_window.deleteQuestion());
        if (m_window.deleteQuestion())
            m_window.deleteQuestion()->deleteButton()->click();
        waitFor([this] { return !QFile::exists(path("no-trash/a.txt")); });
        wait(300);
        check(QStringLiteral("deleted for good"), !QFile::exists(path("no-trash/a.txt")), message()->shownText());
        save(QStringLiteral("status-deleted-for-good"), message());
        reset();

        // Two of four do not fit in the Trash (task 028).
        const auto inSmall = [this](const char *name) { return path("small-trash/") + QString::fromUtf8(name); };
        writeTimed(inSmall("Відео.mp4"), 9000, newer());
        writeTimed(inSmall("Архів.zip"), 9000, newer());
        writeTimed(inSmall("a.txt"), 100, newer());
        writeTimed(inSmall("b.txt"), 100, newer());
        showIn(path("small-trash"), QStringLiteral("a.txt"));
        for (const bool agree : {false, true}) {
            rows()->selectAllRows();
            sendKey(left()->currentView(), Qt::Key_Delete);
            waitFor([this] { return m_window.deleteQuestion() != nullptr; });
            check(QStringLiteral("too large for the Trash: the question, nothing has gone"),
                  m_window.deleteQuestion() && QFile::exists(inSmall("a.txt")) && QFile::exists(inSmall("Відео.mp4")));
            if (!m_window.deleteQuestion())
                return;
            if (agree) {
                shootWindow(QStringLiteral("07-question-too-large"), m_window.deleteQuestion());
                m_window.deleteQuestion()->deleteButton()->click();
                waitFor([&] { return !QFile::exists(inSmall("a.txt")) && !QFile::exists(inSmall("Відео.mp4")); });
            } else {
                sendKey(m_window.deleteQuestion(), Qt::Key_Escape);
            }
            wait(500);
            check(QStringLiteral("too large for the Trash: %1").arg(agree ? "agreed" : "Escape"),
                  !m_window.deleteQuestion() && QFile::exists(inSmall("a.txt")) != agree
                      && QFile::exists(inSmall("Архів.zip")) != agree,
                  message()->shownText());
        }
        save(QStringLiteral("status-too-large"), message());
        reset();

        // Shift+Delete on a disk with a Trash.
        showIn(path("Документи"), QStringLiteral("Нотатки.txt"));
        sendKey(left()->currentView(), Qt::Key_Delete, Qt::ShiftModifier);
        wait(300);
        check(QStringLiteral("Shift+Delete asks"), m_window.deleteQuestion());
        shootWindow(QStringLiteral("08-question-shift"), m_window.deleteQuestion());
        if (m_window.deleteQuestion())
            m_window.deleteQuestion()->reject();
        wait(200);
    }

    // ---- Task 023

    core::FileListModel *rows() const { return static_cast<core::FileListModel *>(left()->listView()->model()); }
    QString statusLine() const { return left()->statusLabel()->text(); }
    // The line as it must be for what is selected now.
    void checkStatusLine(const QString &what, int items, int folders)
    {
        wait(150); // ten updates a second
        const core::FileListModel::Selection &selection = rows()->selection();
        check(what, selection.items == items && selection.folders == folders
                        && statusLine() == SelectionTexts::status(selection, rows()->rowCount())
                        && left()->statusLabel()->toolTip() == SelectionTexts::toolTip(selection),
              statusLine() + QStringLiteral(" | ") + left()->statusLabel()->toolTip());
    }
    void clickRow(int row, Qt::KeyboardModifiers modifiers = Qt::NoModifier, Qt::MouseButton button = Qt::LeftButton)
    {
        QWidget *to = left()->currentView()->viewport();
        sendClick(to, left()->currentView()->visualRect(rows()->index(row, 0)).center(), modifiers, button);
    }
    void sendMouse(QEvent::Type type, const QPoint &at, Qt::MouseButtons buttons)
    {
        QWidget *to = left()->currentView()->viewport();
        QMouseEvent event(type, at, to->mapToGlobal(QPointF(at)),
                          type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(to, &event);
    }

    void selectionScenes()
    {
        const QString folder = path("Відпустка");
        for (const char *name : {"Архів", "Море", "Гори"})
            QDir().mkpath(QDir(folder).filePath(QString::fromUtf8(name)));
        for (int i = 1; i <= 37; ++i)
            writeTimed(QStringLiteral("%1/Знімок %2.jpg").arg(folder).arg(i), 300 * 1024 + i * 7000, newer());
        writeTimed(QDir(folder).filePath(QStringLiteral("Море/хвиля.jpg")), 5000, newer());
        m_state.setActivePane(core::PaneSide::Left);
        left()->openFolder(folder);
        left()->currentView()->setFocus();
        waitFor([this] { return rows()->rowCount() == 40; });
        const QString plain = statusLine();
        check(QStringLiteral("opened: nothing selected, the line as before"),
              rows()->selection().items == 0 && plain == PaneWidget::tr("%n object(s)", nullptr, 40), plain);
        shoot(QStringLiteral("01-opened"));

        // The mouse.
        const int tabs = static_cast<int>(m_state.tabs(core::PaneSide::Left).size());
        clickRow(2);
        for (const int row : {1, 4, 5, 7})
            clickRow(row, Qt::ControlModifier);
        checkStatusLine(QStringLiteral("Ctrl+click: five, two of them folders"), 5, 2);
        check(QStringLiteral("Ctrl+click on a folder opens no tab"),
              static_cast<int>(m_state.tabs(core::PaneSide::Left).size()) == tabs);
        shoot(QStringLiteral("02-table"));
        clickRow(0, Qt::NoModifier, Qt::MiddleButton);
        check(QStringLiteral("the middle button on a folder: a tab behind, the selection stays"),
              static_cast<int>(m_state.tabs(core::PaneSide::Left).size()) == tabs + 1 && rows()->selection().items == 5);

        // The icons show the same selection.
        m_state.setActiveTabViewMode(core::PaneSide::Left, core::ViewMode::Icons);
        wait(400);
        checkStatusLine(QStringLiteral("icons: the same five"), 5, 2);
        left()->currentView()->scrollToTop(); // all five in the picture
        shoot(QStringLiteral("03-icons"));

        // A rubber band from right of the tiles, for a second.
        QWidget *viewport = left()->currentView()->viewport();
        const QPoint from(viewport->width() - 3, 4);
        check(QStringLiteral("icons: an empty place right of the tiles"), !left()->currentView()->indexAt(from).isValid());
        sendMouse(QEvent::MouseButtonPress, from, Qt::LeftButton);
        int updates = 0;
        QString seen = statusLine();
        QElapsedTimer clock;
        clock.start();
        for (int i = 0; clock.elapsed() < 1000; ++i) {
            const double part = i % 2 ? 0.3 : 0.9;
            sendMouse(QEvent::MouseMove, QPoint(int(from.x() * (1 - part)), int(viewport->height() * part)), Qt::LeftButton);
            QCoreApplication::processEvents();
            if (statusLine() != seen)
                ++updates;
            seen = statusLine();
            QThread::msleep(7);
        }
        check(QStringLiteral("band: at most ten updates of the line in a second"), updates > 0 && updates <= 11,
              QString::number(updates));
        sendMouse(QEvent::MouseMove, QPoint(from.x() / 4, viewport->height() * 3 / 4), Qt::LeftButton);
        wait(200);
        save(QStringLiteral("04-band-780"), &m_window);
        const int banded = rows()->selection().items;
        sendMouse(QEvent::MouseButtonRelease, QPoint(from.x() / 4, viewport->height() * 3 / 4), Qt::NoButton);
        checkStatusLine(QStringLiteral("band: what it took stays selected"), banded, rows()->selection().folders);
        sendMouse(QEvent::MouseButtonPress, from, Qt::LeftButton);
        sendMouse(QEvent::MouseButtonRelease, from, Qt::NoButton);
        wait(150);
        check(QStringLiteral("a click on an empty place clears"), rows()->selection().items == 0 && statusLine() == plain,
              statusLine());
        m_state.setActiveTabViewMode(core::PaneSide::Left, core::ViewMode::Table);
        wait(300);

        // The keys.
        QWidget *list = left()->currentView();
        sendKey(list, Qt::Key_A, Qt::ControlModifier);
        checkStatusLine(QStringLiteral("Ctrl+A"), 40, 3);
        shoot(QStringLiteral("05-all"));
        sendKey(list, Qt::Key_Escape);
        wait(150);
        check(QStringLiteral("Esc clears"), rows()->selection().items == 0 && statusLine() == plain);

        // F5: the three files and the folder are one task.
        QDir().mkpath(path("Копія"));
        m_window.pane(core::PaneSide::Right)->openFolder(path("Копія"));
        wait(400);
        clickRow(2); // "Море"
        for (const int row : {3, 4, 5})
            clickRow(row, Qt::ControlModifier);
        sendKey(list, Qt::Key_F5);
        check(QStringLiteral("F5: one task with four sources"),
              m_queue.tasks().size() == 1 && m_queue.tasks().first().items.size() == 4);
        waitFor([this] { return !m_queue.hasActiveTasks(); });
        wait(600);
        const auto *copied = static_cast<core::FileListModel *>(
            m_window.pane(core::PaneSide::Right)->listView()->model());
        check(QStringLiteral("F5: all four arrived and are selected there"),
              copied->rowCount() == 4 && copied->selection().items == 4);
        reset();

        // F2 with several selected: the focused one; Esc belongs to the editor.
        check(QStringLiteral("still four selected"), rows()->selection().items == 4);
        sendKey(list, Qt::Key_F2);
        wait(100);
        check(QStringLiteral("F2: the focused one"),
              left()->renameEditor() && left()->renameEditor()->originalName() == rows()->itemAt(5).name);
        if (left()->renameEditor())
            sendKey(left()->renameEditor(), Qt::Key_Escape);
        wait(200);
        check(QStringLiteral("Esc in the editor keeps the selection"), !left()->renameEditor() && rows()->selection().items == 4);

        // Space on five rows, then Delete.
        sendKey(list, Qt::Key_Escape);
        for (int i = 0; i < 2; ++i)
            sendKey(list, Qt::Key_Down, Qt::ControlModifier);
        for (int i = 0; i < 5; ++i)
            sendKey(list, Qt::Key_Space);
        checkStatusLine(QStringLiteral("Space five times"), 5, 0);
        shoot(QStringLiteral("06-space"));
        sendKey(list, Qt::Key_Delete);
        check(QStringLiteral("Delete: one task with five objects"),
              m_queue.tasks().size() == 1 && m_queue.tasks().first().items.size() == 5);
        waitFor([this] { return rows()->rowCount() == 35; });
        wait(200);
        check(QStringLiteral("Delete: five are gone, nothing is selected"),
              rows()->rowCount() == 35 && rows()->selection().items == 0 && rows()->focusedRow() >= 0, statusLine());
        reset();
    }

    // ---- Task 024: every scenario of the mockup, its texts word for word (in Ukrainian)

    // The texts are checked in Ukrainian; another UI language (--lang en, for the pictures of task
    // 033) only makes the pictures.
    static bool textsChecked() { return QLocale().language() == QLocale::Ukrainian; }
    void expectText(const QString &name, const char *text)
    {
        if (!textsChecked())
            return;
        check(name + QStringLiteral(": the text of the mockup"), message()->shownText() == QString::fromUtf8(text),
              message()->shownText());
    }
    // A question has opened the panel: the bar repeats nothing. Closed, the bar shows the row of
    // the task, all of its text in orange, the numbers not (task 033).
    void expectQuestion(const QString &name, const QString &text)
    {
        check(name + QStringLiteral(": the toggle, orange"), message()->toggle()->isVisible() && toggleIsOrange());
        sendClick(message()->toggle());
        wait(200);
        const TransferTexts::Row &row = message()->status().row;
        if (textsChecked())
            check(name + QStringLiteral(", panel closed: the row of the task"),
                  message()->status().columns && row.text == text, row.text);
        check(name + QStringLiteral(", panel closed: all of its text in the accent"),
              row.coloured && row.accent() == row.text.size());
        check(name + QStringLiteral(", panel closed: the toggle is still orange"), toggleIsOrange());
        statusShot(name, State::Waiting);
        sendClick(message()->toggle());
        wait(300);
    }
    bool toggleIsOrange() const
    {
        return message()->toggle()->color() == TransferColors(message()->palette()).waiting;
    }
    void showPanes(const QString &leftFolder, const QString &rightFolder)
    {
        m_state.setActivePane(core::PaneSide::Left);
        left()->openFolder(leftFolder);
        m_window.pane(core::PaneSide::Right)->openFolder(rightFolder);
        wait(500);
    }
    // Answers the card of `id`, then the result is in the status bar and the panel is closed.
    void answer(quint64 id, QuestionCard *card, Outcome outcome, const QString &name, const char *text)
    {
        card->button(outcome)->click();
        waitFor([this, id] { return finished(id); });
        wait(300);
        expectText(name, text);
        check(name + QStringLiteral(": the panel closed by itself, no toggle"),
              !panel()->isVisible() && !message()->toggle()->isVisible());
        shoot(name);
        reset();
    }
    void mockupPhotos(const QString &name, const QString &place, const char *replaced)
    {
        const quint64 id = addPhotos(place, QStringLiteral("Мальви"));
        showPanes(QDir(m_data).filePath(place + QStringLiteral("/Маки")), QDir(m_data).filePath(place + QStringLiteral("/Мальви")));
        QuestionCard *card = waitForCard(id);
        if (!card)
            return;
        // A disk without a Trash is named while the card waits.
        const QString drive = place.contains(QStringLiteral("no-trash"))
                                  ? QStringLiteral(" (диск %1)").arg(core::driveName(path("m2 no-trash/Мальви")))
                                  : QString();
        expectQuestion(name, QStringLiteral("Копіювання з «Маки» у «Мальви»%1: чекає на ваше рішення").arg(drive));
        shoot(name);
        answer(id, card, Outcome::Incoming, name + QStringLiteral("-result"), replaced);
    }

    void mockupScenes()
    {
        mockupPhotos(QStringLiteral("maky"), QStringLiteral("m1"),
                     "Скопійовано з «Маки» у «Мальви»: 50 файлів, 20 замінено, старі переміщено в Кошик");
        mockupPhotos(QStringLiteral("usb"), QStringLiteral("m2 no-trash"),
                     "Скопійовано з «Маки» у «Мальви»: 50 файлів, 20 замінено, старі видалено назавжди");
        mockupBackup();
        mockupOne();
        mockupSame();
        mockupBig();
        mockupCloud();
        mockupMany();
        longNames();
        mockupSmall();
        mockupSameFolder();
        check(QStringLiteral("the columns were compared"), m_columnChecks > 0, QString::number(m_columnChecks));
    }

    void mockupBackup()
    {
        for (int i = 0; i < 5000; ++i) {
            const QString name = QStringLiteral("Фото/%1/IMG_%2.jpg").arg(i % 11).arg(5000 + i);
            writeTimed(path("m3/") + name, 90, older());
            writeTimed(path("m3/Резерв/") + name, 90, older());
        }
        for (int i = 0; i < 12; ++i) {
            const QString name = QStringLiteral("Фото/0/IMG_%1.jpg").arg(2040 + i);
            writeTimed(path("m3/") + name, 2500 + 100 * (i % 3), i < 3 ? older() : newer());
            writeTimed(path("m3/Резерв/") + name, 2600, i < 3 ? newer() : older());
        }
        for (int i = 0; i < 40; ++i)
            writeTimed(path("m3/Фото/1/IMG_%1.jpg").arg(3001 + i), 1800, newer());
        showPanes(path("m3"), path("m3/Резерв"));
        const quint64 id = m_queue.add(core::TransferKind::Copy, {path("m3/Фото")}, path("m3/Резерв"));
        QuestionCard *card = waitForCard(id);
        if (!card)
            return;
        shoot(QStringLiteral("backup"));
        card->button(Outcome::Newer)->click();
        waitFor([this, id] { return finished(id); });
        wait(300);
        expectText(QStringLiteral("backup-result"), "Скопійовано з «m3» у «Резерв» 49 файлів з 5\u2009052: решту 5\u2009003 не скопійовано, з двох різних причин");
        check(QStringLiteral("backup-result: “Подробиці”"), message()->detailsLink()->isVisible());
        shoot(QStringLiteral("backup-result"));
        reset();
    }

    void mockupOne()
    {
        writeTimed(path("m4/Завантаження/звіт.pdf"), 1200 * 1024, newer());
        writeTimed(path("m4/Documents/звіт.pdf"), 1100 * 1024, older());
        showPanes(path("m4/Завантаження"), path("m4/Documents"));
        const QStringList sources{path("m4/Завантаження/звіт.pdf")};
        quint64 id = m_queue.add(core::TransferKind::Copy, sources, path("m4/Documents"));
        QuestionCard *card = waitForCard(id);
        if (!card)
            return;
        expectQuestion(QStringLiteral("one"), QStringLiteral("Копіювання з «Завантаження» у «Documents»: чекає на ваше рішення"));
        shoot(QStringLiteral("one"));
        answer(id, card, Outcome::Existing, QStringLiteral("one-skipped"),
               "Не скопійовано «звіт.pdf» з «Завантаження» у «Documents»: ви його пропустили");
        id = m_queue.add(core::TransferKind::Copy, sources, path("m4/Documents"));
        if ((card = waitForCard(id)))
            answer(id, card, Outcome::Both, QStringLiteral("one-both"),
                   "Скопійовано «звіт.pdf» з «Завантаження» у «Documents»: як «звіт (2).pdf»");
        // (the fake Trash refuses "звіт.pdf", so "Замінити" is not shown here)
    }

    void mockupSame()
    {
        for (int i = 0; i < 396; ++i) {
            writeTimed(path("m5/AZ/03/%1.jpg").arg(i), 400, newer());
            writeTimed(path("m5/7777/03/%1.jpg").arg(i), 400, newer());
        }
        showPanes(path("m5/AZ"), path("m5/7777"));
        quint64 id = m_queue.add(core::TransferKind::Copy, {path("m5/AZ/03")}, path("m5/7777"));
        QuestionCard *card = waitForCard(id);
        if (!card)
            return;
        check(QStringLiteral("same: the buttons"), buttons(card) == QList{Outcome::Separate, Outcome::Existing});
        expectQuestion(QStringLiteral("same"), QStringLiteral("Копіювання з «AZ» у «7777»: чекає на ваше рішення"));
        shoot(QStringLiteral("same"));
        answer(id, card, Outcome::Existing, QStringLiteral("same-skipped"),
               "Нічого не скопійовано з «AZ» у «7777»: усе вже є, точно таке саме");
        id = m_queue.add(core::TransferKind::Copy, {path("m5/AZ/03")}, path("m5/7777"));
        if ((card = waitForCard(id)))
            answer(id, card, Outcome::Separate, QStringLiteral("same-separate"),
                   "Скопійовано з «AZ» у нову папку «03 (2)»: 396 файлів");
    }

    // The files are only in the cloud (task 029).
    void mockupCloud()
    {
        for (int i = 0; i < 4; ++i)
            writeTimed(path("m29/OneDrive/Відео/фільм %1.mp4").arg(i), 30 * 1024 * 1024, newer());
        QDir().mkpath(path("m29/Архів"));
        showPanes(path("m29/OneDrive"), path("m29/Архів"));
        const quint64 id = m_queue.add(core::TransferKind::Copy, {path("m29/OneDrive/Відео")}, path("m29/Архів"));
        waitFor([this, id] {
            const auto task = m_queue.task(id);
            return !task || (TransferTexts::percent(*task) >= 10 && task->secondsLeft);
        });
        check(QStringLiteral("cloud: the line says that it downloads, and from where"),
              !textsChecked()
                  || message()->line()->text()->text()
                         == QStringLiteral("Копіювання з «OneDrive» у «Архів»: 1 папка, 4 файли, завантажуються з OneDrive"),
              message()->shownText());
        shoot(QStringLiteral("cloud"));
        sendClick(message()->line()->cancelButton());
        waitFor([this, id] { return finished(id); });
        check(QStringLiteral("cloud: “Скасувати” stops it"),
              m_queue.task(id) && m_queue.task(id)->state == core::TransferState::Cancelled);
        reset();
    }

    void mockupBig()
    {
        for (int i = 0; i < 24; ++i)
            writeTimed(path("m6/AZ/Фільми/%1/фільм %2.mp4").arg(i % 5).arg(i), 5 * 1024 * 1024, newer());
        QDir().mkpath(path("m6/DUO-test"));
        showPanes(path("m6/AZ"), path("m6/DUO-test"));
        const quint64 id = m_queue.add(core::TransferKind::Copy, {path("m6/AZ/Фільми")}, path("m6/DUO-test"));
        waitFor([this, id] {
            const auto task = m_queue.task(id);
            return !task || (TransferTexts::percent(*task) >= 20 && task->secondsLeft);
        });
        check(QStringLiteral("big: at work, the text and every column filled, no panel, no toggle"),
              message()->line()->isVisible() && !message()->status().row.left.isEmpty() && !panel()->isVisible()
                  && !message()->toggle()->isVisible(),
              message()->shownText());
        const QString shown = message()->line()->text()->shownText();
        check(QStringLiteral("big 780: from where and where to"),
              !textsChecked() || shown.startsWith(QStringLiteral("Копіювання з «AZ» у «DUO-test»")), shown);
        shoot(QStringLiteral("big"));
        sendClick(message()->line()->cancelButton());
        waitFor([this, id] { return finished(id); });
        wait(300);
        check(QStringLiteral("big: “Скасувати” in the bar cancels"),
              m_queue.task(id) && m_queue.task(id)->state == core::TransferState::Cancelled, message()->shownText());
        check(QStringLiteral("big: what the user cancelled is no failure"),
              message()->status().state == State::Done && !message()->dismissButton()->isVisible());
        shoot(QStringLiteral("big-cancelled"));
        reset();
    }

    void mockupMany()
    {
        for (int i = 0; i < 250; ++i)
            writeTimed(path("m7/Робота/Документи/%1%2.docx")
                           .arg(i < 2 ? QStringLiteral("unreadable-") : QString())
                           .arg(i),
                       1000, newer());
        for (int i = 0; i < 24; ++i)
            writeTimed(path("m7/Відео/Літо/%1/довгий фільм %2.mp4").arg(i % 3).arg(i), 5 * 1024 * 1024, newer());
        for (int i = 0; i < 67; ++i)
            writeTimed(path("m7/Telegram Desktop/Архіви/файл %1.zip").arg(i), 3000, newer());
        QDir().mkpath(path("m7/Флешка"));
        QDir().mkpath(path("m7/Архів"));
        showPanes(path("m7/Відео"), path("m7/Архів"));
        const quint64 failed = m_queue.add(core::TransferKind::Copy, {path("m7/Робота/Документи")}, path("m7/Флешка"));
        waitFor([this, failed] { return finished(failed); });
        wait(300);
        check(QStringLiteral("many: a failure does not open the panel"), !panel()->isVisible(), message()->shownText());
        shoot(QStringLiteral("many-failed"));
        const quint64 running = m_queue.add(core::TransferKind::Copy, {path("m7/Відео/Літо")}, path("m7/Архів"));
        m_queue.add(core::TransferKind::Move, {path("m7/Telegram Desktop/Архіви")}, path("m7/Архів"));
        waitFor([this, running] {
            const auto task = m_queue.task(running);
            return !task || (TransferTexts::percent(*task) >= 15 && task->secondsLeft);
        });
        check(QStringLiteral("many: progress does not open the panel"),
              !panel()->isVisible() && message()->toggle()->isVisible());
        check(QStringLiteral("many: what runs and what waits"),
              !textsChecked()
                  || message()->status().row.text
                         == QStringLiteral("Копіювання з «Відео» у «Архів»: 4 папки, 24 файли; ще 1 завдання чекає"),
              message()->shownText());
        check(QStringLiteral("many: nobody waits for an answer, the toggle is not orange"), !toggleIsOrange());
        const QList<QList<int>> bar = barColumns();
        const QPoint corner = message()->toggle()->mapTo(&m_window, QPoint(0, 0));
        sendClick(message()->toggle());
        wait(300);
        check(QStringLiteral("many: the toggle opens three rows and stays in its place"),
              panel()->isVisible() && panel()->rows().size() == 3
                  && message()->toggle()->mapTo(&m_window, QPoint(0, 0)) == corner);
        compareColumns(bar, QStringLiteral("many"));
        shoot(QStringLiteral("many"));

        // "×": the row goes; the panel stays for the others.
        sendClick(panel()->row(failed)->line()->dismissButton());
        wait(400);
        check(QStringLiteral("many: “×” takes the failed row out"),
              !panel()->row(failed) && !m_queue.task(failed) && panel()->isVisible() && panel()->rows().size() == 2,
              QStringLiteral("%1 rows, row %2, task %3").arg(panel()->rows().size()).arg(panel()->row(failed) != nullptr).arg(m_queue.task(failed).has_value()));
        // A task that ends well leaves at once, and with it the second row and the panel.
        waitFor([this, running] { return finished(running); });
        wait(300);
        check(QStringLiteral("many: a finished copy has no row"), !panel()->row(running));
        m_queue.cancelAllAndWait();
        wait(300);
        reset();
    }

    // Names of 30 characters, and not enough space (024-fix-1).
    void longNames()
    {
        const QString from = path("m12/Нові знімки з відпустки в 2026");
        const QString to = path("m12/Архів родинних фотографій 2026");
        for (int i = 0; i < 24; ++i)
            writeTimed(QStringLiteral("%1/Море/%2/довгий фільм %3.mp4").arg(from).arg(i % 5).arg(i), 5 * 1024 * 1024, newer());
        writeTimed(from + QStringLiteral("/Гори/a.jpg"), 1000, newer());
        QDir().mkpath(to);
        showPanes(from, to);
        const quint64 id = m_queue.add(core::TransferKind::Copy, {from + QStringLiteral("/Море")}, to);
        waitFor([this, id] {
            const auto task = m_queue.task(id);
            return !task || (TransferTexts::percent(*task) >= 5 && task->secondsLeft);
        });
        checkShortNames(QStringLiteral("long-names 780: the bar"), message()->line()->text());
        shoot(QStringLiteral("long-names"));
        m_queue.add(core::TransferKind::Move, {from + QStringLiteral("/Гори")}, to);
        wait(400);
        checkShortNames(QStringLiteral("long-names 780: the bar, two tasks"), message()->line()->text());
        sendClick(message()->toggle());
        wait(300);
        if (panel()->row(id))
            checkShortNames(QStringLiteral("long-names 780: the row"), panel()->row(id)->line()->text());
        shoot(QStringLiteral("long-names-panel"));
        check(QStringLiteral("long-names: still at work in the pictures"), panel()->isVisible() && !finished(id));
        m_queue.cancelAllAndWait();
        wait(300);
        reset();

        writeTimed(path("m13/AZ/Фільми/a.mp4"), 1000, newer());
        writeTimed(path("m13/AZ/Музика/a.mp3"), 1000, newer());
        writeTimed(path("m13/AZ/лист.txt"), 1000, newer());
        QDir().mkpath(path("m13/no-space/03"));
        QDir().mkpath(path("m13/DUO-test"));
        showPanes(path("m13/AZ"), path("m13/no-space/03"));
        const quint64 failed = m_queue.add(core::TransferKind::Copy, {path("m13/AZ/Фільми"), path("m13/AZ/Музика")},
                                           path("m13/no-space/03"));
        waitFor([this, failed] { return finished(failed); });
        wait(300);
        check(QStringLiteral("no-space: what, from where, where to and why"),
              (!textsChecked()
               || message()->shownText().startsWith(QStringLiteral("Не вдалося скопіювати з «AZ» у «03»: не вистачає місця")))
                  && message()->status().state == State::Failed,
              message()->shownText());
        check(QStringLiteral("no-space: “Повторити” and “×” in the bar"),
              message()->retryLink()->isVisible() && message()->dismissButton()->isVisible()
                  && !message()->toggle()->isVisible());
        shoot(QStringLiteral("no-space"));

        // A later copy that ends well: its line in the bar, the failure waits in the panel.
        const quint64 done = m_queue.add(core::TransferKind::Copy, {path("m13/AZ/лист.txt")}, path("m13/DUO-test"));
        waitFor([this, done] { return finished(done); });
        wait(300);
        check(QStringLiteral("no-space: the failure stays through a later copy, which has no row"),
              panel()->row(failed) && !panel()->row(done) && message()->toggle()->isVisible()
                  && (!textsChecked() || message()->shownText() == QStringLiteral("Скопійовано «лист.txt» з «AZ» у «DUO-test»")),
              message()->shownText());
        sendClick(message()->toggle());
        wait(300);
        check(QStringLiteral("no-space: the toggle shows it, with “Повторити” and “×”"),
              panel()->isVisible() && panel()->row(failed)
                  && panel()->row(failed)->line()->retryButton()->isVisible()
                  && panel()->row(failed)->line()->dismissButton()->isVisible());
        if (panel()->row(failed)) {
            const QString shown = panel()->row(failed)->line()->text()->shownText();
            check(QStringLiteral("no-space 780: the row says from where, where to and why"),
                  !textsChecked()
                      || (shown.startsWith(QStringLiteral("Не вдалося скопіювати з «AZ» у «03»"))
                          && shown.contains(QStringLiteral("не вистачає місця"))),
                  shown);
        }
        shoot(QStringLiteral("no-space-panel"));
        sendClick(message()->toggle());
        wait(300);
        check(QStringLiteral("no-space: seen, so it is gone with the panel"),
              !panel()->row(failed) && !panel()->isVisible() && !message()->toggle()->isVisible());
        reset();
    }
    void checkShortNames(const QString &name, const ElidedLabel *label)
    {
        const QString shown = label->shownText();
        check(name + QStringLiteral(": both names, without their middles"),
              !textsChecked()
                  || (shown.contains(QStringLiteral(" з «Нові зні")) && shown.contains(QStringLiteral("2026» у «Архів ро"))
                      && shown.count(QStringLiteral("2026»")) == 2),
              shown);
    }

    void mockupSmall()
    {
        const QString folder = path("m8/DUO-test");
        writeTimed(QDir(folder).filePath(QStringLiteral("ПРОЧИТАЙ МЕНЕ.txt")), 1000, newer());
        writeTimed(QDir(folder).filePath(QStringLiteral("план.txt")), 1000, newer());
        showIn(folder, QStringLiteral("ПРОЧИТАЙ МЕНЕ.txt"));
        sendKey(left()->currentView(), Qt::Key_Delete);
        waitFor([this] { return message()->showsResult(); });
        expectText(QStringLiteral("del"), "Переміщено в Кошик «ПРОЧИТАЙ МЕНЕ.txt» з «DUO-test»");
        shoot(QStringLiteral("del"));
        reset();

        for (const char *name : {"m9/Осінь/Фото 4.jpg", "m9/Літо/Фото 4.jpg"})
            writeTimed(path(name), 3000, newer());
        showPanes(path("m9/Осінь"), path("m9/Літо"));
        m_queue.add(core::TransferKind::Move, {path("m9/Осінь/Фото 4.jpg")}, path("m9/Літо"));
        waitFor([this] { return message()->showsResult(); });
        expectText(QStringLiteral("movesame"),
                   "Переміщено «Фото 4.jpg» з «Осінь» у «Літо»: такий самий файл уже був там, зайву копію прибрано");
        shoot(QStringLiteral("movesame"));
        reset();

        writeTimed(path("m10/Big catalog/Image/a.jpg"), 1000, newer());
        showPanes(path("m10/Big catalog"), path("m10/Big catalog/Image"));
        m_queue.add(core::TransferKind::Copy, {path("m10/Big catalog/Image")}, path("m10/Big catalog/Image"));
        waitFor([this] { return message()->showsResult(); });
        expectText(QStringLiteral("self"),
                   "Не вдалося скопіювати з «Big catalog» у «Image»: папку не можна скопіювати в саму себе");
        shoot(QStringLiteral("self"));
        // "×" in the bar.
        sendClick(message()->dismissButton());
        wait(400);
        check(QStringLiteral("self: “×” empties the bar"),
              message()->shownText().isEmpty() && m_queue.tasks().isEmpty() && !message()->toggle()->isVisible());
        reset();

        // Nine folders, and the other pane is inside one of them (024-fix-2).
        QStringList nine;
        for (int i = 1; i <= 9; ++i) {
            nine << path("m14/DUO-test/") + (i == 3 ? QStringLiteral("3-Заміна і Кошик") : QStringLiteral("%1-Папка").arg(i));
            for (int f = 0; f < 4; ++f)
                writeTimed(QStringLiteral("%1/%2.txt").arg(nine.last()).arg(f), 1000, newer());
        }
        const QString inside = nine.at(2) + QStringLiteral("/Куди");
        QDir().mkpath(inside);
        showPanes(path("m14/DUO-test"), inside);
        m_queue.add(core::TransferKind::Copy, nine, inside);
        waitFor([this] { return message()->showsResult(); });
        expectText(QStringLiteral("self-of-nine"),
                   "Не скопійовано з «DUO-test» у «Куди» 1 об'єкт з 9: папку «3-Заміна і Кошик» не можна скопіювати в саму себе");
        check(QStringLiteral("self-of-nine: eight folders are there"),
              QDir(inside).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() == 8);
        shoot(QStringLiteral("self-of-nine"));
        reset();
    }

    void mockupSameFolder()
    {
        const QString folder = path("m11/DUO-test");
        writeTimed(QDir(folder).filePath(QStringLiteral("6-Переміщення/a.txt")), 1000, newer());
        writeTimed(QDir(folder).filePath(QStringLiteral("лист.txt")), 1000, newer());
        m_window.pane(core::PaneSide::Right)->openFolder(folder);
        showIn(folder, QStringLiteral("6-Переміщення"));
        sendKey(left()->currentView(), Qt::Key_F5);
        wait(200);
        CopyNameBox *box = left()->copyNameBox();
        check(QStringLiteral("samefolder: F5 asks for the name, the name selected"),
              box && box->edit()->text() == QStringLiteral("6-Переміщення (2)") && !box->edit()->selectedText().isEmpty(),
              box ? box->edit()->selectedText() : QString());
        if (!box)
            return;
        QStringList texts;
        for (const QLabel *label : box->findChildren<QLabel *>())
            texts << label->text();
        for (const ElidedLabel *label : box->findChildren<ElidedLabel *>())
            texts << label->shownText();
        check(QStringLiteral("samefolder: the title and whose name"),
              !textsChecked()
                  || (texts.contains(QStringLiteral("Копіювання в поточну папку"))
                      && texts.contains(QStringLiteral("Нова назва для «6-Переміщення»:"))),
              texts.join(QStringLiteral(" | ")));
        shoot(QStringLiteral("samefolder"));
        sendKey(box->edit(), Qt::Key_Escape);
        wait(200);
        check(QStringLiteral("samefolder: Escape closes it"), !left()->copyNameBox());
        expectText(QStringLiteral("samefolder-cancelled"), "Скасовано копіювання");
        shoot(QStringLiteral("samefolder-cancelled"));

        showIn(folder, QStringLiteral("6-Переміщення"));
        sendKey(left()->currentView(), Qt::Key_F5);
        wait(200);
        box = left()->copyNameBox();
        if (!box)
            return;
        box->edit()->setText(QStringLiteral("лист.txt"));
        sendKey(box->edit(), Qt::Key_Return);
        check(QStringLiteral("samefolder: a taken name: the red line, nothing starts"),
              left()->copyNameBox() == box && !box->error().isEmpty() && m_queue.tasks().isEmpty(), box->error());
        shoot(QStringLiteral("samefolder-taken"));
        box->edit()->setText(QStringLiteral("6-Переміщення (2)"));
        sendKey(box->edit(), Qt::Key_Return);
        waitFor([this] { return message()->showsResult(); });
        expectText(QStringLiteral("samefolder-done"),
                   "Скопійовано «6-Переміщення» як «6-Переміщення (2)» у «DUO-test»");
        check(QStringLiteral("samefolder: the copy is there"),
              QFile::exists(QDir(folder).filePath(QStringLiteral("6-Переміщення (2)/a.txt"))));
        shoot(QStringLiteral("samefolder-done"));
        reset();
        sendKey(left()->currentView(), Qt::Key_F6);
        wait(200);
        expectText(QStringLiteral("samefolder-move"), "Нічого не переміщено: це та сама папка");
        shoot(QStringLiteral("samefolder-move"));
    }

    // ---- Task 025

    bool waitForText(const char *text)
    {
        return waitFor([this, text] { return message()->shownText() == QString::fromUtf8(text); });
    }
    // Ctrl+Z or Ctrl+Y in the list, then the text of its result.
    void step(int key, const QString &name, const char *text, Qt::KeyboardModifiers modifiers = Qt::ControlModifier)
    {
        sendKey(left()->currentView(), key, modifiers);
        waitForText(text);
        expectText(name, text);
        shoot(name);
    }
    void checkLinks(const QString &name, bool undo, bool redo, const char *toolTip)
    {
        const TextLink *link = undo ? message()->undoLink() : message()->redoLink();
        check(name + QStringLiteral(": the link and its tooltip"),
              message()->undoLink()->isVisible() == undo && message()->redoLink()->isVisible() == redo
                  && link->toolTip() == QString::fromUtf8(toolTip),
              link->text() + QStringLiteral(" | ") + link->toolTip());
    }
    // The menu and its open submenu in one picture, where they stand (task 030).
    void shootOpenSubmenu(QMenu *submenu)
    {
        QMenu *menu = m_window.mainMenu();
        menu->popup(m_window.mapToGlobal(QPoint(20, 60)));
        wait(300);
        menu->setActiveAction(submenu->menuAction());
        waitFor([submenu] { return submenu->isVisible(); });
        wait(300);
        check(QStringLiteral("the submenu is open beside the menu"), menu->isVisible() && submenu->isVisible());
        const QRect area = menu->geometry().united(submenu->geometry());
        QPixmap picture(area.size() * menu->devicePixelRatio());
        picture.setDevicePixelRatio(menu->devicePixelRatio());
        picture.fill(m_window.palette().color(QPalette::Window));
        QPainter painter(&picture);
        for (QMenu *part : {menu, submenu})
            painter.drawPixmap(part->pos() - area.topLeft(), part->grab());
        painter.end();
        picture.save(QDir(m_folder).filePath(QStringLiteral("submenu-open-%1.png").arg(m_theme)));
        menu->close();
        wait(100);
    }
    void checkMenu(const QString &name, const char *undo, const char *redo)
    {
        QStringList texts;
        for (const QAction *action : m_window.mainMenu()->actions().first(2))
            texts << action->text().section(QLatin1Char('\t'), 0, 0) + (action->isEnabled() ? QString() : QStringLiteral(" (off)"));
        check(name + QStringLiteral(": the menu"),
              texts == QStringList{QString::fromUtf8(undo), QString::fromUtf8(redo)}, texts.join(QStringLiteral(" | ")));
    }
    void shootMenu(const QString &name)
    {
        m_window.mainMenu()->popup(m_window.mapToGlobal(QPoint(20, 60)));
        wait(300);
        shootWindow(name, m_window.mainMenu());
        m_window.mainMenu()->close();
        wait(100);
    }

    void undoScenes()
    {
        QMenu *menu = m_window.mainMenu();
        checkMenu(QStringLiteral("nothing done"), "Скасувати (off)", "Повторити (off)");
        check(QStringLiteral("nothing done: the tooltips"),
              menu->actions().at(0)->toolTip() == QStringLiteral("Нічого скасовувати")
                  && menu->actions().at(1)->toolTip() == QStringLiteral("Нічого повторювати"));
        shootMenu(QStringLiteral("menu-empty"));
        sendKey(left()->currentView(), Qt::Key_Z, Qt::ControlModifier);
        wait(200);
        expectText(QStringLiteral("nothing to undo"), "Нічого скасовувати");

        // Three files copied.
        QStringList photos;
        for (const char *name : {"u/Фото/1.jpg", "u/Фото/2.jpg", "u/Фото/3.jpg"}) {
            photos << path(name);
            writeTimed(photos.last(), 1000, newer());
        }
        QDir().mkpath(path("u/Архів"));
        showPanes(path("u/Фото"), path("u/Архів"));
        left()->currentView()->setFocus();
        quint64 id = m_queue.add(core::TransferKind::Copy, photos, path("u/Архів"));
        waitFor([this, id] { return finished(id); });
        wait(300);
        check(QStringLiteral("copied"), files(path("u/Архів")) == 3, message()->shownText());
        checkLinks(QStringLiteral("copied"), true, false, "Скасувати: скопіювати 3 файли");
        checkMenu(QStringLiteral("copied"), "Скасувати: скопіювати 3 файли", "Повторити (off)");
        shoot(QStringLiteral("1-copied"));
        shootMenu(QStringLiteral("menu-undo"));
        step(Qt::Key_Z, QStringLiteral("2-copy-undone"), "Скасовано копіювання 3 файлів: копії переміщено в Кошик");
        check(QStringLiteral("Ctrl+Z: the copies are gone, the originals stay"),
              files(path("u/Архів")) == 0 && files(path("u/Фото")) == 3);
        checkLinks(QStringLiteral("copy undone"), false, true, "Повторити: скопіювати 3 файли");
        checkMenu(QStringLiteral("copy undone"), "Скасувати (off)", "Повторити: скопіювати 3 файли");
        step(Qt::Key_Y, QStringLiteral("3-copy-redone"), "Повторено копіювання 3 файлів");
        check(QStringLiteral("Ctrl+Y: the copies are back"), files(path("u/Архів")) == 3);
        checkLinks(QStringLiteral("copy redone"), true, false, "Скасувати: скопіювати 3 файли");

        // One copy changed: it stays, with the reason.
        writeTimed(path("u/Архів/2.jpg"), 1234, newer().addSecs(600));
        step(Qt::Key_Z, QStringLiteral("4-changed"), "Не вдалося повністю скасувати копіювання 3 файлів: «2.jpg» після цього змінено");
        check(QStringLiteral("the changed copy stays"),
              QDir(path("u/Архів")).entryList(QDir::Files) == QStringList{QStringLiteral("2.jpg")});

        // A folder moved; undone with the link, redone with Ctrl+Shift+Z.
        writeTimed(path("u/Фото/Маки/a.jpg"), 1000, newer());
        id = m_queue.add(core::TransferKind::Move, {path("u/Фото/Маки")}, path("u/Архів"));
        waitFor([this, id] { return finished(id); });
        wait(300);
        check(QStringLiteral("the folder is moved"), QFile::exists(path("u/Архів/Маки/a.jpg")), message()->shownText());
        sendClick(message()->undoLink());
        waitForText("Скасовано переміщення «Маки»: повернуто в «Фото»");
        expectText(QStringLiteral("5-move-undone"), "Скасовано переміщення «Маки»: повернуто в «Фото»");
        check(QStringLiteral("the link: the folder is back"),
              QFile::exists(path("u/Фото/Маки/a.jpg")) && !QFile::exists(path("u/Архів/Маки")));
        shoot(QStringLiteral("5-move-undone"));
        sendKey(left()->currentView(), Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        waitForText("Повторено переміщення «Маки»");
        check(QStringLiteral("Ctrl+Shift+Z: moved again"), QFile::exists(path("u/Архів/Маки/a.jpg")));

        // Deleted to the Trash.
        showIn(path("u/Фото"), QStringLiteral("1.jpg"));
        sendKey(left()->currentView(), Qt::Key_Delete);
        waitFor([this] { return !QFile::exists(path("u/Фото/1.jpg")) && message()->undoLink()->isVisible(); });
        checkLinks(QStringLiteral("deleted"), true, false, "Скасувати: видалити «1.jpg»");
        shoot(QStringLiteral("6-deleted"));
        step(Qt::Key_Z, QStringLiteral("7-delete-undone"), "Скасовано видалення «1.jpg»: відновлено в «Фото»");
        check(QStringLiteral("back from the Trash, and selected"),
              QFile::exists(path("u/Фото/1.jpg")) && currentName() == QStringLiteral("1.jpg"), currentName());

        // Renamed: the notice has the link too. In the editor Ctrl+Z is the editor's own.
        sendKey(left()->currentView(), Qt::Key_F2);
        wait(200);
        if (RenameEditor *editor = left()->renameEditor()) {
            editor->selectAll();
            editor->insert(QStringLiteral("нова.jpg"));
            sendKey(editor, Qt::Key_Z, Qt::ControlModifier);
            check(QStringLiteral("Ctrl+Z in the editor: its own undo"),
                  editor->text() == QStringLiteral("1.jpg") && left()->renameEditor() == editor
                      && QFile::exists(path("u/Фото/1.jpg")), editor->text());
            sendKey(editor, Qt::Key_Y, Qt::ControlModifier);
            check(QStringLiteral("Ctrl+Y in the editor: its own redo"), editor->text() == QStringLiteral("нова.jpg"),
                  editor->text());
            sendKey(editor, Qt::Key_Return);
        }
        waitFor([this] { return currentName() == QStringLiteral("нова.jpg"); });
        checkLinks(QStringLiteral("renamed"), true, false, "Скасувати: перейменувати «1.jpg» на «нова.jpg»");
        shoot(QStringLiteral("8-renamed"));
        step(Qt::Key_Z, QStringLiteral("9-rename-undone"), "Скасовано перейменування з «1.jpg» на «нова.jpg»");
        check(QStringLiteral("the old name"), QFile::exists(path("u/Фото/1.jpg")));

        // A new folder with a file in it.
        sendKey(left()->currentView(), Qt::Key_F7);
        waitFor([this] { return left()->renameEditor() != nullptr; });
        if (left()->renameEditor()) {
            left()->renameEditor()->setText(QStringLiteral("Рахунки"));
            sendKey(left()->renameEditor(), Qt::Key_Return);
        }
        waitFor([this] { return currentName() == QStringLiteral("Рахунки"); });
        checkLinks(QStringLiteral("new folder"), true, false, "Скасувати: створити папку «Рахунки»");
        writeTimed(path("u/Фото/Рахунки/a.txt"), 10, newer());
        step(Qt::Key_Z, QStringLiteral("10-folder-not-empty"), "Не вдалося скасувати створення папки «Рахунки»: у ній уже є файли");
        check(QStringLiteral("the folder stays"), QFile::exists(path("u/Фото/Рахунки/a.txt")));
        reset();

        // While an undo runs, the next one is refused with the reason.
        QStringList slow;
        for (int i = 1; i <= 60; ++i) {
            slow << path("u/Маки/повільно %1.jpg").arg(i);
            writeTimed(slow.last(), 100, newer());
        }
        QDir().mkpath(path("u/Копії"));
        showPanes(path("u/Маки"), path("u/Копії"));
        id = m_queue.add(core::TransferKind::Copy, slow, path("u/Копії"));
        waitFor([this, id] { return finished(id); });
        sendKey(left()->currentView(), Qt::Key_Z, Qt::ControlModifier);
        wait(1000);
        shoot(QStringLiteral("11-undoing"));
        sendKey(left()->currentView(), Qt::Key_Z, Qt::ControlModifier);
        wait(200);
        expectText(QStringLiteral("busy"), "Зачекайте: попереднє скасування ще триває");
        save(QStringLiteral("status-busy"), message());
        waitForText("Скасовано копіювання 60 файлів: копії переміщено в Кошик");
        check(QStringLiteral("the running undo went on"), files(path("u/Копії")) == 0, message()->shownText());
        reset();

        // A disk without a Trash asks, with "назавжди".
        QDir().mkpath(path("u/no-trash"));
        showPanes(path("u/Фото"), path("u/no-trash"));
        id = m_queue.add(core::TransferKind::Copy, {photos.at(0), photos.at(1)}, path("u/no-trash"));
        waitFor([this, id] { return finished(id); });
        sendKey(left()->currentView(), Qt::Key_Z, Qt::ControlModifier);
        wait(400);
        DeleteQuestion *question = m_window.deleteQuestion();
        check(QStringLiteral("no Trash: the question, without “do not ask again”"),
              question && !question->checkBox()->isVisible() && files(path("u/no-trash")) == 2);
        if (!question)
            return;
        shootWindow(QStringLiteral("12-question-no-trash"), question);
        sendKey(question, Qt::Key_Escape);
        wait(300);
        check(QStringLiteral("no Trash, Escape: nothing is done"), files(path("u/no-trash")) == 2);
        sendKey(left()->currentView(), Qt::Key_Z, Qt::ControlModifier);
        wait(300);
        if (m_window.deleteQuestion())
            m_window.deleteQuestion()->deleteButton()->click();
        waitForText("Скасовано копіювання 2 файлів: копії переміщено в Кошик");
        check(QStringLiteral("no Trash, agreed: the copies are gone"), files(path("u/no-trash")) == 0,
              message()->shownText());
    }

    // ---- Task 026

    PaneWidget *right() const { return m_window.pane(core::PaneSide::Right); }
    void ctrl(PaneWidget *in, int key, Qt::KeyboardModifiers more = Qt::NoModifier)
    {
        in->currentView()->setFocus();
        m_state.setActivePane(in == left() ? core::PaneSide::Left : core::PaneSide::Right);
        sendKey(in->currentView(), key, Qt::ControlModifier | more);
        wait(200);
    }
    static QString cutNames(const PaneWidget *in)
    {
        const auto *model = static_cast<const core::FileListModel *>(in->currentView()->model());
        QStringList names;
        for (int row = 0; row < model->rowCount(); ++row) {
            if (model->isRowCut(row))
                names << model->itemAt(row).name;
        }
        return names.join(QLatin1Char(' '));
    }
    void selectPhotos(const QStringList &names)
    {
        left()->selectNamesWhenShown(names);
        waitFor([this, names] { return left()->selectedNames() == names; });
    }
    QAction *menuItem(const QString &text) const
    {
        for (QAction *action : m_window.mainMenu()->actions()) {
            if (action->text().section(QLatin1Char('\t'), 0, 0) == text)
                return action;
        }
        return nullptr;
    }

    void clipboardScenes()
    {
        const QClipboard *clipboard = QGuiApplication::clipboard();
        for (const char *name : {"c/Фото/1.jpg", "c/Фото/2.jpg", "c/Фото/3.jpg"})
            writeTimed(path(name), 1000, newer());
        QDir().mkpath(path("c/Архів"));
        showPanes(path("c/Фото"), path("c/Архів"));
        const QStringList one{QStringLiteral("1.jpg")};
        const QStringList two{QStringLiteral("1.jpg"), QStringLiteral("2.jpg")};

        // No files on the clipboard.
        QGuiApplication::clipboard()->setText(QStringLiteral("text"));
        ctrl(right(), Qt::Key_V);
        expectText(QStringLiteral("1-no-files"), "У буфері обміну немає файлів");
        shoot(QStringLiteral("1-no-files"));
        shootMenu(QStringLiteral("menu-no-files"));
        const QAction *paste = menuItem(QStringLiteral("Вставити"));
        check(QStringLiteral("no files: “Вставити” is off and says why"),
              paste && !paste->isEnabled() && paste->toolTip() == QStringLiteral("У буфері обміну немає файлів"));

        // Ctrl+C, Ctrl+V into the other pane, Ctrl+Z.
        selectPhotos(two);
        ctrl(left(), Qt::Key_C);
        check(QStringLiteral("Ctrl+C: two files on the clipboard, nothing faded"),
              clipboard->mimeData()->urls().size() == 2 && cutNames(left()).isEmpty());
        shootMenu(QStringLiteral("menu-files"));
        check(QStringLiteral("files: “Вставити” is on"), paste && paste->isEnabled());
        if (const QAction *as = menuItem(QStringLiteral("Копіювати як…"))) {
            as->menu()->popup(m_window.mapToGlobal(QPoint(60, 100)));
            wait(300);
            shootWindow(QStringLiteral("menu-copy-as"), as->menu());
            as->menu()->close();
            wait(100);
        }
        ctrl(right(), Qt::Key_V);
        waitForText("Скопійовано з «Фото» у «Архів»: 2 файли");
        expectText(QStringLiteral("2-pasted"), "Скопійовано з «Фото» у «Архів»: 2 файли");
        check(QStringLiteral("Ctrl+V: the copies are there, the originals stay"),
              files(path("c/Архів")) == 2 && files(path("c/Фото")) == 3);
        shoot(QStringLiteral("2-pasted"));
        sendKey(right()->currentView(), Qt::Key_Z, Qt::ControlModifier);
        waitForText("Скасовано копіювання 2 файлів: копії переміщено в Кошик");
        check(QStringLiteral("Ctrl+Z: the copies are gone"), files(path("c/Архів")) == 0, message()->shownText());

        // Ctrl+X: faded in both views; Esc; the same folder; another content; then the move.
        selectPhotos(two);
        ctrl(left(), Qt::Key_X);
        check(QStringLiteral("Ctrl+X: faded, nothing moved"),
              cutNames(left()) == two.join(QLatin1Char(' ')) && files(path("c/Фото")) == 3, cutNames(left()));
        selectPhotos({QStringLiteral("3.jpg")});
        shoot(QStringLiteral("3-cut"));
        sendClick(left()->viewModeButton());
        wait(400);
        shoot(QStringLiteral("4-cut-icons"));
        sendClick(left()->viewModeButton());
        wait(400);
        sendKey(right()->currentView(), Qt::Key_Escape);
        check(QStringLiteral("Esc in the other pane: still cut"), !cutNames(left()).isEmpty());
        sendKey(left()->currentView(), Qt::Key_Escape);
        wait(200);
        check(QStringLiteral("Esc: no longer cut, no files on the clipboard"),
              cutNames(left()).isEmpty() && clipboard->mimeData()->urls().isEmpty());
        selectPhotos(two);
        ctrl(left(), Qt::Key_X);
        ctrl(left(), Qt::Key_V);
        expectText(QStringLiteral("5-cut-same-folder"), "Нічого не переміщено: файли вже в цій папці");
        shoot(QStringLiteral("5-cut-same-folder"));
        QGuiApplication::clipboard()->setText(QStringLiteral("text"));
        wait(300);
        check(QStringLiteral("other text on the clipboard: no longer cut"), cutNames(left()).isEmpty());
        ctrl(left(), Qt::Key_X);
        ctrl(right(), Qt::Key_V);
        waitForText("Переміщено з «Фото» у «Архів»: 2 файли");
        expectText(QStringLiteral("6-moved"), "Переміщено з «Фото» у «Архів»: 2 файли");
        check(QStringLiteral("Ctrl+X, Ctrl+V: moved, no files on the clipboard"),
              files(path("c/Архів")) == 2 && files(path("c/Фото")) == 1 && clipboard->mimeData()->urls().isEmpty());
        shoot(QStringLiteral("6-moved"));
        sendKey(right()->currentView(), Qt::Key_Z, Qt::ControlModifier);
        waitForText("Скасовано переміщення 2 файлів: їх повернуто в «Фото»");
        check(QStringLiteral("Ctrl+Z: they are back"), files(path("c/Фото")) == 3, message()->shownText());
        reset();

        // Into the same folder: the box for one, numbers for several.
        selectPhotos(one);
        ctrl(left(), Qt::Key_C);
        ctrl(left(), Qt::Key_V);
        CopyNameBox *box = left()->copyNameBox();
        check(QStringLiteral("one file beside itself: the box"),
              box && box->edit()->text() == QStringLiteral("1 (2).jpg"));
        shoot(QStringLiteral("7-beside"));
        if (box)
            sendKey(box->edit(), Qt::Key_Return);
        waitFor([this] { return QFile::exists(path("c/Фото/1 (2).jpg")) && !m_queue.hasActiveTasks(); });
        check(QStringLiteral("one file beside itself: copied"), files(path("c/Фото")) == 4);
        selectPhotos({QStringLiteral("2.jpg"), QStringLiteral("3.jpg")});
        ctrl(left(), Qt::Key_C);
        ctrl(left(), Qt::Key_V);
        waitFor([this] { return QFile::exists(path("c/Фото/3 (2).jpg")) && !m_queue.hasActiveTasks(); });
        check(QStringLiteral("several beside themselves: numbered without asking"),
              !left()->copyNameBox() && files(path("c/Фото")) == 6);
        reset();

        // A name that is taken: the usual card.
        writeTimed(path("c/Архів/1.jpg"), 2000, older());
        selectPhotos(one);
        ctrl(left(), Qt::Key_C);
        ctrl(right(), Qt::Key_V);
        waitFor([this] { return message()->status().state == State::Waiting; });
        check(QStringLiteral("a taken name: the card"), panel()->isVisible() && panel()->hasQuestion());
        shoot(QStringLiteral("8-conflict"));
        m_queue.cancelAll();
        waitFor([this] { return !m_queue.hasActiveTasks(); });
        reset();

        // Text.
        const QString native = QDir::toNativeSeparators(path("c/Фото/1.jpg"));
        selectPhotos(one);
        ctrl(left(), Qt::Key_C, Qt::ShiftModifier);
        check(QStringLiteral("Ctrl+Shift+C: the full path"),
              clipboard->text() == native && message()->shownText() == QStringLiteral("Скопійовано шлях «%1»").arg(native),
              message()->shownText());
        shoot(QStringLiteral("9-path"));
        m_window.copyAs(core::CopyAs::QuotedPath);
        check(QStringLiteral("the path in quotes"), clipboard->text() == QLatin1Char('"') + native + QLatin1Char('"'),
              clipboard->text());
        selectPhotos(two);
        m_window.copyAs(core::CopyAs::Name);
        check(QStringLiteral("the names"), clipboard->text() == QStringLiteral("1.jpg\n2.jpg"));
        expectText(QStringLiteral("names"), "Скопійовано 2 імені");
        ctrl(left(), Qt::Key_C, Qt::ShiftModifier);
        expectText(QStringLiteral("10-paths"), "Скопійовано 2 шляхи");
        shoot(QStringLiteral("10-paths"));

        // In the rename editor the keys are its own.
        selectPhotos(one);
        left()->currentView()->setFocus();
        sendKey(left()->currentView(), Qt::Key_F2);
        wait(200);
        RenameEditor *editor = left()->renameEditor();
        check(QStringLiteral("the rename editor is open"), editor != nullptr);
        if (editor) {
            editor->selectAll();
            sendKey(editor, Qt::Key_C, Qt::ControlModifier);
            const bool copied = clipboard->text() == QStringLiteral("1.jpg") && clipboard->mimeData()->urls().isEmpty();
            sendKey(editor, Qt::Key_X, Qt::ControlModifier);
            const bool cut = editor->text().isEmpty() && cutNames(left()).isEmpty();
            sendKey(editor, Qt::Key_V, Qt::ControlModifier);
            check(QStringLiteral("in the editor: its own copy, cut and paste"),
                  copied && cut && editor->text() == QStringLiteral("1.jpg"), editor->text());
            sendKey(editor, Qt::Key_Escape);
        }
    }

    // ---- Tasks 027 and 034

    // The editor of a new file in its placeholder row (task 034), with `name` in it and `selected`
    // ready to type over; nothing is created before Enter (`files` in the folder, as before).
    RenameEditor *newFileEditor(const QString &what, const QString &name, const QString &selected)
    {
        const int before = files(left()->shownFolder());
        waitFor([this] { return left()->renameEditor() != nullptr; });
        RenameEditor *editor = left()->renameEditor();
        check(what, editor && editor->hasFocus() == m_window.isActiveWindow() && editor->text() == name
                        && editor->selectedText() == selected && files(left()->shownFolder()) == before
                        && editor->parentWidget()->objectName() == QLatin1String("placeholderRow"),
              editor ? editor->selectedText() : QString());
        return editor;
    }
    static void type(QWidget *to, const QString &text)
    {
        for (const QChar c : text) {
            QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(c));
            QCoreApplication::sendEvent(to, &press);
        }
    }

    void newFileScenes()
    {
        for (const char *name : {"n/Документи/Договір.docx", "n/Документи/План.pdf"})
            writeTimed(path(name), 1000, newer());
        showIn(path("n/Документи"), QStringLiteral("План.pdf"));
        const QDir folder(path("n/Документи"));
        const QString text = FileActionTexts::newItemName(FileAction::NewFile);
        const QString base = text.chopped(4);

        // Shift+F7: the placeholder row, nothing on disk; a name, Enter; Ctrl+Z and Ctrl+Y.
        sendKey(left()->currentView(), Qt::Key_F7, Qt::ShiftModifier);
        RenameEditor *editor = newFileEditor(
            QStringLiteral("Shift+F7: the placeholder row, the part before “.txt” to type, nothing on disk"), text, base);
        if (!editor)
            return;
        shoot(QStringLiteral("1-new-file-placeholder"));
        type(editor, QStringLiteral("нотатки"));
        wait(100);
        shoot(QStringLiteral("2-typed"));
        sendKey(editor, Qt::Key_Return);
        waitFor([this] { return currentName() == QStringLiteral("нотатки.txt"); });
        expectText(QStringLiteral("named"), "Створено файл «нотатки.txt»");
        check(QStringLiteral("Enter: created by the typed name, nothing opened, no placeholder"),
              folder.exists(QStringLiteral("нотатки.txt")) && !folder.exists(text) && shotsLauncher()->take().isEmpty()
                  && !left()->listView()->placeholderRow());
        shoot(QStringLiteral("3-named"));
        sendKey(left()->currentView(), Qt::Key_Z, Qt::ControlModifier);
        waitForText("Скасовано створення файлу «нотатки.txt»");
        check(QStringLiteral("Ctrl+Z: one step, the file is gone"), files(folder.path()) == 2);
        sendKey(left()->currentView(), Qt::Key_Y, Qt::ControlModifier);
        waitForText("Повторено створення файлу «нотатки.txt»");
        check(QStringLiteral("Ctrl+Y: it is back"), folder.exists(QStringLiteral("нотатки.txt")));
        reset();

        // Shift+F4 and Esc: nothing on disk.
        sendKey(left()->currentView(), Qt::Key_F4, Qt::ShiftModifier);
        editor = newFileEditor(QStringLiteral("Shift+F4: the same editor"), text, base);
        if (!editor)
            return;
        sendKey(editor, Qt::Key_Escape);
        wait(300);
        check(QStringLiteral("Esc: nothing created, no placeholder"),
              !folder.exists(text) && !left()->renameEditor() && !left()->listView()->placeholderRow()
                  && files(folder.path()) == 3);

        // The first name untouched: "(2)" when it is taken.
        for (const QString &expected : {text, base + QStringLiteral(" (2).txt")}) {
            sendKey(left()->currentView(), Qt::Key_F7, Qt::ShiftModifier);
            editor = newFileEditor(QStringLiteral("untouched: ") + expected, text, base);
            if (!editor)
                return;
            sendKey(editor, Qt::Key_Return);
            waitFor([this, expected] { return currentName() == expected; });
            check(QStringLiteral("untouched, Enter: ") + expected, folder.exists(expected));
        }

        // Another extension; no extension; a typed name that is taken.
        sendKey(left()->currentView(), Qt::Key_F7, Qt::ShiftModifier);
        editor = newFileEditor(QStringLiteral("a .md file"), text, base);
        if (!editor)
            return;
        editor->selectAll();
        type(editor, QStringLiteral("звіт.md"));
        sendKey(editor, Qt::Key_Return);
        waitFor([this] { return currentName() == QStringLiteral("звіт.md"); });
        check(QStringLiteral("“звіт.md”: the typed extension, no “.txt” added"),
              folder.exists(QStringLiteral("звіт.md")) && !folder.exists(QStringLiteral("звіт.md.txt")));
        sendKey(left()->currentView(), Qt::Key_F7, Qt::ShiftModifier);
        editor = newFileEditor(QStringLiteral("no extension"), text, base);
        if (!editor)
            return;
        editor->selectAll();
        type(editor, QStringLiteral("README"));
        sendKey(editor, Qt::Key_Return);
        waitFor([this] { return currentName() == QStringLiteral("README"); });
        check(QStringLiteral("“README”: a file with no extension"), QFileInfo(folder.filePath(QStringLiteral("README"))).isFile());
        sendKey(left()->currentView(), Qt::Key_F7, Qt::ShiftModifier);
        editor = newFileEditor(QStringLiteral("a taken name"), text, base);
        if (!editor)
            return;
        editor->selectAll();
        type(editor, QStringLiteral("звіт.md"));
        sendKey(editor, Qt::Key_Return);
        wait(200);
        check(QStringLiteral("a typed taken name: the editor stays, with the reason"),
              left()->renameEditor() == editor && editor->error() == FileActionTexts::alreadyExists(QStringLiteral("звіт.md")),
              editor->error());
        shoot(QStringLiteral("4-taken"));
        sendKey(editor, Qt::Key_Escape);
        wait(300);

        // The menu: one command with its key, and "Change extension" next to "Rename".
        shootMenu(QStringLiteral("menu"));
        const QAction *menu = menuItem(QCoreApplication::translate("duo::app::MainWindow", "New file"));
        check(QStringLiteral("the menu: “New file” with Shift+F7, no submenu"),
              menu && !menu->menu() && menu->text().endsWith(fileShortcutText(FileAction::NewFile)));
        const QAction *extension = menuItem(QCoreApplication::translate("duo::app::MainWindow", "Change extension"));
        check(QStringLiteral("the menu: “Change extension” with Shift+F2"),
              extension && extension->text().endsWith(fileShortcutText(FileAction::ChangeExtension)));
        if (menu) {
            const_cast<QAction *>(menu)->trigger();
            editor = newFileEditor(QStringLiteral("menu: the editor"), text, base);
            if (editor)
                sendKey(editor, Qt::Key_Escape);
            wait(300);
        }

        // The icons.
        sendClick(left()->viewModeButton());
        wait(400);
        sendKey(left()->currentView(), Qt::Key_F7, Qt::ShiftModifier);
        editor = newFileEditor(QStringLiteral("icons: the placeholder row"), text, base);
        shoot(QStringLiteral("5-icons"));
        if (editor)
            sendKey(editor, Qt::Key_Escape);
        sendClick(left()->viewModeButton());
        wait(400);

        changeExtensionScenes();
    }

    // Task 034: Shift+F2 and the slow click on the extension.
    void changeExtensionScenes()
    {
        const QString folder = path("n/Документи");
        showIn(folder, QStringLiteral("нотатки.txt"));
        sendKey(left()->currentView(), Qt::Key_F2, Qt::ShiftModifier);
        waitFor([this] { return left()->renameEditor() != nullptr; });
        RenameEditor *editor = left()->renameEditor();
        check(QStringLiteral("Shift+F2: the extension selected"),
              editor && editor->text() == QStringLiteral("нотатки.txt") && editor->selectedText() == QStringLiteral("txt"),
              editor ? editor->selectedText() : QString());
        if (!editor)
            return;
        shoot(QStringLiteral("6-change-extension"));
        type(editor, QStringLiteral("md"));
        sendKey(editor, Qt::Key_Return);
        waitFor([this] { return currentName() == QStringLiteral("нотатки.md"); });
        check(QStringLiteral("Shift+F2, “md”, Enter: “нотатки.md”"), QFile::exists(folder + QStringLiteral("/нотатки.md")));
        expectText(QStringLiteral("renamed"), "Перейменовано «нотатки.txt» на «нотатки.md»");
        if (!m_window.isActiveWindow()) {
            log(QStringLiteral("SKIP the slow click on the extension: another program is in front"));
            return;
        }
        showIn(folder, QStringLiteral("нотатки.md")); // the keyboard in the list, as for the slow click on the name
        wait(QApplication::doubleClickInterval() + 100);
        const QRect ext = left()->listView()->extTextRect(left()->listView()->currentIndex());
        check(QStringLiteral("the “Ext” column shows “md”"), !ext.isEmpty());
        if (ext.isEmpty())
            return;
        sendClick(left()->listView()->viewport(), ext.center());
        wait(QApplication::doubleClickInterval() + 200);
        editor = left()->renameEditor();
        check(QStringLiteral("slow click on the extension: “md” selected"),
              editor && editor->selectedText() == QStringLiteral("md"),
              editor ? editor->selectedText()
                     : QStringLiteral("no editor; the list has the keyboard: %1, selected: %2")
                           .arg(left()->listView()->hasFocus() ? QStringLiteral("yes") : QStringLiteral("no"),
                                left()->selectedNames().join(QLatin1Char(','))));
        if (editor)
            sendKey(editor, Qt::Key_Escape);
        wait(200);
    }

    void openScenes()
    {
        QStringList all;
        for (int i = 10; i < 35; ++i) {
            all << QStringLiteral("Знімок %1.jpg").arg(i);
            writeTimed(path("o/Фото/") + all.last(), 1000, newer());
        }
        writeTimed(path("o/Фото/звіт.xyz"), 1000, newer());
        QDir().mkpath(path("o/Фото/Архів"));
        showIn(path("o/Фото"), all.first());
        const auto opened = [] {
            wait(400);
            return shotsLauncher()->take();
        };
        opened();
        sendKey(left()->currentView(), Qt::Key_Return);
        check(QStringLiteral("Enter: this file"), opened() == QStringList{all.first()});

        left()->selectNamesWhenShown({QStringLiteral("звіт.xyz")});
        waitFor([this] { return currentName() == QStringLiteral("звіт.xyz"); });
        sendKey(left()->currentView(), Qt::Key_Return);
        waitForText("Не вдалося відкрити «звіт.xyz»: немає програми для файлів .xyz");
        expectText(QStringLiteral("no-program"), "Не вдалося відкрити «звіт.xyz»: немає програми для файлів .xyz");
        shoot(QStringLiteral("8-no-program"));
        opened();

        selectPhotos(all);
        sendKey(left()->currentView(), Qt::Key_Return);
        waitForText("Відкрито 10 файлів з 25: більше 10 за раз DUO не відкриває");
        expectText(QStringLiteral("limit"), "Відкрито 10 файлів з 25: більше 10 за раз DUO не відкриває");
        check(QStringLiteral("25 selected: the first ten"), opened() == all.first(10));
        shoot(QStringLiteral("9-limit"));

        left()->selectNamesWhenShown({QStringLiteral("Архів")});
        waitFor([this] { return currentName() == QStringLiteral("Архів"); });
        sendKey(left()->currentView(), Qt::Key_Return);
        check(QStringLiteral("Enter on a folder: in the pane"),
              opened().isEmpty() && left()->shownFolder().endsWith(QStringLiteral("Архів")));
    }

    // ---- The steps

    // 50 photos into a folder that has 20 others with the same names.
    quint64 addPhotos(const QString &place, const QString &target)
    {
        const QString base = QDir(m_data).filePath(place);
        for (int i = 1; i <= 20; ++i)
            writeTimed(QStringLiteral("%1/%2/9.12.2026/%3.png").arg(base, target).arg(i),
                       (i % 3 == 0 ? 320 : 290) * 1024, older().addSecs(60 * i));
        for (int i = 1; i <= 50; ++i)
            writeTimed(QStringLiteral("%1/Маки/9.12.2026/%2.png").arg(base).arg(i), 307 * 1024, newer().addSecs(60 * i));
        return m_queue.add(core::TransferKind::Copy, {base + QStringLiteral("/Маки/9.12.2026")},
                           base + QLatin1Char('/') + target);
    }

    void reset()
    {
        for (QWidget *top : QApplication::topLevelWidgets()) {
            if (qobject_cast<TransferWindow *>(top))
                top->close();
        }
        m_queue.clearFinished();
        message()->clearResult();
        wait(300);
    }

    QuestionCard *waitForCard(quint64 id)
    {
        const bool shown = waitFor([this, id] {
            const TransferRow *row = panel()->row(id);
            return row && row->card()->isVisible() && m_queue.task(id)->state == core::TransferState::DecisionNeeded;
        });
        wait(300);
        check(QStringLiteral("a question opens the panel with its card"), shown && panel()->isVisible());
        return shown ? panel()->row(id)->card() : nullptr;
    }

    bool finished(quint64 id) const
    {
        const auto task = m_queue.task(id);
        return !task || core::isFinishedTransferState(task->state);
    }

    static void wait(int ms)
    {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    }

    static bool waitFor(const std::function<bool()> &ready)
    {
        QElapsedTimer clock;
        clock.start();
        while (!ready()) {
            if (clock.elapsed() > 30000)
                return false;
            wait(50);
        }
        wait(150); // the window has heard it too
        return true;
    }

    void sendKey(QWidget *to, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QKeyEvent press(QEvent::KeyPress, key, modifiers);
        QCoreApplication::sendEvent(to, &press);
        QKeyEvent release(QEvent::KeyRelease, key, modifiers);
        QCoreApplication::sendEvent(to, &release);
    }

    void sendClick(QWidget *to) { sendClick(to, to->rect().center()); }
    void sendClick(QWidget *to, const QPoint &at, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
                   Qt::MouseButton button = Qt::LeftButton)
    {
        const QPointF global = to->mapToGlobal(QPointF(at));
        QMouseEvent press(QEvent::MouseButtonPress, at, global, button, button, modifiers);
        QCoreApplication::sendEvent(to, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, at, global, button, Qt::NoButton, modifiers);
        QCoreApplication::sendEvent(to, &release);
    }

    void clickCell(ConflictListWindow *list, int row, int column)
    {
        const QModelIndex index = list->model()->index(row, column);
        sendClick(list->table()->viewport(), list->table()->visualRect(index).center());
    }

    void clickHeader(ConflictListWindow *list, int column)
    {
        QHeaderView *header = list->table()->horizontalHeader();
        sendClick(header->viewport(), {header->sectionViewportPosition(column) + header->sectionSize(column) / 2,
                                       header->height() / 2});
    }

    QList<Outcome> buttons(const QuestionCard *card) const
    {
        QList<Outcome> shown;
        for (const TransferTexts::Choice &choice : card->shown().choices) {
            const QPushButton *button = card->button(choice.outcome);
            if (button && button->isVisible() && !button->isDefault() && !button->autoDefault())
                shown << choice.outcome;
        }
        return shown;
    }

    bool inView(const TransferRow *row) const
    {
        if (!row)
            return false;
        const QWidget *viewport = panel()->findChild<QScrollArea *>()->viewport();
        const QRect view = QRect(viewport->mapToGlobal(QPoint(0, 0)), viewport->size())
                               .intersected(QRect(panel()->mapToGlobal(QPoint(0, 0)), panel()->size()));
        // Also as high as its texts need: a stale, taller layout pushes them out of sight.
        return view.contains(QRect(row->mapToGlobal(QPoint(0, 0)), row->size()))
               && row->height() == (row->hasHeightForWidth() ? row->heightForWidth(row->width())
                                                             : row->sizeHint().height());
    }

    // ---- The pictures: the windows' own rendering, so nothing else of the screen is in them

    void shoot(const QString &name)
    {
        for (const bool wide : {false, true}) {
            m_window.resize(wide ? QSize(1280, 820) : core::minimumWindowSize());
            wait(300);
            const QString size = wide ? QStringLiteral("wide") : QStringLiteral("780");
            check(QStringLiteral("%1 %2: the panel is as high as its rows").arg(name, size),
                  !panel()->isVisible() || panel()->height() == panel()->contentHeight(),
                  QStringLiteral("panel %1, rows %2").arg(panel()->height()).arg(panel()->contentHeight()));
            for (const TransferRow *row : panel()->rows()) {
                if (row->needsDecision())
                    check(QStringLiteral("%1 %2: the card wholly in view").arg(name, size), inView(row));
            }
            checkBarHeight(name);
            if (panel()->isVisible() && message()->inOpenPanel())
                check(QStringLiteral("%1 %2: the bar repeats nothing of the open panel").arg(name, size),
                      message()->shownText().isEmpty() && !message()->line()->isVisible()
                          && message()->toggle()->isVisible());
            save(name + QLatin1Char('-') + size, &m_window);
        }
        m_window.resize(core::minimumWindowSize());
        wait(200);
    }

    // The columns of the status bar, at 780 px and wide. The open panel hides them, so they are
    // read before it opens.
    QList<QList<int>> barColumns()
    {
        QList<QList<int>> edges;
        for (const bool wide : {true, false}) {
            m_window.resize(wide ? QSize(1280, 820) : core::minimumWindowSize());
            wait(300);
            edges.prepend(message()->line()->isVisible() ? message()->line()->columnEdges() : QList<int>());
        }
        return edges;
    }
    // Those of the rows at work stand at the same places, within a pixel.
    void compareColumns(const QList<QList<int>> &bars, const QString &name)
    {
        for (const bool wide : {true, false}) {
            m_window.resize(wide ? QSize(1280, 820) : core::minimumWindowSize());
            wait(300);
            const QList<int> &bar = bars.at(wide ? 1 : 0);
            for (const TransferRow *row : panel()->rows()) {
                if (!core::isActiveTransferState(row->info().state))
                    continue;
                const QList<int> edges = row->line()->columnEdges();
                QStringList seen;
                bool same = !bar.isEmpty() && bar.size() == edges.size();
                for (qsizetype i = 0; same && i < bar.size(); ++i) {
                    if (edges[i] < 0)
                        continue; // nothing there: the text of a queued row goes on
                    same = std::abs(bar[i] - edges[i]) <= 1;
                    seen << QStringLiteral("%1/%2").arg(bar[i] - bar[0]).arg(edges[i] - bar[0]);
                }
                check(QStringLiteral("%1 %2: the columns of the bar and of the row line up")
                          .arg(name, wide ? QStringLiteral("wide") : QStringLiteral("780")),
                      same, seen.join(QLatin1Char(' ')));
                ++m_columnChecks;
            }
        }
    }

    void shootWindow(const QString &name, QWidget *window)
    {
        if (window)
            save(name, window);
    }

    // The status bar alone, and its height.
    void statusShot(const QString &name, State state)
    {
        check(QStringLiteral("status bar %1: the state").arg(name), message()->status().state == state,
              message()->shownText());
        m_states << int(state);
        checkBarHeight(name);
        save(QStringLiteral("status-") + name, message());
    }

    void checkBarHeight(const QString &name)
    {
        check(QStringLiteral("status bar %1: the same height").arg(name),
              message()->height() == m_barHeight, QString::number(message()->height()));
    }

    void save(const QString &name, QWidget *widget)
    {
        widget->grab().save(QDir(m_folder).filePath(QStringLiteral("%1-%2.png").arg(name, m_theme)));
    }

    // ---- The data

    QString path(const char *name) const { return QDir(m_data).filePath(QString::fromUtf8(name)); }
    static int files(const QString &folder)
    {
        return static_cast<int>(QDir(folder).entryList(QDir::Files).size());
    }
    static QDateTime older() { return QDateTime(QDate(2026, 12, 1), QTime(8, 0), QTimeZone::UTC); }
    static QDateTime newer() { return QDateTime(QDate(2026, 12, 8), QTime(19, 50), QTimeZone::UTC); }

    static void writeTimed(const QString &path, qint64 size, const QDateTime &time)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return;
        file.write(QByteArray(size, 'n'));
        file.flush();
        file.setFileTime(time, QFileDevice::FileModificationTime);
    }

    void check(const QString &what, bool ok, const QString &seen = {})
    {
        log((ok ? QStringLiteral("PASS ") : QStringLiteral("FAIL ")) + what
            + (seen.isEmpty() ? QString() : QStringLiteral(" [") + seen + QLatin1Char(']')));
    }

    static void log(const QString &line)
    {
        QFile file(qEnvironmentVariable("DUO_TRANSFER_SHOTS_LOG"));
        if (!file.fileName().isEmpty() && file.open(QIODevice::Append | QIODevice::Text))
            QTextStream(&file) << line << '\n';
    }

    TransfersPanel *panel() const { return m_window.transfersPanel(); }
    StatusMessage *message() const { return m_window.statusMessage(); }

    MainWindow &m_window;
    core::TransferQueue &m_queue;
    core::WindowLayoutState &m_state;
    QString m_folder;
    QString m_data;
    QString m_theme;
    int m_barHeight = 0;
    int m_columnChecks = 0;
    QSet<int> m_states;
};

// ---------------------------------------------------------------- the conflict list, 100,000 rows

class ConflictListProbe : public QObject
{
public:
    ConflictListProbe(MainWindow &window, core::WindowLayoutState &state, const QString &logPath)
        : QObject(&window)
        , m_window(window)
        , m_state(state)
        , m_log(logPath)
    {
        if (!m_log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("conflict list probe: cannot write %s", qPrintable(logPath));
        runAfterFirstPaint(window, [this] { QTimer::singleShot(1000, this, [this] { open(); }); });
    }

private:
    static constexpr int kFiles = 100000;
    static constexpr int kFolders = 10;

    void open()
    {
        core::TransferQuestion question;
        const QDateTime time(QDate(2026, 12, 8), QTime(19, 50), QTimeZone::UTC);
        for (int f = 0; f < kFolders; ++f) {
            core::ConflictFolder folder;
            folder.source = QStringLiteral("C:/Фото/Папка %1").arg(f);
            folder.targetPath = QStringLiteral("D:/Резерв/Папка %1").arg(f);
            folder.firstFile = question.files.size();
            folder.fileCount = kFiles / kFolders;
            for (int i = 0; i < kFiles / kFolders; ++i) {
                core::TransferConflict file;
                const QString name = QStringLiteral("/Знімок %1.jpg").arg(f * 100000 + i);
                file.source = folder.source + name;
                file.targetPath = folder.targetPath + name;
                file.incoming = {3'400'000 + i * 37, time.addSecs(i * 60)};
                file.existing = {3'300'000 + i * 41, time.addSecs(i * 59)};
                question.files << file;
            }
            question.folders << folder;
        }
        QElapsedTimer clock;
        clock.start();
        m_list = new ConflictListWindow(m_state, question, {}, &m_window);
        m_list->present();
        log(QStringLiteral("opened ms %1 rows %2").arg(clock.elapsed()).arg(m_list->model()->rowCount()));
        QTimer::singleShot(800, this, [this] { scroll("wheel", 90, [this] { jump(); }); });
    }

    // The whole list in five seconds.
    void jump()
    {
        m_list->table()->verticalScrollBar()->setValue(0);
        const int step = m_list->table()->verticalScrollBar()->maximum() / 300;
        scroll("whole list", step, [this] { finish(); });
    }

    void scroll(const char *name, int step, std::function<void()> next)
    {
        m_frames.clear();
        m_tick.disconnect();
        m_tick.setTimerType(Qt::PreciseTimer);
        m_tick.setInterval(16);
        m_phase.start();
        connect(&m_tick, &QTimer::timeout, this, [this, name, step, next = std::move(next)] {
            if (m_phase.elapsed() >= 5000) {
                m_tick.stop();
                std::sort(m_frames.begin(), m_frames.end());
                log(QStringLiteral("%1: frames %2 median_ms %3 longest_ms %4 over16 %5 over33 %6 at_row %7")
                        .arg(QString::fromLatin1(name))
                        .arg(m_frames.size())
                        .arg(m_frames[m_frames.size() / 2], 0, 'f', 2)
                        .arg(m_frames.back(), 0, 'f', 2)
                        .arg(over(16))
                        .arg(over(33))
                        .arg(m_list->table()->rowAt(5)));
                QTimer::singleShot(0, this, next);
                return;
            }
            QElapsedTimer frame;
            frame.start();
            QScrollBar *bar = m_list->table()->verticalScrollBar();
            bar->setValue(bar->value() + step);
            m_list->table()->viewport()->repaint();
            m_frames.push_back(static_cast<double>(frame.nsecsElapsed()) / 1e6);
        });
        m_tick.start();
    }

    qint64 over(double ms) const
    {
        return std::count_if(m_frames.begin(), m_frames.end(), [ms](double frame) { return frame > ms; });
    }

    void finish()
    {
        QElapsedTimer clock;
        clock.start();
        m_list->model()->toggleAll(core::ConflictMark::Replace);
        m_list->table()->viewport()->repaint();
        log(QStringLiteral("mark all ms %1 marked %2").arg(clock.elapsed()).arg(m_list->model()->counts().marked()));
        clock.restart();
        m_list->filter()->setText(QStringLiteral("99"));
        m_list->table()->viewport()->repaint();
        log(QStringLiteral("filter ms %1 rows %2").arg(clock.elapsed()).arg(m_list->model()->rowCount()));
        QTimer::singleShot(200, qApp, &QCoreApplication::quit);
    }

    void log(const QString &line)
    {
        QTextStream(&m_log) << line << '\n';
        m_log.flush();
    }

    MainWindow &m_window;
    core::WindowLayoutState &m_state;
    QFile m_log;
    ConflictListWindow *m_list = nullptr;
    QTimer m_tick;
    QElapsedTimer m_phase;
    std::vector<double> m_frames;
};

} // namespace

std::shared_ptr<core::platform::TransferFileSystem> transferProbeFileSystem()
{
    if (qEnvironmentVariable("DUO_TRANSFER_SHOTS").isEmpty())
        return nullptr;
    return std::make_shared<ShotsFileSystem>();
}

std::shared_ptr<core::platform::DefaultAppLauncher> transferProbeLauncher()
{
    if (qEnvironmentVariable("DUO_TRANSFER_SHOTS").isEmpty())
        return nullptr;
    return shotsLauncher();
}

void installTransferProbe(MainWindow &window, core::TransferQueue &queue,
                          core::WindowLayoutState &state)
{
    const QString log = qEnvironmentVariable("DUO_TRANSFER_PROBE");
    if (!log.isEmpty())
        new TransferProbe(window, queue, log);
    const QString list = qEnvironmentVariable("DUO_TRANSFER_LIST_PROBE");
    if (!list.isEmpty())
        new ConflictListProbe(window, state, list);
    const QString shots = qEnvironmentVariable("DUO_TRANSFER_SHOTS");
    if (!shots.isEmpty() && !qEnvironmentVariable("DUO_TRANSFER_SHOTS_DATA").isEmpty())
        new TransferShots(window, queue, state, shots);
}

} // namespace duo::app
